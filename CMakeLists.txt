cmake_minimum_required(VERSION 3.15)

project(adef
        VERSION 1.0.0
        DESCRIPTION "A Software Framework for Adaptive Differential Evolution"
        LANGUAGES CXX)

option(GENERATE_EXECUTABLE "Generate the executable file" ON)
option(BUILD_SHARED_LIBS "Build adef as the shared library" OFF)
option(ADEF_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(ADEF_ENABLE_ASAN "Enable AddressSanitizer on supported compilers" OFF)
option(ADEF_ENABLE_UBSAN "Enable UndefinedBehaviorSanitizer on supported compilers" OFF)

set(ADEF_DEFAULT_TEST_TIMEOUT 120 CACHE STRING
    "Default timeout in seconds for registered CTest entries")

if(NOT ADEF_DEFAULT_TEST_TIMEOUT MATCHES "^[1-9][0-9]*$")
    message(FATAL_ERROR
        "ADEF_DEFAULT_TEST_TIMEOUT must be a positive integer (got: '${ADEF_DEFAULT_TEST_TIMEOUT}').")
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING
        "Choose the type of build, options are: None Debug Release RelWithDebInfo MinSizeRel."
        FORCE)
    set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS
        "Debug" "Release" "MinSizeRel" "RelWithDebInfo")
endif()

include(GNUInstallDirs)
include(CTest)

set(ADEF_INCLUDE_DIR include)
set(JSON_INCLUDE_DIR thirdparty/json)

set(ADEF_SANITIZER_COMPILE_OPTIONS "")
set(ADEF_SANITIZER_LINK_OPTIONS "")

if(ADEF_ENABLE_ASAN OR ADEF_ENABLE_UBSAN)
    set(_adef_sanitizers "")
    if(ADEF_ENABLE_ASAN)
        list(APPEND _adef_sanitizers address)
    endif()
    if(ADEF_ENABLE_UBSAN)
        list(APPEND _adef_sanitizers undefined)
    endif()
    list(JOIN _adef_sanitizers "," _adef_sanitizers_csv)
    list(JOIN _adef_sanitizers "_" _adef_sanitizers_key)

    if(MSVC OR NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        message(FATAL_ERROR
            "ADEF sanitizer options (${_adef_sanitizers_csv}) are only supported "
            "with non-MSVC GCC/Clang compilers (detected: ${CMAKE_CXX_COMPILER_ID}).")
    endif()

    set(_adef_san_compile_flags
        "-fsanitize=${_adef_sanitizers_csv}"
        "-fno-omit-frame-pointer"
    )
    if(ADEF_ENABLE_UBSAN)
        list(APPEND _adef_san_compile_flags "-fno-sanitize-recover=all")
    endif()
    set(_adef_san_link_flags "-fsanitize=${_adef_sanitizers_csv}")

    include(CMakePushCheckState)
    include(CheckCXXSourceCompiles)
    cmake_push_check_state(RESET)
    list(JOIN _adef_san_compile_flags " " CMAKE_REQUIRED_FLAGS)
    set(CMAKE_REQUIRED_LINK_OPTIONS ${_adef_san_link_flags})
    set(_adef_san_check_var "ADEF_SANITIZER_SUPPORTED_${_adef_sanitizers_key}")
    check_cxx_source_compiles(
        "struct Base { virtual ~Base() {} };
         struct Derived : Base {};
         int main() { Derived d; Base* b = &d; return dynamic_cast<Derived*>(b) == 0; }"
        ${_adef_san_check_var}
    )
    cmake_pop_check_state()

    if(NOT ${_adef_san_check_var})
        unset(${_adef_san_check_var} CACHE)
        message(FATAL_ERROR
            "Requested sanitizer(s) '${_adef_sanitizers_csv}' failed compiler/linker probe "
            "for ${CMAKE_CXX_COMPILER_ID} (${CMAKE_CXX_COMPILER}). "
            "Ensure the corresponding sanitizer runtime libraries are installed.")
    endif()

    set(ADEF_SANITIZER_COMPILE_OPTIONS ${_adef_san_compile_flags})
    set(ADEF_SANITIZER_LINK_OPTIONS ${_adef_san_link_flags})
endif()

function(adef_apply_target_policy target_name)
    set_target_properties(${target_name} PROPERTIES
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
    )

    if(MSVC)
        target_compile_options(${target_name} PRIVATE /W4)
        if(ADEF_WARNINGS_AS_ERRORS)
            target_compile_options(${target_name} PRIVATE /WX)
        endif()
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${target_name} PRIVATE -Wall -Wextra -Wpedantic)
        if(ADEF_WARNINGS_AS_ERRORS)
            target_compile_options(${target_name} PRIVATE -Werror)
        endif()
    endif()

    if(ADEF_SANITIZER_COMPILE_OPTIONS)
        target_compile_options(${target_name} PRIVATE ${ADEF_SANITIZER_COMPILE_OPTIONS})
    endif()
    if(ADEF_SANITIZER_LINK_OPTIONS)
        get_target_property(_adef_target_type ${target_name} TYPE)
        if(_adef_target_type STREQUAL "STATIC_LIBRARY")
            target_link_options(${target_name} INTERFACE
                "$<BUILD_INTERFACE:${ADEF_SANITIZER_LINK_OPTIONS}>"
            )
        elseif(_adef_target_type STREQUAL "SHARED_LIBRARY")
            target_link_options(${target_name} PUBLIC
                "$<BUILD_INTERFACE:${ADEF_SANITIZER_LINK_OPTIONS}>"
            )
        else()
            target_link_options(${target_name} PRIVATE ${ADEF_SANITIZER_LINK_OPTIONS})
        endif()
    endif()
endfunction()

function(adef_add_cpp_test test_name)
    cmake_policy(PUSH)
    if(POLICY CMP0174)
        cmake_policy(SET CMP0174 NEW)
    endif()
    cmake_parse_arguments(PARSE_ARGV 1 ARG
        "NEEDS_SOURCE_DIR"
        "TIMEOUT"
        "SOURCES;COMPILE_DEFINITIONS"
    )
    cmake_policy(POP)

    if(ARG_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR
            "adef_add_cpp_test(${test_name}): unexpected arguments: ${ARG_UNPARSED_ARGUMENTS}")
    endif()
    if(ARG_KEYWORDS_MISSING_VALUES)
        message(FATAL_ERROR
            "adef_add_cpp_test(${test_name}): missing values for keywords: ${ARG_KEYWORDS_MISSING_VALUES}")
    endif()

    if(NOT ARG_SOURCES)
        set(ARG_SOURCES "test/${test_name}.cpp")
    endif()
    if(NOT DEFINED ARG_TIMEOUT)
        set(ARG_TIMEOUT "${ADEF_DEFAULT_TEST_TIMEOUT}")
    endif()
    if(NOT ARG_TIMEOUT MATCHES "^[1-9][0-9]*$")
        message(FATAL_ERROR
            "adef_add_cpp_test(${test_name}): TIMEOUT must be a positive integer (got: '${ARG_TIMEOUT}').")
    endif()

    add_executable(${test_name} ${ARG_SOURCES})
    target_link_libraries(${test_name} PRIVATE adef::adef)
    adef_apply_target_policy(${test_name})

    if(ARG_NEEDS_SOURCE_DIR)
        target_compile_definitions(${test_name} PRIVATE
            ADEF_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
        )
    endif()
    if(ARG_COMPILE_DEFINITIONS)
        target_compile_definitions(${test_name} PRIVATE ${ARG_COMPILE_DEFINITIONS})
    endif()

    set_target_properties(${test_name} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}
    )

    add_test(NAME ${test_name}
             COMMAND ${test_name}
             WORKING_DIRECTORY $<TARGET_FILE_DIR:${test_name}>)
    set_tests_properties(${test_name} PROPERTIES
        TIMEOUT ${ARG_TIMEOUT}
    )
endfunction()


# build libadef
add_subdirectory(src)

# generate executable file
if(GENERATE_EXECUTABLE)
    set(main_source src/main.cpp)
    add_executable(adef ${main_source})

    # link to libadef
    target_link_libraries(adef PRIVATE adef::adef)
    adef_apply_target_policy(adef)

    set_target_properties(adef PROPERTIES
                          OUTPUT_NAME adef
                          RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})

    # copy the default configuration file
    add_custom_command(TARGET adef POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${PROJECT_SOURCE_DIR}/config.json"
            "$<TARGET_FILE_DIR:adef>/config.json"
        COMMENT "Copying default config.json to executable directory")

    install(TARGETS adef
            RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

    if(BUILD_TESTING)
        add_test(NAME adef_default_config
                 COMMAND adef -file "${PROJECT_SOURCE_DIR}/config.json"
                 WORKING_DIRECTORY $<TARGET_FILE_DIR:adef>)
        set_tests_properties(adef_default_config PROPERTIES
            TIMEOUT ${ADEF_DEFAULT_TEST_TIMEOUT}
        )
    endif()
endif()

if(BUILD_TESTING)
    adef_add_cpp_test(test_generation_control_update)
    adef_add_cpp_test(test_parameters)
    adef_add_cpp_test(test_cm_init_and_sdef_update)
    adef_add_cpp_test(test_random NEEDS_SOURCE_DIR)
    adef_add_cpp_test(test_control_update)
    adef_add_cpp_test(test_control_mechanism)
    adef_add_cpp_test(test_adaptive_de_integration)
    adef_add_cpp_test(test_roulette_wheel_selection)
    adef_add_cpp_test(test_control_selection NEEDS_SOURCE_DIR)
    adef_add_cpp_test(test_statistics)
    adef_add_cpp_test(test_adaptive_de_bugfixes)
    adef_add_cpp_test(test_learning_period_floor_and_control_range)
    adef_add_cpp_test(test_parameter_repair_policy NEEDS_SOURCE_DIR)
    adef_add_cpp_test(test_two_phase_update_lifecycle)
    adef_add_cpp_test(test_memory_retention)
    adef_add_cpp_test(test_system_statistics_ordering)
    adef_add_cpp_test(test_problem_kind NEEDS_SOURCE_DIR)
    adef_add_cpp_test(test_generalized_functions)
    adef_add_cpp_test(test_direct_init_foundations)
    adef_add_cpp_test(test_direct_init_cm_and_functions)
    adef_add_cpp_test(test_direct_init_orchestration NEEDS_SOURCE_DIR)
endif()
