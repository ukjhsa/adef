cmake_minimum_required(VERSION 3.15)

project(adef
        VERSION 1.0.0
        DESCRIPTION "A Software Framework for Adaptive Differential Evolution"
        LANGUAGES CXX)

option(GENERATE_EXECUTABLE "Generate the executable file" ON)
option(BUILD_SHARED_LIBS "Build adef as the shared library" OFF)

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


# build libadef
add_subdirectory(src)

# generate executable file
if(GENERATE_EXECUTABLE)
    set(main_source src/main.cpp)
    add_executable(adef ${main_source})

    # link to libadef
    target_link_libraries(adef PRIVATE adef::adef)

    set_target_properties(adef PROPERTIES
                          OUTPUT_NAME adef
                          RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}
                          CXX_EXTENSIONS OFF)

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
    endif()
endif()

if(BUILD_TESTING)
    add_executable(test_generation_control_update test/test_generation_control_update.cpp)
    target_link_libraries(test_generation_control_update PRIVATE adef::adef)
    set_target_properties(test_generation_control_update PROPERTIES
                          RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}
                          CXX_EXTENSIONS OFF)
    add_test(NAME test_generation_control_update
             COMMAND test_generation_control_update
             WORKING_DIRECTORY $<TARGET_FILE_DIR:test_generation_control_update>)

    add_executable(test_parameters test/test_parameters.cpp)
    target_link_libraries(test_parameters PRIVATE adef::adef)
    set_target_properties(test_parameters PROPERTIES
                          RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}
                          CXX_EXTENSIONS OFF)
    add_test(NAME test_parameters
             COMMAND test_parameters
             WORKING_DIRECTORY $<TARGET_FILE_DIR:test_parameters>)

    add_executable(test_cm_init_and_sdef_update test/test_cm_init_and_sdef_update.cpp)
    target_link_libraries(test_cm_init_and_sdef_update PRIVATE adef::adef)
    set_target_properties(test_cm_init_and_sdef_update PROPERTIES
                          RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}
                          CXX_EXTENSIONS OFF)
    add_test(NAME test_cm_init_and_sdef_update
             COMMAND test_cm_init_and_sdef_update
             WORKING_DIRECTORY $<TARGET_FILE_DIR:test_cm_init_and_sdef_update>)

    add_executable(test_random test/test_random.cpp)
    target_link_libraries(test_random PRIVATE adef::adef)
    target_compile_definitions(test_random PRIVATE
                               ADEF_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    set_target_properties(test_random PROPERTIES
                          RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}
                          CXX_EXTENSIONS OFF)
    add_test(NAME test_random
             COMMAND test_random
             WORKING_DIRECTORY $<TARGET_FILE_DIR:test_random>)
    set_tests_properties(test_random PROPERTIES TIMEOUT 120)

    add_executable(test_control_update test/test_control_update.cpp)
    target_link_libraries(test_control_update PRIVATE adef::adef)
    set_target_properties(test_control_update PROPERTIES
                          RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}
                          CXX_EXTENSIONS OFF)
    add_test(NAME test_control_update
             COMMAND test_control_update
             WORKING_DIRECTORY $<TARGET_FILE_DIR:test_control_update>)

    add_executable(test_control_mechanism test/test_control_mechanism.cpp)
    target_link_libraries(test_control_mechanism PRIVATE adef::adef)
    set_target_properties(test_control_mechanism PROPERTIES
                          RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}
                          CXX_EXTENSIONS OFF)
    add_test(NAME test_control_mechanism
             COMMAND test_control_mechanism
             WORKING_DIRECTORY $<TARGET_FILE_DIR:test_control_mechanism>)

    add_executable(test_adaptive_de_integration test/test_adaptive_de_integration.cpp)
    target_link_libraries(test_adaptive_de_integration PRIVATE adef::adef)
    set_target_properties(test_adaptive_de_integration PROPERTIES
                          RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}
                          CXX_EXTENSIONS OFF)
    add_test(NAME test_adaptive_de_integration
             COMMAND test_adaptive_de_integration
             WORKING_DIRECTORY $<TARGET_FILE_DIR:test_adaptive_de_integration>)
    set_tests_properties(test_adaptive_de_integration PROPERTIES TIMEOUT 120)

    add_executable(test_roulette_wheel_selection test/test_roulette_wheel_selection.cpp)
    target_link_libraries(test_roulette_wheel_selection PRIVATE adef::adef)
    set_target_properties(test_roulette_wheel_selection PROPERTIES
                          RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}
                          CXX_EXTENSIONS OFF)
    add_test(NAME test_roulette_wheel_selection
             COMMAND test_roulette_wheel_selection
             WORKING_DIRECTORY $<TARGET_FILE_DIR:test_roulette_wheel_selection>)

    add_executable(test_control_selection test/test_control_selection.cpp)
    target_link_libraries(test_control_selection PRIVATE adef::adef)
    target_compile_definitions(test_control_selection PRIVATE
                               ADEF_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    set_target_properties(test_control_selection PROPERTIES
                          RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}
                          CXX_EXTENSIONS OFF)
    add_test(NAME test_control_selection
             COMMAND test_control_selection
             WORKING_DIRECTORY $<TARGET_FILE_DIR:test_control_selection>)
    set_tests_properties(test_control_selection PROPERTIES TIMEOUT 120)

    add_executable(test_statistics test/test_statistics.cpp)
    target_link_libraries(test_statistics PRIVATE adef::adef)
    set_target_properties(test_statistics PROPERTIES
                          RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}
                          CXX_EXTENSIONS OFF)
    add_test(NAME test_statistics
             COMMAND test_statistics
             WORKING_DIRECTORY $<TARGET_FILE_DIR:test_statistics>)
    set_tests_properties(test_statistics PROPERTIES TIMEOUT 120)

    add_executable(test_adaptive_de_bugfixes test/test_adaptive_de_bugfixes.cpp)
    target_link_libraries(test_adaptive_de_bugfixes PRIVATE adef::adef)
    set_target_properties(test_adaptive_de_bugfixes PROPERTIES
                          RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}
                          CXX_EXTENSIONS OFF)
    add_test(NAME test_adaptive_de_bugfixes
             COMMAND test_adaptive_de_bugfixes
             WORKING_DIRECTORY $<TARGET_FILE_DIR:test_adaptive_de_bugfixes>)
    set_tests_properties(test_adaptive_de_bugfixes PROPERTIES TIMEOUT 120)

    add_executable(test_learning_period_floor_and_control_range
                   test/test_learning_period_floor_and_control_range.cpp)
    target_link_libraries(test_learning_period_floor_and_control_range PRIVATE adef::adef)
    set_target_properties(test_learning_period_floor_and_control_range PROPERTIES
                          RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}
                          CXX_EXTENSIONS OFF)
    add_test(NAME test_learning_period_floor_and_control_range
             COMMAND test_learning_period_floor_and_control_range
             WORKING_DIRECTORY $<TARGET_FILE_DIR:test_learning_period_floor_and_control_range>)
    set_tests_properties(test_learning_period_floor_and_control_range PROPERTIES TIMEOUT 120)

    add_executable(test_parameter_repair_policy
                   test/test_parameter_repair_policy.cpp)
    target_link_libraries(test_parameter_repair_policy PRIVATE adef::adef)
    target_compile_definitions(test_parameter_repair_policy PRIVATE
                               ADEF_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    set_target_properties(test_parameter_repair_policy PROPERTIES
                          RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}
                          CXX_EXTENSIONS OFF)
    add_test(NAME test_parameter_repair_policy
             COMMAND test_parameter_repair_policy
             WORKING_DIRECTORY $<TARGET_FILE_DIR:test_parameter_repair_policy>)
    set_tests_properties(test_parameter_repair_policy PROPERTIES TIMEOUT 120)

    add_executable(test_two_phase_update_lifecycle
                   test/test_two_phase_update_lifecycle.cpp)
    target_link_libraries(test_two_phase_update_lifecycle PRIVATE adef::adef)
    set_target_properties(test_two_phase_update_lifecycle PROPERTIES
                          RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}
                          CXX_EXTENSIONS OFF)
    add_test(NAME test_two_phase_update_lifecycle
             COMMAND test_two_phase_update_lifecycle
             WORKING_DIRECTORY $<TARGET_FILE_DIR:test_two_phase_update_lifecycle>)
    set_tests_properties(test_two_phase_update_lifecycle PROPERTIES TIMEOUT 120)

    add_executable(test_memory_retention
                   test/test_memory_retention.cpp)
    target_link_libraries(test_memory_retention PRIVATE adef::adef)
    set_target_properties(test_memory_retention PROPERTIES
                          RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}
                          CXX_EXTENSIONS OFF)
    add_test(NAME test_memory_retention
             COMMAND test_memory_retention
             WORKING_DIRECTORY $<TARGET_FILE_DIR:test_memory_retention>)
    set_tests_properties(test_memory_retention PROPERTIES TIMEOUT 120)

    add_executable(test_system_statistics_ordering
                   test/test_system_statistics_ordering.cpp)
    target_link_libraries(test_system_statistics_ordering PRIVATE adef::adef)
    set_target_properties(test_system_statistics_ordering PROPERTIES
                          RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}
                          CXX_EXTENSIONS OFF)
    add_test(NAME test_system_statistics_ordering
             COMMAND test_system_statistics_ordering
             WORKING_DIRECTORY $<TARGET_FILE_DIR:test_system_statistics_ordering>)
    set_tests_properties(test_system_statistics_ordering PROPERTIES TIMEOUT 120)

    add_executable(test_problem_kind
                   test/test_problem_kind.cpp)
    target_link_libraries(test_problem_kind PRIVATE adef::adef)
    target_compile_definitions(test_problem_kind PRIVATE
                               ADEF_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    set_target_properties(test_problem_kind PROPERTIES
                          RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}
                          CXX_EXTENSIONS OFF)
    add_test(NAME test_problem_kind
             COMMAND test_problem_kind
             WORKING_DIRECTORY $<TARGET_FILE_DIR:test_problem_kind>)
    set_tests_properties(test_problem_kind PROPERTIES TIMEOUT 120)

    add_executable(test_generalized_functions
                   test/test_generalized_functions.cpp)
    target_link_libraries(test_generalized_functions PRIVATE adef::adef)
    set_target_properties(test_generalized_functions PROPERTIES
                          RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}
                          CXX_EXTENSIONS OFF)
    add_test(NAME test_generalized_functions
             COMMAND test_generalized_functions
             WORKING_DIRECTORY $<TARGET_FILE_DIR:test_generalized_functions>)
    set_tests_properties(test_generalized_functions PROPERTIES TIMEOUT 120)

    add_executable(test_direct_init_foundations
                   test/test_direct_init_foundations.cpp)
    target_link_libraries(test_direct_init_foundations PRIVATE adef::adef)
    set_target_properties(test_direct_init_foundations PROPERTIES
                          RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}
                          CXX_EXTENSIONS OFF)
    add_test(NAME test_direct_init_foundations
             COMMAND test_direct_init_foundations
             WORKING_DIRECTORY $<TARGET_FILE_DIR:test_direct_init_foundations>)
    set_tests_properties(test_direct_init_foundations PROPERTIES TIMEOUT 120)

    add_executable(test_direct_init_cm_and_functions
                   test/test_direct_init_cm_and_functions.cpp)
    target_link_libraries(test_direct_init_cm_and_functions PRIVATE adef::adef)
    set_target_properties(test_direct_init_cm_and_functions PROPERTIES
                          RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}
                          CXX_EXTENSIONS OFF)
    add_test(NAME test_direct_init_cm_and_functions
             COMMAND test_direct_init_cm_and_functions
             WORKING_DIRECTORY $<TARGET_FILE_DIR:test_direct_init_cm_and_functions>)
    set_tests_properties(test_direct_init_cm_and_functions PROPERTIES TIMEOUT 120)

    add_executable(test_direct_init_orchestration
                   test/test_direct_init_orchestration.cpp)
    target_link_libraries(test_direct_init_orchestration PRIVATE adef::adef)
    target_compile_definitions(test_direct_init_orchestration PRIVATE
                               ADEF_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    set_target_properties(test_direct_init_orchestration PROPERTIES
                          RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}
                          CXX_EXTENSIONS OFF)
    add_test(NAME test_direct_init_orchestration
             COMMAND test_direct_init_orchestration
             WORKING_DIRECTORY $<TARGET_FILE_DIR:test_direct_init_orchestration>)
    set_tests_properties(test_direct_init_orchestration PROPERTIES TIMEOUT 120)
endif()
