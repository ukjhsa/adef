#include <any>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "adef.h"
#include "Configuration.h"
#include "Individual.h"
#include "Parameters.h"
#include "Population.h"
#include "Problem.h"
#include "PrototypeManager.h"
#include "Random.h"
#include "Repository.h"
#include "cm/cm.h"
#include "problem/basic/Sphere.h"

namespace {

bool require(bool condition, const std::string& message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << std::endl;
        return false;
    }
    return true;
}

template<typename ExceptionType, typename Callable>
bool require_throws(Callable&& fn, const std::string& message)
{
    try {
        fn();
    }
    catch (const ExceptionType&) {
        return true;
    }
    catch (const std::exception& ex) {
        std::cerr << "FAIL: " << message << " (caught unexpected exception: "
                  << ex.what() << ")" << std::endl;
        return false;
    }
    catch (...) {
        std::cerr << "FAIL: " << message << " (caught unknown exception)" << std::endl;
        return false;
    }
    std::cerr << "FAIL: " << message << " (no exception thrown)" << std::endl;
    return false;
}

bool approx_equal(double lhs, double rhs, double tolerance = 1e-12)
{
    return std::isfinite(lhs) && std::isfinite(rhs) && std::abs(lhs - rhs) <= tolerance;
}

adef::Configuration load_json_config(const std::string& json_text,
                                     const std::string& filename)
{
    {
        std::ofstream ofs(filename, std::ios::binary);
        if (!ofs.is_open()) {
            throw std::runtime_error("Failed to create temp JSON: " + filename);
        }
        ofs << json_text;
    }

    adef::Configuration config;
    const bool loaded = config.load_config(filename);
    std::remove(filename.c_str());
    if (!loaded) {
        throw std::runtime_error("Failed to load test JSON: " + filename);
    }
    return config;
}

class TestRepository : public adef::Repository
{
public:
    explicit TestRepository(std::uint32_t seed = 42u)
    {
        parameters_ = std::make_shared<adef::Parameters>();
        random_ = std::make_shared<adef::Random>(seed);
        problem_ = std::make_shared<adef::Sphere>(2);
    }

    void set_population(std::shared_ptr<adef::Population> pop) { population_ = std::move(pop); }
    void set_offspring(std::shared_ptr<adef::Population> off) { offspring_ = std::move(off); }
    void set_problem(std::shared_ptr<adef::Problem> prob) { problem_ = std::move(prob); }
};

std::shared_ptr<adef::Individual> make_individual_with_fitness(double fitness)
{
    return std::make_shared<adef::Individual>(
        std::vector<double>{0.0, 0.0},
        std::vector<double>{fitness},
        fitness);
}

std::shared_ptr<adef::Population> make_population_with_fitness(const std::vector<double>& fits)
{
    std::vector<std::shared_ptr<adef::Individual>> inds;
    inds.reserve(fits.size());
    for (double f : fits) {
        inds.push_back(make_individual_with_fitness(f));
    }
    return std::make_shared<adef::Population>(std::move(inds));
}

// Compile-time SFINAE detectors for restricted subclass setters
template<typename T, typename = void>
struct has_set_lower_bound : std::false_type {};
template<typename T>
struct has_set_lower_bound<
    T,
    std::void_t<decltype(std::declval<T&>().set_lower_bound(
        std::declval<std::shared_ptr<adef::RealFunction>>()))>>
    : std::true_type {};

template<typename T, typename = void>
struct has_set_upper_bound : std::false_type {};
template<typename T>
struct has_set_upper_bound<
    T,
    std::void_t<decltype(std::declval<T&>().set_upper_bound(
        std::declval<std::shared_ptr<adef::RealFunction>>()))>>
    : std::true_type {};

template<typename T, typename = void>
struct has_set_scale : std::false_type {};
template<typename T>
struct has_set_scale<
    T,
    std::void_t<decltype(std::declval<T&>().set_scale(
        std::declval<std::shared_ptr<adef::RealFunction>>()))>>
    : std::true_type {};

template<typename T, typename = void>
struct has_set_rand : std::false_type {};
template<typename T>
struct has_set_rand<
    T,
    std::void_t<decltype(std::declval<T&>().set_rand(
        std::declval<std::shared_ptr<adef::RealFunction>>()))>>
    : std::true_type {};

template<typename T, typename = void>
struct has_set_function : std::false_type {};
template<typename T>
struct has_set_function<
    T,
    std::void_t<decltype(std::declval<T&>().set_function(
        std::declval<std::shared_ptr<adef::ControlFunction>>()))>>
    : std::true_type {};

// Static contract checks: C++17 aggregate Config structs
static_assert(std::is_aggregate_v<adef::WeightedAverageFunction::Config>,
              "WeightedAverageFunction::Config must be a C++17 aggregate");
static_assert(std::is_aggregate_v<adef::RealRouletteWheelSelectionFunction::Config>,
              "RealRouletteWheelSelectionFunction::Config must be a C++17 aggregate");
static_assert(std::is_aggregate_v<adef::RealControlRouletteWheelSelectionFunction::Config>,
              "RealControlRouletteWheelSelectionFunction::Config must be a C++17 aggregate");
static_assert(std::is_aggregate_v<adef::FitnessGuidedFunction::Config>,
              "FitnessGuidedFunction::Config must be a C++17 aggregate");
static_assert(std::is_aggregate_v<adef::IsadeCrFunction::Config>,
              "IsadeCrFunction::Config must be a C++17 aggregate");
static_assert(std::is_aggregate_v<adef::IsadeFFunction::Config>,
              "IsadeFFunction::Config must be a C++17 aggregate");
static_assert(std::is_aggregate_v<adef::RealControlMechanism::Config>,
              "RealControlMechanism::Config must be a C++17 aggregate");
static_assert(std::is_aggregate_v<adef::RealControlControlMechanism::Config>,
              "RealControlControlMechanism::Config must be a C++17 aggregate");
static_assert(std::is_aggregate_v<adef::RealIndirectControlMechanism::Config>,
              "RealIndirectControlMechanism::Config must be a C++17 aggregate");
static_assert(std::is_aggregate_v<adef::SadeCrControlMechanism::Config>,
              "SadeCrControlMechanism::Config must be a C++17 aggregate");
static_assert(std::is_aggregate_v<adef::SdeFControlMechanism::Config>,
              "SdeFControlMechanism::Config must be a C++17 aggregate");

// Static contract checks: default constructibility preserved for PrototypeManager
static_assert(std::is_default_constructible_v<adef::RealSingleControlParameter>);
static_assert(std::is_default_constructible_v<adef::RealControlSingleControlParameter>);
static_assert(std::is_default_constructible_v<adef::RealMultipleControlParameter>);
static_assert(std::is_default_constructible_v<adef::RealControlMultipleControlParameter>);
static_assert(std::is_default_constructible_v<adef::SingleControlFunction>);
static_assert(std::is_default_constructible_v<adef::MultipleControlFunction>);
static_assert(std::is_default_constructible_v<adef::RealConstantFunction>);
static_assert(std::is_default_constructible_v<adef::RealControlConstantFunction>);
static_assert(std::is_default_constructible_v<adef::RealVariableFunction>);
static_assert(std::is_default_constructible_v<adef::RealControlVariableFunction>);
static_assert(std::is_default_constructible_v<adef::RealRandomSelectionFunction>);
static_assert(std::is_default_constructible_v<adef::RealMedianFunction>);
static_assert(std::is_default_constructible_v<adef::WeightedAverageFunction>);
static_assert(std::is_default_constructible_v<adef::RealRouletteWheelSelectionFunction>);
static_assert(std::is_default_constructible_v<adef::RealLearningPeriodFunction>);
static_assert(std::is_default_constructible_v<adef::RealUniformDisFunction>);
static_assert(std::is_default_constructible_v<adef::IntegerUniformDisFunction>);
static_assert(std::is_default_constructible_v<adef::RealNormalDisFunction>);
static_assert(std::is_default_constructible_v<adef::RealCauchyDisFunction>);
static_assert(std::is_default_constructible_v<adef::RealProbabilisticSwitchFunction>);
static_assert(std::is_default_constructible_v<adef::FitnessGuidedFunction>);
static_assert(std::is_default_constructible_v<adef::IsadeCrFunction>);
static_assert(std::is_default_constructible_v<adef::IsadeFFunction>);
static_assert(std::is_default_constructible_v<adef::JdeCrFunction>);
static_assert(std::is_default_constructible_v<adef::JdeFFunction>);
static_assert(std::is_default_constructible_v<adef::ExtremumRatioFunction>);
static_assert(std::is_default_constructible_v<adef::DepdFFunction>);
static_assert(std::is_default_constructible_v<adef::DifferentialCombinationFunction>);
static_assert(std::is_default_constructible_v<adef::SdeFFunction>);
static_assert(std::is_default_constructible_v<adef::RealControlMechanism>);
static_assert(std::is_default_constructible_v<adef::RealIndirectControlMechanism>);
static_assert(std::is_default_constructible_v<adef::SadeCrControlMechanism>);
static_assert(std::is_default_constructible_v<adef::SdeFControlMechanism>);

// Static contract checks: restricted subclass setter deletion
static_assert(has_set_lower_bound<adef::FitnessGuidedFunction>::value &&
              has_set_upper_bound<adef::FitnessGuidedFunction>::value);
static_assert(!has_set_lower_bound<adef::IsadeCrFunction>::value &&
              !has_set_upper_bound<adef::IsadeCrFunction>::value);
static_assert(!has_set_lower_bound<adef::IsadeFFunction>::value &&
              !has_set_upper_bound<adef::IsadeFFunction>::value);
static_assert(has_set_scale<adef::DifferentialCombinationFunction>::value &&
              !has_set_scale<adef::SdeFFunction>::value &&
              has_set_rand<adef::SdeFFunction>::value);
static_assert(has_set_function<adef::RealControlMechanism>::value &&
              !has_set_function<adef::RealIndirectControlMechanism>::value);

// ============================================================================
// 1. ControlParameter & ControlFunction
// ============================================================================
bool test_control_parameters()
{
    // SingleControlParameter<double>: default, constant, function, clear, clone
    adef::RealSingleControlParameter sp_def;
    if (!require(!sp_def.constant_initial_value().has_value() &&
                     sp_def.initial_value_function() == nullptr &&
                     !sp_def.is_already_generated(0) &&
                     approx_equal(sp_def.load(0), 0.0),
                 "Default SingleControlParameter state mismatch")) {
        return false;
    }

    adef::RealSingleControlParameter sp_const(0.75);
    if (!require(sp_const.constant_initial_value().has_value() &&
                     approx_equal(*sp_const.constant_initial_value(), 0.75) &&
                     sp_const.initial_value_function() == nullptr &&
                     approx_equal(sp_const.load(0), 0.75) &&
                     !sp_const.is_already_generated(0),
                 "Constant SingleControlParameter ctor mismatch")) {
        return false;
    }

    auto init_fn = std::make_shared<adef::RealConstantFunction>(0.4);
    adef::RealSingleControlParameter sp_fn(init_fn);
    if (!require(!sp_fn.constant_initial_value().has_value() &&
                     sp_fn.initial_value_function() == init_fn &&
                     !sp_fn.is_already_generated(0),
                 "Function SingleControlParameter ctor must directly hold shared_ptr")) {
        return false;
    }

    if (!require_throws<std::invalid_argument>(
            []() {
                std::shared_ptr<adef::RealFunction> null_fn;
                adef::RealSingleControlParameter bad(null_fn);
            },
            "SingleControlParameter(null Function) must throw std::invalid_argument")) {
        return false;
    }

    // Mutate and test atomic failure preservation + already_generated reset
    sp_const.save(0.9, 0);
    if (!require(sp_const.is_already_generated(0), "save() should mark already_generated")) {
        return false;
    }
    if (!require_throws<std::invalid_argument>(
            [&]() {
                std::shared_ptr<adef::RealFunction> null_fn;
                sp_const.set_initial_value(null_fn);
            },
            "SingleControlParameter::set_initial_value(null) must throw")) {
        return false;
    }
    if (!require(sp_const.is_already_generated(0) &&
                     sp_const.constant_initial_value().has_value() &&
                     approx_equal(*sp_const.constant_initial_value(), 0.75) &&
                     approx_equal(sp_const.load(0), 0.9),
                 "Failed set_initial_value must preserve prior SingleControlParameter state")) {
        return false;
    }

    sp_const.set_initial_value(init_fn);
    if (!require(!sp_const.is_already_generated(0) &&
                     !sp_const.constant_initial_value().has_value() &&
                     sp_const.initial_value_function() == init_fn &&
                     approx_equal(sp_const.load(0), 0.0),
                 "set_initial_value(Function) must reset already_generated and clear constant")) {
        return false;
    }

    sp_const.set_initial_value(0.25);
    if (!require(!sp_const.is_already_generated(0) &&
                     sp_const.constant_initial_value().has_value() &&
                     approx_equal(*sp_const.constant_initial_value(), 0.25) &&
                     sp_const.initial_value_function() == nullptr &&
                     approx_equal(sp_const.load(0), 0.25),
                 "set_initial_value(Object) must clear function and populate object")) {
        return false;
    }

    sp_const.clear_initial_value();
    if (!require(!sp_const.constant_initial_value().has_value() &&
                     sp_const.initial_value_function() == nullptr &&
                     !sp_const.is_already_generated(0) &&
                     approx_equal(sp_const.load(0), 0.0),
                 "clear_initial_value() must clear all initial-value metadata")) {
        return false;
    }

    // IntegerSingleControlParameter(0) must resolve to int overload, not null shared_ptr
    adef::IntegerSingleControlParameter isp_zero(0);
    if (!require(isp_zero.constant_initial_value().has_value() &&
                     *isp_zero.constant_initial_value() == 0,
                 "IntegerSingleControlParameter(0) must bind to Object overload")) {
        return false;
    }

    // MultipleControlParameter<double>: constructors, order-independent setters, clone
    adef::RealMultipleControlParameter mp_n(3);
    if (!require(mp_n.number_of_objects() == 3 &&
                     !mp_n.constant_initial_value().has_value() &&
                     mp_n.initial_value_function() == nullptr &&
                     approx_equal(mp_n.load(2), 0.0),
                 "MultipleControlParameter(n) mismatch")) {
        return false;
    }

    adef::RealMultipleControlParameter mp_nc(4, 0.5);
    if (!require(mp_nc.number_of_objects() == 4 &&
                     mp_nc.constant_initial_value().has_value() &&
                     approx_equal(*mp_nc.constant_initial_value(), 0.5) &&
                     approx_equal(mp_nc.load(3), 0.5) &&
                     !mp_nc.is_already_generated(3),
                 "MultipleControlParameter(n, const) mismatch")) {
        return false;
    }

    adef::RealMultipleControlParameter mp_nf(2, init_fn);
    if (!require(mp_nf.number_of_objects() == 2 &&
                     mp_nf.initial_value_function() == init_fn &&
                     !mp_nf.constant_initial_value().has_value(),
                 "MultipleControlParameter(n, fn) must directly hold shared_ptr")) {
        return false;
    }

    if (!require_throws<std::invalid_argument>(
            []() {
                std::shared_ptr<adef::RealFunction> null_fn;
                adef::RealMultipleControlParameter bad(3, null_fn);
            },
            "MultipleControlParameter(n, null fn) must throw")) {
        return false;
    }

    // Order-independent setter consistency: set_initial_value before set_number_of_objects
    adef::RealMultipleControlParameter mp_ord;
    mp_ord.set_initial_value(0.6);
    mp_ord.set_number_of_objects(3);
    if (!require(mp_ord.number_of_objects() == 3 &&
                     approx_equal(mp_ord.load(0), 0.6) &&
                     approx_equal(mp_ord.load(2), 0.6) &&
                     !mp_ord.is_already_generated(1),
                 "set_number_of_objects must fill existing constant initial value")) {
        return false;
    }

    mp_ord.save(0.99, 1);
    if (!require_throws<std::invalid_argument>(
            [&]() {
                std::shared_ptr<adef::RealFunction> null_fn;
                mp_ord.set_initial_value(null_fn);
            },
            "MultipleControlParameter::set_initial_value(null) must throw")) {
        return false;
    }
    if (!require(mp_ord.is_already_generated(1) &&
                     approx_equal(mp_ord.load(1), 0.99) &&
                     approx_equal(*mp_ord.constant_initial_value(), 0.6),
                 "Failed MultipleControlParameter::set_initial_value must preserve state")) {
        return false;
    }

    mp_ord.clear_initial_value();
    if (!require(mp_ord.number_of_objects() == 3 &&
                     !mp_ord.constant_initial_value().has_value() &&
                     mp_ord.initial_value_function() == nullptr &&
                     !mp_ord.is_already_generated(1) &&
                     approx_equal(mp_ord.load(1), 0.0),
                 "MultipleControlParameter::clear_initial_value mismatch")) {
        return false;
    }

    // Clone isolation for function-based initial_value
    auto mp_nf_clone = mp_nf.clone();
    if (!require(mp_nf_clone != nullptr &&
                     mp_nf_clone->initial_value_function() != nullptr &&
                     mp_nf_clone->initial_value_function() != mp_nf.initial_value_function(),
                 "MultipleControlParameter::clone must deep-copy initial_value_function")) {
        return false;
    }

    // Non-arithmetic MultipleControlParameter
    adef::RealControlMultipleControlParameter non_arith_mp(5);
    if (!require(non_arith_mp.number_of_objects() == 5 &&
                     !non_arith_mp.constant_initial_value().has_value() &&
                     non_arith_mp.initial_value_function() == nullptr &&
                     non_arith_mp.load(4) == nullptr,
                 "Non-arithmetic MultipleControlParameter(5) mismatch")) {
        return false;
    }
    non_arith_mp.set_number_of_objects(2);
    if (!require(non_arith_mp.number_of_objects() == 2,
                 "Non-arithmetic MultipleControlParameter::set_number_of_objects mismatch")) {
        return false;
    }

    return true;
}

bool test_control_functions()
{
    auto fn_a = std::make_shared<adef::RealVariableFunction>(1.0);
    auto fn_b = std::make_shared<adef::RealVariableFunction>(2.0);

    // SingleControlFunction
    adef::SingleControlFunction scf(fn_a);
    if (!require(scf.function() == fn_a &&
                     scf.at(0) == fn_a &&
                     scf.number_of_functions() == 1,
                 "SingleControlFunction must directly own passed BaseFunction")) {
        return false;
    }
    if (!require_throws<std::invalid_argument>(
            []() { adef::SingleControlFunction bad(nullptr); },
            "SingleControlFunction(nullptr) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { scf.set_function(nullptr); },
            "SingleControlFunction::set_function(nullptr) must throw")) {
        return false;
    }
    if (!require(scf.function() == fn_a,
                 "Failed SingleControlFunction::set_function must preserve prior function")) {
        return false;
    }
    scf.set_function(fn_b);
    if (!require(scf.function() == fn_b, "SingleControlFunction::set_function update failed")) {
        return false;
    }

    adef::SingleControlFunction scf_empty;
    auto repos = std::make_shared<TestRepository>();
    if (!require_throws<std::logic_error>(
            [&]() { scf_empty.init(repos); },
            "Empty SingleControlFunction::init must throw std::logic_error")) {
        return false;
    }

    auto scf_clone = scf.clone();
    if (!require(scf_clone != nullptr &&
                     scf_clone->function() != nullptr &&
                     scf_clone->function() != scf.function(),
                 "SingleControlFunction::clone must deep-copy managed function")) {
        return false;
    }

    // MultipleControlFunction: prototype-cloning ctor & setter
    adef::MultipleControlFunction mcf_proto(3, fn_a);
    if (!require(mcf_proto.number_of_functions() == 3 &&
                     mcf_proto.at(0) != fn_a &&
                     mcf_proto.at(1) != fn_a &&
                     mcf_proto.at(0) != mcf_proto.at(1),
                 "MultipleControlFunction(count, prototype) must clone independently")) {
        return false;
    }
    mcf_proto.at(0)->record({9.0});
    if (!require(approx_equal(std::dynamic_pointer_cast<adef::RealFunction>(mcf_proto.at(0))->generate(), 9.0) &&
                     approx_equal(std::dynamic_pointer_cast<adef::RealFunction>(mcf_proto.at(1))->generate(), 1.0) &&
                     approx_equal(fn_a->generate(), 1.0),
                 "Cloned MultipleControlFunction slots must have isolated mutable state")) {
        return false;
    }
    if (!require_throws<std::invalid_argument>(
            []() { adef::MultipleControlFunction bad(2, nullptr); },
            "MultipleControlFunction(count, nullptr) must throw")) {
        return false;
    }

    // MultipleControlFunction: explicit vector ctor & setter (direct ownership)
    adef::MultipleControlFunction mcf_vec(
        std::vector<std::shared_ptr<adef::BaseFunction>>{fn_a, fn_b});
    if (!require(mcf_vec.number_of_functions() == 2 &&
                     mcf_vec.functions().size() == 2 &&
                     mcf_vec.at(0) == fn_a &&
                     mcf_vec.at(1) == fn_b,
                 "MultipleControlFunction(vector) must store shared_ptr elements directly")) {
        return false;
    }
    if (!require_throws<std::invalid_argument>(
            [&]() {
                mcf_vec.set_functions(
                    std::vector<std::shared_ptr<adef::BaseFunction>>{fn_a, nullptr});
            },
            "MultipleControlFunction::set_functions with null element must throw")) {
        return false;
    }
    if (!require(mcf_vec.number_of_functions() == 2 && mcf_vec.at(1) == fn_b,
                 "Failed MultipleControlFunction::set_functions must preserve prior functions")) {
        return false;
    }

    // Repeated MultipleControlFunction::setup() must atomically replace (not append)
    adef::PrototypeManager pm;
    adef::register_type(pm);
    adef::MultipleControlFunction mcf_setup;
    auto cfg5 = load_json_config(R"({
        "classname": "MultipleControlFunction",
        "number_of_functions": 5,
        "Function": { "classname": "RealConstantFunction", "object": 0.5 }
    })", "test_dicf_mcf_5.json");
    auto cfg2 = load_json_config(R"({
        "classname": "MultipleControlFunction",
        "number_of_functions": 2,
        "Function": { "classname": "RealConstantFunction", "object": 0.9 }
    })", "test_dicf_mcf_2.json");
    mcf_setup.setup(cfg5, pm);
    mcf_setup.setup(cfg2, pm);
    if (!require(mcf_setup.number_of_functions() == 2 &&
                     approx_equal(
                         std::dynamic_pointer_cast<adef::RealFunction>(mcf_setup.at(0))->generate(),
                         0.9),
                 "Repeated MultipleControlFunction::setup must replace prior functions")) {
        return false;
    }

    return true;
}

// ============================================================================
// 2. Value, selection, memory, and scored leaf Functions
// ============================================================================
bool test_leaf_and_memory_functions()
{
    // ConstantFunction: arithmetic, bool, shared_ptr (reject null + clone isolation)
    adef::RealConstantFunction rcf(0.42);
    if (!require(approx_equal(rcf.object(), 0.42) && approx_equal(rcf.generate(), 0.42),
                 "RealConstantFunction ctor/getter mismatch")) {
        return false;
    }
    rcf.set_object(0.84);
    if (!require(approx_equal(rcf.object(), 0.84), "RealConstantFunction::set_object mismatch")) {
        return false;
    }

    adef::ConstantFunction<bool> bcf(true);
    if (!require(bcf.object() && bcf.generate(), "ConstantFunction<bool> mismatch")) {
        return false;
    }

    auto inner_var = std::make_shared<adef::RealVariableFunction>(3.0);
    adef::RealControlConstantFunction rccf(inner_var);
    inner_var->set_object(99.0);
    if (!require(rccf.object() != nullptr &&
                     rccf.object() != inner_var &&
                     approx_equal(rccf.object()->generate(), 3.0),
                 "ControlConstantFunction must clone via ControlledObject::create")) {
        return false;
    }
    if (!require_throws<std::invalid_argument>(
            []() { adef::RealControlConstantFunction bad(nullptr); },
            "ControlConstantFunction(nullptr) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { rccf.set_object(nullptr); },
            "ControlConstantFunction::set_object(nullptr) must throw")) {
        return false;
    }
    if (!require(rccf.object() != nullptr && approx_equal(rccf.object()->generate(), 3.0),
                 "Failed ControlConstantFunction::set_object must preserve prior object")) {
        return false;
    }

    // VariableFunction: arithmetic & shared_ptr (allowing empty/null + clone isolation)
    adef::RealVariableFunction rvf(1.5);
    if (!require(approx_equal(rvf.object(), 1.5) && approx_equal(rvf.generate(), 1.5),
                 "RealVariableFunction ctor/getter mismatch")) {
        return false;
    }
    rvf.set_object(2.5);
    if (!require(approx_equal(rvf.object(), 2.5), "RealVariableFunction::set_object mismatch")) {
        return false;
    }

    adef::RealControlVariableFunction rcvf_empty(nullptr);
    if (!require(rcvf_empty.object() == nullptr && rcvf_empty.generate() == nullptr,
                 "ControlVariableFunction must allow null/empty value")) {
        return false;
    }
    rcvf_empty.set_object(inner_var);
    inner_var->set_object(-5.0);
    if (!require(rcvf_empty.object() != nullptr &&
                     rcvf_empty.object() != inner_var &&
                     approx_equal(rcvf_empty.object()->generate(), 99.0),
                 "ControlVariableFunction must clone non-null ControlledObject")) {
        return false;
    }
    rcvf_empty.set_object(nullptr);
    if (!require(rcvf_empty.object() == nullptr,
                 "ControlVariableFunction::set_object(nullptr) must clear object")) {
        return false;
    }

    // RandomSelectionFunction: arithmetic & shared_ptr (non-empty, no nulls, clone isolation)
    adef::RealRandomSelectionFunction rrsf({0.1, 0.9});
    if (!require(rrsf.objects().size() == 2 && approx_equal(rrsf.objects()[0], 0.1),
                 "RealRandomSelectionFunction ctor/getter mismatch")) {
        return false;
    }
    if (!require_throws<std::invalid_argument>(
            []() { adef::RealRandomSelectionFunction bad(std::vector<double>{}); },
            "RandomSelectionFunction({}) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { rrsf.set_objects({}); },
            "RandomSelectionFunction::set_objects({}) must throw")) {
        return false;
    }
    if (!require(rrsf.objects().size() == 2,
                 "Failed RandomSelectionFunction::set_objects must preserve prior objects")) {
        return false;
    }

    auto cand = std::make_shared<adef::RealVariableFunction>(7.0);
    adef::RealControlRandomSelectionFunction rcrsf({cand, cand});
    auto rcrsf_objs = rcrsf.objects();
    if (!require(rcrsf_objs.size() == 2 &&
                     rcrsf_objs[0] != cand &&
                     rcrsf_objs[1] != cand &&
                     rcrsf_objs[0] != rcrsf_objs[1],
                 "ControlRandomSelectionFunction must clone every candidate independently")) {
        return false;
    }
    if (!require_throws<std::invalid_argument>(
            [&]() { adef::RealControlRandomSelectionFunction bad({cand, nullptr}); },
            "ControlRandomSelectionFunction with null element must throw")) {
        return false;
    }

    // MedianFunction: ctor, setters, getters, initial_value retention & shrink safety
    adef::RealMedianFunction med(4, 0.5, adef::MemoryRetention::Rolling);
    if (!require(med.storage_size() == 4 &&
                     approx_equal(med.initial_value(), 0.5) &&
                     approx_equal(med.generate(), 0.5) &&
                     med.memory_retention() == adef::MemoryRetention::Rolling,
                 "MedianFunction ctor/getters mismatch")) {
        return false;
    }
    med.record({0.2});
    med.record({0.8});
    med.record({1.0});
    med.consolidate();
    if (!require(approx_equal(med.generate(), 0.8) &&
                     approx_equal(med.initial_value(), 0.5),
                 "MedianFunction::initial_value() must remain 0.5 after consolidate()")) {
        return false;
    }
    // Shrinking storage_size must safely reset circular buffer without out-of-bounds access
    med.set_storage_size(2);
    med.record({0.1});
    med.record({0.3});
    med.record({0.7});
    med.consolidate();
    if (!require(med.storage_size() == 2 && approx_equal(med.generate(), 0.5),
                 "MedianFunction shrink + rolling FIFO must compute median of {0.3, 0.7}")) {
        return false;
    }
    med.set_initial_value(0.25);
    if (!require(approx_equal(med.initial_value(), 0.25) && approx_equal(med.generate(), 0.25),
                 "MedianFunction::set_initial_value must update initial_value and current median")) {
        return false;
    }
    if (!require_throws<std::invalid_argument>(
            []() {
                adef::RealMedianFunction bad(
                    5, 0.5, static_cast<adef::MemoryRetention>(99));
            },
            "MedianFunction with invalid MemoryRetention must throw")) {
        return false;
    }

    // WeightedAverageFunction & ScoredFunction
    auto sf = std::make_shared<adef::ImprovedPercentageScoringFunction>();
    adef::WeightedAverageFunction waf(adef::WeightedAverageFunction::Config{
        sf, 3, 0.5, adef::MemoryRetention::Rolling
    });
    if (!require(waf.scoring_function() == sf &&
                     waf.object_size() == 3 &&
                     approx_equal(waf.initial_value(), 0.5) &&
                     approx_equal(waf.generate(), 0.5) &&
                     waf.memory_retention() == adef::MemoryRetention::Rolling,
                 "WeightedAverageFunction(Config) mismatch")) {
        return false;
    }
    if (!require_throws<std::invalid_argument>(
            []() {
                adef::WeightedAverageFunction bad(adef::WeightedAverageFunction::Config{
                    nullptr, 3, 0.5, adef::MemoryRetention::Reset
                });
            },
            "WeightedAverageFunction(null scoring_function) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { waf.set_scoring_function(nullptr); },
            "ScoredFunction::set_scoring_function(nullptr) must throw")) {
        return false;
    }
    if (!require(waf.scoring_function() == sf,
                 "Failed set_scoring_function must preserve prior scoring_function")) {
        return false;
    }
    auto p_ind = make_individual_with_fitness(10.0);
    auto o_ind = make_individual_with_fitness(4.0);
    waf.record({0.9}, p_ind, o_ind);
    waf.consolidate();
    if (!require(approx_equal(waf.generate(), 0.9) && approx_equal(waf.initial_value(), 0.5),
                 "WeightedAverageFunction::initial_value() must remain 0.5 after consolidate()")) {
        return false;
    }
    waf.set_object_size(1);
    waf.record({0.2}, p_ind, o_ind);
    waf.record({0.4}, p_ind, o_ind);
    waf.consolidate();
    if (!require(waf.object_size() == 1 && approx_equal(waf.generate(), 0.4),
                 "WeightedAverageFunction shrink must safely reset buffer")) {
        return false;
    }
    waf.set_initial_value(0.6);
    if (!require(approx_equal(waf.initial_value(), 0.6) && approx_equal(waf.generate(), 0.6),
                 "WeightedAverageFunction::set_initial_value mismatch")) {
        return false;
    }

    // RouletteWheelSelectionFunction: arithmetic & Control variants
    auto ssf = std::make_shared<adef::SuccessScoringFunction>();
    adef::RealRouletteWheelSelectionFunction rws(
        adef::RealRouletteWheelSelectionFunction::Config{
            ssf, 5, {0.2, 0.8}, 0.01, adef::MemoryRetention::Rolling
        });
    if (!require(rws.scoring_function() == ssf &&
                     rws.score_size() == 5 &&
                     rws.objects().size() == 2 &&
                     approx_equal(rws.probability_floor(), 0.01) &&
                     rws.memory_retention() == adef::MemoryRetention::Rolling,
                 "RouletteWheelSelectionFunction(Config) mismatch")) {
        return false;
    }
    const double nan = std::numeric_limits<double>::quiet_NaN();
    if (!require_throws<std::invalid_argument>(
            [&]() {
                adef::RealRouletteWheelSelectionFunction bad(
                    adef::RealRouletteWheelSelectionFunction::Config{
                        nullptr, 5, {0.2, 0.8}, 0.0, adef::MemoryRetention::Reset
                    });
            },
            "RWS(null scoring_function) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() {
                adef::RealRouletteWheelSelectionFunction bad(
                    adef::RealRouletteWheelSelectionFunction::Config{
                        ssf, 5, {}, 0.0, adef::MemoryRetention::Reset
                    });
            },
            "RWS(empty objects) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() {
                adef::RealRouletteWheelSelectionFunction bad(
                    adef::RealRouletteWheelSelectionFunction::Config{
                        ssf, 5, {0.2}, -0.1, adef::MemoryRetention::Reset
                    });
            },
            "RWS(negative probability_floor) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() {
                adef::RealRouletteWheelSelectionFunction bad(
                    adef::RealRouletteWheelSelectionFunction::Config{
                        ssf, 5, {0.2}, nan, adef::MemoryRetention::Reset
                    });
            },
            "RWS(NaN probability_floor) must throw")) {
        return false;
    }

    adef::RealControlRouletteWheelSelectionFunction crws(
        adef::RealControlRouletteWheelSelectionFunction::Config{
            ssf, 10, {cand, cand}, 0.01, adef::MemoryRetention::Reset
        });
    auto crws_objs = crws.objects();
    if (!require(crws_objs.size() == 2 &&
                     crws_objs[0] != cand &&
                     crws_objs[1] != cand &&
                     crws_objs[0] != crws_objs[1],
                 "ControlRWS must clone each candidate independently")) {
        return false;
    }
    if (!require_throws<std::invalid_argument>(
            [&]() { crws.set_objects({cand, nullptr}); },
            "ControlRWS::set_objects with null element must throw")) {
        return false;
    }
    if (!require(crws.objects().size() == 2,
                 "Failed ControlRWS::set_objects must preserve prior objects")) {
        return false;
    }
    crws.set_score_size(4);
    if (!require(crws.score_size() == 4, "ControlRWS::set_score_size mismatch")) {
        return false;
    }

    return true;
}

// ============================================================================
// 3. LearningPeriodFunction without PrototypeManager
// ============================================================================
bool test_learning_period_without_pm()
{
    auto med = std::make_shared<adef::RealMedianFunction>(50, 0.5);

    // Direct construction and full SlidingWindow execution without any PrototypeManager
    adef::RealLearningPeriodFunction lp_sw(med, 2, adef::LearningPeriodMode::SlidingWindow);
    if (!require(lp_sw.learning_period() == 2 &&
                     lp_sw.mode() == adef::LearningPeriodMode::SlidingWindow &&
                     lp_sw.get_function("object") != nullptr &&
                     lp_sw.get_function("object") != med &&
                     std::dynamic_pointer_cast<adef::IntegerVariableFunction>(
                         lp_sw.BaseFunction::get_function("generation")) != nullptr,
                 "LearningPeriodFunction must clone object and instantiate generation without PM")) {
        return false;
    }

    // Gen 1: record 0.1 -> warm-up (< LP=2), median stays 0.5
    lp_sw.record({0.1}, "object");
    lp_sw.record({1}, "generation");
    lp_sw.consolidate();
    if (!require(approx_equal(lp_sw.generate(), 0.5),
                 "SlidingWindow Gen 1 must warm up without consolidating")) {
        return false;
    }
    // Gen 2: record 0.3 -> window [1, 2] = {0.1, 0.3} -> median = 0.2
    lp_sw.record({0.3}, "object");
    lp_sw.record({2}, "generation");
    lp_sw.consolidate();
    if (!require(approx_equal(lp_sw.generate(), 0.2),
                 "SlidingWindow Gen 2 must consolidate over [1, 2]")) {
        return false;
    }
    // Gen 3: record 0.9 -> window [2, 3] = {0.3, 0.9} -> median = 0.6 (Gen 1 evicted)
    lp_sw.record({0.9}, "object");
    lp_sw.record({3}, "generation");
    lp_sw.consolidate();
    if (!require(approx_equal(lp_sw.generate(), 0.6),
                 "SlidingWindow Gen 3 must evict Gen 1 and consolidate over [2, 3]")) {
        return false;
    }

    // Progressive assembly via setters (different orderings)
    adef::RealLearningPeriodFunction lp_prog;
    if (!require_throws<std::logic_error>(
            [&]() { (void)lp_prog.generate(); },
            "Default LearningPeriodFunction::generate() without object must throw std::logic_error")) {
        return false;
    }
    lp_prog.set_object(med);
    lp_prog.set_learning_period(2);
    lp_prog.set_mode(adef::LearningPeriodMode::SlidingWindow);
    lp_prog.record({0.2}, "object");
    lp_prog.record({1}, "generation");
    lp_prog.consolidate();
    lp_prog.record({0.6}, "object");
    lp_prog.record({2}, "generation");
    lp_prog.consolidate();
    if (!require(approx_equal(lp_prog.generate(), 0.4),
                 "Setter-assembled LearningPeriodFunction must propagate generation-window mode")) {
        return false;
    }

    // Invariant enforcement: null, invalid mode, nested LP, SlidingWindow + Rolling
    auto rolling_med = std::make_shared<adef::RealMedianFunction>(
        10, 0.5, adef::MemoryRetention::Rolling);
    auto inner_lp = std::make_shared<adef::RealLearningPeriodFunction>(med, 2);
    auto wrapped_inner_lp = std::make_shared<adef::RealNormalDisFunction>(
        inner_lp, std::make_shared<adef::RealConstantFunction>(0.1));

    if (!require_throws<std::invalid_argument>(
            []() { adef::RealLearningPeriodFunction bad(nullptr, 5); },
            "LP(nullptr, 5) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() {
                adef::RealLearningPeriodFunction bad(
                    med, 5, static_cast<adef::LearningPeriodMode>(42));
            },
            "LP with invalid mode enumerator must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { adef::RealLearningPeriodFunction bad(inner_lp, 5); },
            "Direct nested LP in ctor must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { adef::RealLearningPeriodFunction bad(wrapped_inner_lp, 5); },
            "Indirect nested LP in ctor must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() {
                adef::RealLearningPeriodFunction bad(
                    rolling_med, 5, adef::LearningPeriodMode::SlidingWindow);
            },
            "LP(SlidingWindow + Rolling) in ctor must throw")) {
        return false;
    }

    // FixedPeriod + Rolling is valid, then switching to SlidingWindow must fail atomically
    adef::RealLearningPeriodFunction lp_fp_rolling(
        rolling_med, 3, adef::LearningPeriodMode::FixedPeriod);
    if (!require_throws<std::invalid_argument>(
            [&]() { lp_fp_rolling.set_mode(adef::LearningPeriodMode::SlidingWindow); },
            "set_mode(SlidingWindow) on Rolling object must throw")) {
        return false;
    }
    if (!require(lp_fp_rolling.mode() == adef::LearningPeriodMode::FixedPeriod,
                 "Failed set_mode must preserve FixedPeriod")) {
        return false;
    }

    // SlidingWindow + set_object(rolling) must fail atomically
    if (!require_throws<std::invalid_argument>(
            [&]() { lp_sw.set_object(rolling_med); },
            "set_object(Rolling) on SlidingWindow LP must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { lp_sw.set_object(inner_lp); },
            "set_object(nested LP) must throw")) {
        return false;
    }
    if (!require(approx_equal(lp_sw.generate(), 0.6),
                 "Failed set_object must preserve prior LP object and state")) {
        return false;
    }

    return true;
}

// ============================================================================
// 4. Distribution, switch, and generalized/legacy formula Functions
// ============================================================================
bool test_distributions_and_composite_functions()
{
    auto repos1 = std::make_shared<TestRepository>(123u);
    auto repos2 = std::make_shared<TestRepository>(123u);

    // Child-name aliasing hazard: passing the exact same shared_ptr to both slots
    auto shared_c = std::make_shared<adef::RealConstantFunction>(0.5);
    adef::RealNormalDisFunction norm_alias(shared_c, shared_c);
    if (!require(shared_c->function_name() == "root" &&
                     norm_alias.get_function("mean") != nullptr &&
                     norm_alias.get_function("stddev") != nullptr &&
                     norm_alias.get_function("mean") != norm_alias.get_function("stddev") &&
                     norm_alias.get_function("mean") != shared_c,
                 "RealNormalDisFunction(c, c) must clone children to avoid name aliasing")) {
        return false;
    }
    norm_alias.init(repos1);
    norm_alias.prepare();
    const double n_alias_val = norm_alias.generate();

    adef::RealNormalDisFunction norm_scalar(0.5, 0.5);
    norm_scalar.init(repos2);
    norm_scalar.prepare();
    const double n_scalar_val = norm_scalar.generate();
    if (!require(approx_equal(n_alias_val, n_scalar_val),
                 "NormalDisFunction scalar overload must match FunctionPtr ctor bit-for-bit")) {
        return false;
    }

    // UniformDisFunction & CauchyDisFunction: aliasing, scalar overloads, validation
    adef::RealUniformDisFunction unif_alias(shared_c, shared_c);
    unif_alias.init(repos1);
    unif_alias.prepare();
    if (!require(approx_equal(unif_alias.generate(), 0.5) &&
                     unif_alias.get_function("lower_bound") != unif_alias.get_function("upper_bound"),
                 "RealUniformDisFunction(c, c) aliasing test failed")) {
        return false;
    }

    adef::IntegerUniformDisFunction iunif_scalar(2, 5);
    iunif_scalar.init(repos1);
    iunif_scalar.prepare();
    const int iu = iunif_scalar.generate();
    if (!require(iu >= 2 && iu <= 5, "IntegerUniformDisFunction(2, 5) out of range")) {
        return false;
    }

    adef::RealCauchyDisFunction cauchy_alias(shared_c, shared_c);
    cauchy_alias.init(repos1);
    cauchy_alias.prepare();
    if (!require(std::isfinite(cauchy_alias.generate()) &&
                     cauchy_alias.get_function("location") != cauchy_alias.get_function("scale"),
                 "RealCauchyDisFunction(c, c) aliasing test failed")) {
        return false;
    }

    adef::RealCauchyDisFunction cauchy_scalar(0.0, 1.0);
    cauchy_scalar.init(repos2);
    cauchy_scalar.prepare();
    if (!require(std::isfinite(cauchy_scalar.generate()),
                 "RealCauchyDisFunction(0.0, 1.0) must generate finite sample")) {
        return false;
    }

    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double big = std::numeric_limits<double>::max();
    if (!require_throws<std::invalid_argument>(
            []() { adef::RealUniformDisFunction bad(2.0, 1.0); },
            "RealUniformDisFunction(2.0, 1.0) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { adef::RealUniformDisFunction bad(-big, big); },
            "RealUniformDisFunction with infinite span must throw") ||
        !require_throws<std::invalid_argument>(
            []() { adef::IntegerUniformDisFunction bad(5, 2); },
            "IntegerUniformDisFunction(5, 2) must throw") ||
        !require_throws<std::invalid_argument>(
            []() { adef::RealNormalDisFunction bad(0.0, -0.1); },
            "RealNormalDisFunction(0.0, -0.1) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { adef::RealNormalDisFunction bad(nan, 1.0); },
            "RealNormalDisFunction(NaN, 1.0) must throw") ||
        !require_throws<std::invalid_argument>(
            []() { adef::RealCauchyDisFunction bad(0.0, 0.0); },
            "RealCauchyDisFunction(0.0, 0.0) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { adef::RealNormalDisFunction bad(nullptr, shared_c); },
            "RealNormalDisFunction(nullptr, c) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { norm_scalar.set_mean(nullptr); },
            "NormalDisFunction::set_mean(nullptr) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { unif_alias.set_upper_bound(nullptr); },
            "UniformDisFunction::set_upper_bound(nullptr) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { cauchy_scalar.set_scale(nullptr); },
            "CauchyDisFunction::set_scale(nullptr) must throw")) {
        return false;
    }

    // Setters properly replace named children without duplicates
    norm_scalar.set_mean(std::make_shared<adef::RealConstantFunction>(10.0));
    norm_scalar.set_stddev(std::make_shared<adef::RealConstantFunction>(0.0));
    norm_scalar.prepare();
    if (!require(norm_scalar.get_all_functions().size() == 2 &&
                     approx_equal(norm_scalar.generate(), 10.0),
                 "NormalDisFunction setters must replace existing children cleanly")) {
        return false;
    }

    // ProbabilisticSwitchFunction (arithmetic + Control variant)
    adef::RealProbabilisticSwitchFunction psw(
        shared_c,
        shared_c,
        std::make_shared<adef::RealConstantFunction>(1.0));
    psw.set_candidate(std::make_shared<adef::RealConstantFunction>(0.9));
    psw.init(repos1);
    psw.prepare();
    if (!require(psw.get_all_functions().size() == 3 &&
                     approx_equal(psw.generate(), 0.9),
                 "ProbabilisticSwitchFunction ctor/setter mismatch")) {
        return false;
    }
    if (!require_throws<std::invalid_argument>(
            [&]() { psw.set_probability(nullptr); },
            "ProbabilisticSwitchFunction::set_probability(nullptr) must throw")) {
        return false;
    }

    auto ctrl_c = std::make_shared<adef::RealControlConstantFunction>(
        std::make_shared<adef::RealConstantFunction>(0.3));
    adef::RealControlProbabilisticSwitchFunction cpsw(
        ctrl_c, ctrl_c, std::make_shared<adef::RealConstantFunction>(0.0));
    cpsw.init(repos1);
    cpsw.prepare();
    if (!require(cpsw.generate() != nullptr &&
                     approx_equal(cpsw.generate()->generate(), 0.3),
                 "RealControlProbabilisticSwitchFunction direct construction failed")) {
        return false;
    }

    // FitnessGuidedFunction, IsadeCrFunction, IsadeFFunction
    auto v_obj = std::make_shared<adef::RealVariableFunction>(0.5);
    auto v_best = std::make_shared<adef::RealVariableFunction>(1.0);
    auto v_avg = std::make_shared<adef::RealVariableFunction>(5.0);
    auto v_cur = std::make_shared<adef::RealVariableFunction>(3.0);
    auto c_tau = std::make_shared<adef::RealConstantFunction>(1.0);
    auto c_lb = std::make_shared<adef::RealConstantFunction>(0.2);
    auto c_ub = std::make_shared<adef::RealConstantFunction>(0.8);

    adef::FitnessGuidedFunction fgf(adef::FitnessGuidedFunction::Config{
        v_obj, v_best, adef::FitnessGuidedFunction::BestInputMode::Best,
        v_avg, v_cur, c_tau, c_lb, c_ub
    });
    fgf.init(repos1);
    fgf.prepare();
    // ratio = (3 - 1) / (5 - 1) = 0.5 -> 0.2 + (0.5 - 0.2) * 0.5 = 0.35
    if (!require(fgf.best_input_mode() == adef::FitnessGuidedFunction::BestInputMode::Best &&
                     approx_equal(fgf.generate(), 0.35),
                 "FitnessGuidedFunction(Config) with custom bounds produced unexpected value")) {
        return false;
    }
    // Clearing optional lower_bound restores default 0.0 -> 0.5 * 0.5 = 0.25
    fgf.set_lower_bound(nullptr);
    fgf.set_upper_bound(nullptr);
    fgf.prepare();
    if (!require(fgf.get_function("lower_bound") == nullptr &&
                     fgf.get_function("upper_bound") == nullptr &&
                     approx_equal(fgf.generate(), 0.25),
                 "Clearing FitnessGuidedFunction optional bounds must restore default [0.0, 1.0]")) {
        return false;
    }
    // Switching BestInputMode from Best -> Min removes "best" and attaches "min"
    fgf.set_best_input(v_best, adef::FitnessGuidedFunction::BestInputMode::Min);
    if (!require(fgf.best_input_mode() == adef::FitnessGuidedFunction::BestInputMode::Min &&
                     fgf.get_function("best") == nullptr &&
                     fgf.get_function("min") != nullptr,
                 "set_best_input must remove previous mode child and update mode")) {
        return false;
    }
    if (!require_throws<std::invalid_argument>(
            [&]() {
                fgf.set_best_input(
                    v_best, static_cast<adef::FitnessGuidedFunction::BestInputMode>(99));
            },
            "FitnessGuidedFunction::set_best_input with invalid mode must throw")) {
        return false;
    }

    adef::IsadeCrFunction isade_cr(adef::IsadeCrFunction::Config{
        v_obj, v_best, adef::FitnessGuidedFunction::BestInputMode::Min,
        v_avg, v_cur, c_tau
    });
    adef::IsadeFFunction isade_f(adef::IsadeFFunction::Config{
        v_obj, v_best, adef::FitnessGuidedFunction::BestInputMode::Min,
        v_avg, v_cur, c_tau
    });
    isade_cr.init(repos1);
    isade_cr.prepare();
    isade_f.init(repos1);
    isade_f.prepare();
    // IsadeCr: default lb=0.0 -> 0.25; IsadeF: default lb=0.1 -> 0.1 + 0.4 * 0.5 = 0.30
    if (!require(approx_equal(isade_cr.generate(), 0.25) &&
                     approx_equal(isade_f.generate(), 0.30),
                 "IsadeCrFunction / IsadeFFunction(Config) fixed bounds mismatch")) {
        return false;
    }
    // Polymorphic bound override on Isade* must fail fast
    adef::FitnessGuidedFunction& isade_base = isade_f;
    if (!require_throws<std::invalid_argument>(
            [&]() { isade_base.set_lower_bound(c_lb); },
            "Polymorphic set_lower_bound on IsadeFFunction must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { isade_base.set_upper_bound(c_ub); },
            "Polymorphic set_upper_bound on IsadeFFunction must throw")) {
        return false;
    }

    // JdeCrFunction & JdeFFunction
    adef::JdeCrFunction jde_cr(shared_c, std::make_shared<adef::RealConstantFunction>(0.0));
    jde_cr.init(repos1);
    jde_cr.prepare();
    if (!require(approx_equal(jde_cr.generate(), 0.5), "JdeCrFunction ctor mismatch")) {
        return false;
    }
    adef::JdeFFunction jde_f(shared_c, shared_c, shared_c,
                             std::make_shared<adef::RealConstantFunction>(0.0));
    jde_f.init(repos1);
    jde_f.prepare();
    if (!require(jde_f.get_all_functions().size() == 4 && approx_equal(jde_f.generate(), 0.5),
                 "JdeFFunction ctor aliasing test failed")) {
        return false;
    }
    if (!require_throws<std::invalid_argument>(
            [&]() { jde_cr.set_tau(nullptr); },
            "JdeCrFunction::set_tau(nullptr) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { jde_f.set_lower_bound(nullptr); },
            "JdeFFunction::set_lower_bound(nullptr) must throw")) {
        return false;
    }

    // ExtremumRatioFunction & DepdFFunction
    adef::ExtremumRatioFunction erf(
        std::make_shared<adef::RealConstantFunction>(2.0),
        std::make_shared<adef::RealConstantFunction>(10.0));
    erf.prepare();
    // 1 - 2/10 = 0.8
    if (!require(approx_equal(erf.generate(), 0.8), "ExtremumRatioFunction default lb mismatch")) {
        return false;
    }
    erf.set_lower_bound(std::make_shared<adef::RealConstantFunction>(0.9));
    erf.prepare();
    if (!require(approx_equal(erf.generate(), 0.9), "ExtremumRatioFunction::set_lower_bound mismatch")) {
        return false;
    }
    erf.set_lower_bound(nullptr);
    erf.prepare();
    if (!require(approx_equal(erf.generate(), 0.8),
                 "ExtremumRatioFunction::set_lower_bound(nullptr) must restore 0.0")) {
        return false;
    }

    if (!require_throws<std::invalid_argument>(
            [&]() { adef::DepdFFunction bad(shared_c, shared_c, nullptr); },
            "DepdFFunction(min, max, nullptr) must throw")) {
        return false;
    }
    adef::DepdFFunction depd(
        std::make_shared<adef::RealConstantFunction>(2.0),
        std::make_shared<adef::RealConstantFunction>(10.0),
        std::make_shared<adef::RealConstantFunction>(0.85));
    depd.prepare();
    if (!require(approx_equal(depd.generate(), 0.85), "DepdFFunction ctor mismatch")) {
        return false;
    }
    adef::ExtremumRatioFunction& depd_base = depd;
    if (!require_throws<std::invalid_argument>(
            [&]() { depd_base.set_lower_bound(nullptr); },
            "DepdFFunction::set_lower_bound(nullptr) must throw even polymorphically")) {
        return false;
    }

    // DifferentialCombinationFunction & SdeFFunction
    adef::DifferentialCombinationFunction dcf(
        std::make_shared<adef::RealConstantFunction>(0.5), 3);
    dcf.prepare();
    dcf.record({0.4, 0.9, 0.1});
    // 0.4 + 0.5 * (0.9 - 0.1) = 0.8
    if (!require(dcf.number_of_parameters() == 3 &&
                     dcf.get_function("scale") != nullptr &&
                     approx_equal(dcf.generate(), 0.8),
                 "DifferentialCombinationFunction ctor/generate mismatch")) {
        return false;
    }
    dcf.set_scale(std::make_shared<adef::RealConstantFunction>(0.25));
    dcf.prepare();
    if (!require(approx_equal(dcf.generate(), 0.6),
                 "DifferentialCombinationFunction::set_scale mismatch")) {
        return false;
    }
    if (!require_throws<std::invalid_argument>(
            [&]() { adef::DifferentialCombinationFunction bad(shared_c, 2); },
            "DCF with even number_of_parameters=2 must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { adef::DifferentialCombinationFunction bad(shared_c, 1); },
            "DCF with number_of_parameters=1 must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { dcf.set_number_of_parameters(4); },
            "DCF::set_number_of_parameters(4) must throw")) {
        return false;
    }
    if (!require(dcf.number_of_parameters() == 3,
                 "Failed set_number_of_parameters must preserve prior count")) {
        return false;
    }

    adef::SdeFFunction sdef(std::make_shared<adef::RealConstantFunction>(0.5), 5);
    sdef.prepare();
    sdef.record({0.2, 0.6, 0.4, 0.8, 0.2});
    // 0.2 + 0.5 * ((0.6-0.4) + (0.8-0.2)) = 0.2 + 0.5 * 0.8 = 0.6
    if (!require(sdef.number_of_parameters() == 5 &&
                     sdef.get_function("rand") != nullptr &&
                     approx_equal(sdef.generate(), 0.6),
                 "SdeFFunction ctor/generate mismatch")) {
        return false;
    }
    sdef.set_rand(std::make_shared<adef::RealConstantFunction>(1.0));
    sdef.prepare();
    if (!require(approx_equal(sdef.generate(), 1.0), "SdeFFunction::set_rand mismatch")) {
        return false;
    }

    return true;
}

// ============================================================================
// 5. ControlMechanism family
// ============================================================================
bool test_control_mechanisms()
{
    auto range01 = std::make_shared<adef::RealControlRange>(0.0, 1.0);
    auto range_open_lb = std::make_shared<adef::RealControlRange>(0.0, 1.0, false, true);
    auto range_narrow = std::make_shared<adef::RealControlRange>(0.4, 1.0);
    auto param_ok = std::make_shared<adef::RealSingleControlParameter>(0.5);
    auto param_oob = std::make_shared<adef::RealSingleControlParameter>(2.0);
    auto param_nan = std::make_shared<adef::RealSingleControlParameter>(
        std::numeric_limits<double>::quiet_NaN());
    auto cf = std::make_shared<adef::SingleControlFunction>(
        std::make_shared<adef::RealConstantFunction>(0.5));
    auto sel = std::make_shared<adef::NonInfoControlSelection>();
    auto upd = std::make_shared<adef::GenerationControlUpdate>();

    // Valid ControlMechanism<double>(Config) with direct shared_ptr ownership
    adef::RealControlMechanism cm(adef::RealControlMechanism::Config{
        range01, param_ok, cf, sel, {upd}, std::nullopt
    });
    if (!require(cm.range() == range01 &&
                     cm.parameter() == param_ok &&
                     cm.function() == cf &&
                     cm.selection() == sel &&
                     cm.updates().size() == 1 &&
                     cm.updates()[0] == upd &&
                     cm.repair_policy() == adef::ParameterRepairPolicy::resample(),
                 "ControlMechanism(Config) getters/ownership/default policy mismatch")) {
        return false;
    }

    // Reject missing required slots, null update, incompatible policy, out-of-range/NaN constant init
    if (!require_throws<std::invalid_argument>(
            [&]() {
                adef::RealControlMechanism bad(adef::RealControlMechanism::Config{
                    nullptr, param_ok, cf, sel, {}, std::nullopt
                });
            },
            "ControlMechanism(null range) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() {
                adef::RealControlMechanism bad(adef::RealControlMechanism::Config{
                    range01, nullptr, cf, sel, {}, std::nullopt
                });
            },
            "ControlMechanism(null parameter) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() {
                adef::RealControlMechanism bad(adef::RealControlMechanism::Config{
                    range01, param_ok, nullptr, sel, {}, std::nullopt
                });
            },
            "ControlMechanism(null function) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() {
                adef::RealControlMechanism bad(adef::RealControlMechanism::Config{
                    range01, param_ok, cf, nullptr, {}, std::nullopt
                });
            },
            "ControlMechanism(null selection) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() {
                adef::RealControlMechanism bad(adef::RealControlMechanism::Config{
                    range01, param_ok, cf, sel, {upd, nullptr}, std::nullopt
                });
            },
            "ControlMechanism(updates with null) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() {
                adef::RealControlMechanism bad(adef::RealControlMechanism::Config{
                    range_open_lb, param_ok, cf, sel, {},
                    adef::ParameterRepairPolicy::clamp()
                });
            },
            "ControlMechanism(clamp on open lower bound) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() {
                adef::RealControlMechanism bad(adef::RealControlMechanism::Config{
                    range01, param_oob, cf, sel, {}, std::nullopt
                });
            },
            "ControlMechanism(out-of-range constant initial_value) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() {
                adef::RealControlMechanism bad(adef::RealControlMechanism::Config{
                    range01, param_nan, cf, sel, {}, std::nullopt
                });
            },
            "ControlMechanism(NaN constant initial_value) must throw")) {
        return false;
    }

    // Cross-field setter validation and atomic state preservation
    cm.set_repair_policy(adef::ParameterRepairPolicy::clamp());
    if (!require_throws<std::invalid_argument>(
            [&]() { cm.set_range(range_open_lb); },
            "set_range incompatible with active clamp policy must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { cm.set_parameter(param_oob); },
            "set_parameter with out-of-range constant must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { cm.set_updates({nullptr}); },
            "set_updates with null entry must throw")) {
        return false;
    }
    if (!require(cm.range() == range01 &&
                     cm.parameter() == param_ok &&
                     cm.updates().size() == 1 &&
                     cm.repair_policy() == adef::ParameterRepairPolicy::clamp(),
                 "Failed ControlMechanism setters must preserve prior state")) {
        return false;
    }

    // Standalone policy validation without range
    adef::RealControlControlMechanism non_arith_cm;
    if (!require_throws<std::invalid_argument>(
            [&]() { non_arith_cm.set_repair_policy(adef::ParameterRepairPolicy::clamp()); },
            "Non-arithmetic ControlMechanism must reject clamp even before set_range")) {
        return false;
    }
    adef::IntegerControlMechanism int_cm;
    if (!require_throws<std::invalid_argument>(
            [&]() { int_cm.set_repair_policy(adef::ParameterRepairPolicy::fractional()); },
            "Integer ControlMechanism must reject fractional even before set_range")) {
        return false;
    }

    // Runtime completeness guards on default-constructed mechanism
    adef::RealControlMechanism incomplete_cm;
    auto repos = std::make_shared<TestRepository>();
    repos->parameters()->store("target_index", std::size_t{0});
    if (!require_throws<std::logic_error>(
            [&]() { (void)incomplete_cm.generate(repos); },
            "Incomplete ControlMechanism::generate must throw std::logic_error") ||
        !require_throws<std::logic_error>(
            [&]() { incomplete_cm.select(repos); },
            "Incomplete ControlMechanism::select must throw std::logic_error")) {
        return false;
    }

    // IndirectControlMechanism<double>
    auto inner_cm = std::make_shared<adef::RealControlControlMechanism>(
        adef::RealControlControlMechanism::Config{
            std::make_shared<adef::RealControlControlRange>(),
            std::make_shared<adef::RealControlSingleControlParameter>(),
            std::make_shared<adef::SingleControlFunction>(
                std::make_shared<adef::RealControlConstantFunction>(
                    std::make_shared<adef::RealConstantFunction>(0.7))),
            std::make_shared<adef::NonInfoControlSelection>(),
            {},
            std::nullopt
        });
    adef::RealIndirectControlMechanism icm(adef::RealIndirectControlMechanism::Config{
        range01, param_ok, sel, {}, inner_cm, std::nullopt
    });
    if (!require(icm.inner_mechanism() == inner_cm &&
                     icm.function() == nullptr &&
                     icm.repair_policy() == adef::ParameterRepairPolicy::resample(),
                 "IndirectControlMechanism(Config) mismatch")) {
        return false;
    }
    if (!require_throws<std::invalid_argument>(
            [&]() {
                adef::RealIndirectControlMechanism bad(
                    adef::RealIndirectControlMechanism::Config{
                        range01, param_ok, sel, {}, nullptr, std::nullopt
                    });
            },
            "IndirectControlMechanism(null inner_mechanism) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { icm.set_inner_mechanism(nullptr); },
            "IndirectControlMechanism::set_inner_mechanism(nullptr) must throw")) {
        return false;
    }
    // Polymorphic set_function on IndirectControlMechanism must be rejected
    adef::RealControlMechanism& icm_base = icm;
    if (!require_throws<std::invalid_argument>(
            [&]() { icm_base.set_function(cf); },
            "Polymorphic set_function on IndirectControlMechanism must throw")) {
        return false;
    }

    // SadeCrControlMechanism
    adef::SadeCrControlMechanism sade_cr(adef::SadeCrControlMechanism::Config{
        range01, param_ok, cf, sel, {}, std::nullopt
    });
    if (!require(sade_cr.repair_policy() == adef::ParameterRepairPolicy::resample(),
                 "SadeCrControlMechanism omitted repair_policy must default to resample")) {
        return false;
    }

    // SdeFControlMechanism: default fractional repair_policy and snapshot invalidation on set_parameter
    adef::SdeFControlMechanism sde_default(adef::SdeFControlMechanism::Config{
        range01, param_ok, cf, sel, {}, std::nullopt
    });
    if (!require(sde_default.repair_policy() == adef::ParameterRepairPolicy::fractional(),
                 "SdeFControlMechanism omitted repair_policy must default to fractional")) {
        return false;
    }
    // [0.4, 1.0] does not contain [0, 1) so omitted repair_policy (fractional) must fail fast
    if (!require_throws<std::invalid_argument>(
            [&]() {
                adef::SdeFControlMechanism bad(adef::SdeFControlMechanism::Config{
                    range_narrow, param_ok, cf, sel, {}, std::nullopt
                });
            },
            "SdeFControlMechanism omitted policy (fractional) must reject range [0.4, 1.0]")) {
        return false;
    }
    // Explicit clamp override on [0.4, 1.0] succeeds
    adef::SdeFControlMechanism sde_clamp(adef::SdeFControlMechanism::Config{
        range_narrow, param_ok, cf, sel, {}, adef::ParameterRepairPolicy::clamp()
    });
    if (!require(sde_clamp.repair_policy() == adef::ParameterRepairPolicy::clamp(),
                 "SdeFControlMechanism explicit clamp override failed")) {
        return false;
    }

    // Snapshot invalidation test on SdeFControlMechanism::set_parameter
    auto sde_fn = std::make_shared<adef::SdeFFunction>(
        std::make_shared<adef::RealConstantFunction>(0.0), 3);
    auto sde_p1 = std::make_shared<adef::RealMultipleControlParameter>(4, 0.25);
    auto sde_p2 = std::make_shared<adef::RealMultipleControlParameter>(4, 0.75);
    adef::SdeFControlMechanism sde_snap(adef::SdeFControlMechanism::Config{
        range01,
        sde_p1,
        std::make_shared<adef::SingleControlFunction>(sde_fn),
        sel,
        {std::make_shared<adef::SdeFControlUpdate>()},
        std::nullopt
    });
    auto sde_repos = std::make_shared<TestRepository>(7u);
    sde_repos->set_population(make_population_with_fitness({1.0, 2.0, 3.0, 4.0}));
    sde_snap.init(sde_repos);
    sde_repos->parameters()->store("target_index", std::size_t{0});
    sde_snap.prepare_individual(sde_repos);
    const double before_swap = sde_snap.generate(sde_repos);

    sde_snap.set_parameter(sde_p2);
    sde_snap.prepare_individual(sde_repos);
    const double after_swap = sde_snap.generate(sde_repos);
    if (!require(approx_equal(before_swap, 0.25) && approx_equal(after_swap, 0.75),
                 "SdeFControlMechanism::set_parameter must invalidate stale parent snapshot")) {
        return false;
    }

    return true;
}

// ============================================================================
// 6. Deterministic JSON equivalence & Prototype::clone() isolation
// ============================================================================
bool run_cm_parity_loop(const std::string& label,
                        std::shared_ptr<adef::ControlMechanism<double>> direct_cm,
                        std::shared_ptr<adef::ControlMechanism<double>> json_cm,
                        std::size_t pop_size,
                        unsigned int generations,
                        std::uint32_t seed)
{
    auto direct_repos = std::make_shared<TestRepository>(seed);
    auto json_repos = std::make_shared<TestRepository>(seed);

    direct_cm->init(direct_repos);
    json_cm->init(json_repos);

    // Clone after init/config to verify deep-copy isolation against original
    auto cloned_cm = direct_cm->clone();
    auto cloned_repos = std::make_shared<TestRepository>(seed + 999u);
    if (!require(cloned_cm != nullptr, label + ": clone() returned nullptr")) {
        return false;
    }
    cloned_cm->init(cloned_repos);

    for (unsigned int gen = 1; gen <= generations; ++gen) {
        std::vector<double> parent_fits(pop_size);
        std::vector<double> off_fits(pop_size);
        for (std::size_t i = 0; i < pop_size; ++i) {
            parent_fits[i] = 10.0 + static_cast<double>(i) * 1.5 + static_cast<double>(gen) * 0.2;
            const bool improved = ((i + gen) % 2 == 0);
            off_fits[i] = improved ? (parent_fits[i] - 2.0) : (parent_fits[i] + 3.0);
        }

        auto p_direct = make_population_with_fitness(parent_fits);
        auto o_direct = make_population_with_fitness(off_fits);
        auto p_json = make_population_with_fitness(parent_fits);
        auto o_json = make_population_with_fitness(off_fits);

        direct_repos->set_population(p_direct);
        direct_repos->set_offspring(o_direct);
        direct_repos->parameters()->store("generation", gen);

        json_repos->set_population(p_json);
        json_repos->set_offspring(o_json);
        json_repos->parameters()->store("generation", gen);

        // Also advance clone with distinct populations to ensure zero shared mutable state
        cloned_repos->set_population(make_population_with_fitness(std::vector<double>(pop_size, 50.0)));
        cloned_repos->set_offspring(make_population_with_fitness(std::vector<double>(pop_size, 1.0)));
        cloned_repos->parameters()->store("generation", gen);

        {
            auto scope_d = direct_repos->enter_read_only_population_scope();
            auto scope_j = json_repos->enter_read_only_population_scope();
            auto scope_c = cloned_repos->enter_read_only_population_scope();

            direct_cm->prepare_generation(direct_repos);
            json_cm->prepare_generation(json_repos);
            cloned_cm->prepare_generation(cloned_repos);

            for (std::size_t idx = 0; idx < pop_size; ++idx) {
                direct_repos->parameters()->store("target_index", idx);
                json_repos->parameters()->store("target_index", idx);
                cloned_repos->parameters()->store("target_index", idx);

                direct_cm->prepare_individual(direct_repos);
                json_cm->prepare_individual(json_repos);
                cloned_cm->prepare_individual(cloned_repos);

                const double vd = direct_cm->generate(direct_repos);
                const double vj = json_cm->generate(json_repos);
                const double vc = cloned_cm->generate(cloned_repos);
                if (!require(std::isfinite(vc) && vd == vj,
                             label + ": direct vs JSON mismatch at gen " +
                                 std::to_string(gen) + " idx " + std::to_string(idx) +
                                 " (direct=" + std::to_string(vd) +
                                 ", json=" + std::to_string(vj) + ")")) {
                    return false;
                }
            }
        }

        for (std::size_t idx = 0; idx < pop_size; ++idx) {
            direct_repos->parameters()->store("target_index", idx);
            json_repos->parameters()->store("target_index", idx);
            cloned_repos->parameters()->store("target_index", idx);

            direct_cm->select(direct_repos);
            json_cm->select(json_repos);
            cloned_cm->select(cloned_repos);
        }

        {
            auto scope_d = direct_repos->enter_read_only_population_scope();
            auto scope_j = json_repos->enter_read_only_population_scope();
            auto scope_c = cloned_repos->enter_read_only_population_scope();

            direct_cm->consolidate(direct_repos);
            json_cm->consolidate(json_repos);
            cloned_cm->consolidate(cloned_repos);
        }
    }
    return true;
}

bool test_json_equivalence_and_clone_isolation()
{
    adef::PrototypeManager pm;
    adef::register_type(pm);
    constexpr unsigned int kPop = 6;
    constexpr unsigned int kGens = 8;

    // 1. SaDE CR (SlidingWindow + LearningPeriod + Median + SadeCrControlMechanism)
    {
        auto direct_cm = std::make_shared<adef::SadeCrControlMechanism>(
            adef::SadeCrControlMechanism::Config{
                std::make_shared<adef::RealControlRange>(0.0, 1.0),
                std::make_shared<adef::RealMultipleControlParameter>(kPop),
                std::make_shared<adef::SingleControlFunction>(
                    std::make_shared<adef::RealNormalDisFunction>(
                        std::make_shared<adef::RealLearningPeriodFunction>(
                            std::make_shared<adef::RealMedianFunction>(50, 0.5),
                            3,
                            adef::LearningPeriodMode::SlidingWindow),
                        std::make_shared<adef::RealConstantFunction>(0.1))),
                std::make_shared<adef::RealBetterOffspringControlSelection>(),
                {std::make_shared<adef::GenerationControlUpdate>()},
                std::nullopt
            });

        auto cfg = load_json_config(R"({
            "classname": "SadeCrControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
            "ControlParameter": { "classname": "RealMultipleControlParameter", "number_of_objects": 6 },
            "ControlFunction": {
                "classname": "SingleControlFunction",
                "Function": {
                    "classname": "RealNormalDisFunction",
                    "mean": {
                        "classname": "RealLearningPeriodFunction",
                        "learning_period": 3,
                        "mode": "sliding_window",
                        "object": {
                            "classname": "RealMedianFunction",
                            "storage_size": 50,
                            "initial_value": 0.5
                        }
                    },
                    "stddev": { "classname": "RealConstantFunction", "object": 0.1 }
                }
            },
            "ControlSelection": { "classname": "RealBetterOffspringControlSelection" },
            "ControlUpdate": [{ "classname": "GenerationControlUpdate" }]
        })", "test_dicf_parity_sade_cr.json");
        auto json_cm = adef::make_and_setup_type<adef::ControlMechanism<double>>(cfg, pm);

        if (!run_cm_parity_loop("SaDE CR", direct_cm, json_cm, kPop, kGens, 101u)) {
            return false;
        }
    }

    // 2. jDE F (MultipleControlFunction + JdeFFunction)
    {
        auto jde_proto = std::make_shared<adef::JdeFFunction>(
            std::make_shared<adef::RealVariableFunction>(0.5),
            std::make_shared<adef::RealConstantFunction>(0.1),
            std::make_shared<adef::RealConstantFunction>(0.9),
            std::make_shared<adef::RealConstantFunction>(0.1));
        auto direct_cm = std::make_shared<adef::RealControlMechanism>(
            adef::RealControlMechanism::Config{
                std::make_shared<adef::RealControlRange>(0.1, 1.0),
                std::make_shared<adef::RealMultipleControlParameter>(kPop),
                std::make_shared<adef::MultipleControlFunction>(kPop, jde_proto),
                std::make_shared<adef::RealBetterOffspringControlSelection>(),
                {},
                std::nullopt
            });

        auto cfg = load_json_config(R"({
            "classname": "RealControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.1, "upper_bound": 1.0 },
            "ControlParameter": { "classname": "RealMultipleControlParameter", "number_of_objects": 6 },
            "ControlFunction": {
                "classname": "MultipleControlFunction",
                "number_of_functions": 6,
                "Function": {
                    "classname": "JdeFFunction",
                    "object": { "classname": "RealVariableFunction", "object": 0.5 },
                    "lower_bound": { "classname": "RealConstantFunction", "object": 0.1 },
                    "upper_bound": { "classname": "RealConstantFunction", "object": 0.9 },
                    "tau": { "classname": "RealConstantFunction", "object": 0.1 }
                }
            },
            "ControlSelection": { "classname": "RealBetterOffspringControlSelection" },
            "ControlUpdate": []
        })", "test_dicf_parity_jde_f.json");
        auto json_cm = adef::make_and_setup_type<adef::ControlMechanism<double>>(cfg, pm);

        if (!run_cm_parity_loop("jDE F", direct_cm, json_cm, kPop, kGens, 202u)) {
            return false;
        }
    }

    // 3. ISADE F (FitnessGuidedFunction + Best/Average/Current updates)
    {
        auto var = std::make_shared<adef::RealVariableFunction>();
        auto fgf_proto = std::make_shared<adef::FitnessGuidedFunction>(
            adef::FitnessGuidedFunction::Config{
                std::make_shared<adef::RealVariableFunction>(0.5),
                var,
                adef::FitnessGuidedFunction::BestInputMode::Best,
                var,
                var,
                std::make_shared<adef::RealConstantFunction>(0.1),
                std::make_shared<adef::RealConstantFunction>(0.1),
                std::make_shared<adef::RealConstantFunction>(1.0)
            });
        auto direct_cm = std::make_shared<adef::RealControlMechanism>(
            adef::RealControlMechanism::Config{
                std::make_shared<adef::RealControlRange>(0.1, 1.0),
                std::make_shared<adef::RealMultipleControlParameter>(kPop),
                std::make_shared<adef::MultipleControlFunction>(kPop, fgf_proto),
                std::make_shared<adef::RealBetterOffspringControlSelection>(),
                {
                    std::make_shared<adef::BestFitnessControlUpdate>(),
                    std::make_shared<adef::AverageFitnessControlUpdate>(),
                    std::make_shared<adef::CurrentFitnessControlUpdate>()
                },
                std::nullopt
            });

        auto cfg = load_json_config(R"({
            "classname": "RealControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.1, "upper_bound": 1.0 },
            "ControlParameter": { "classname": "RealMultipleControlParameter", "number_of_objects": 6 },
            "ControlFunction": {
                "classname": "MultipleControlFunction",
                "number_of_functions": 6,
                "Function": {
                    "classname": "FitnessGuidedFunction",
                    "object": { "classname": "RealVariableFunction", "object": 0.5 },
                    "best": { "classname": "RealVariableFunction" },
                    "average": { "classname": "RealVariableFunction" },
                    "current": { "classname": "RealVariableFunction" },
                    "tau": { "classname": "RealConstantFunction", "object": 0.1 },
                    "lower_bound": { "classname": "RealConstantFunction", "object": 0.1 },
                    "upper_bound": { "classname": "RealConstantFunction", "object": 1.0 }
                }
            },
            "ControlSelection": { "classname": "RealBetterOffspringControlSelection" },
            "ControlUpdate": [
                { "classname": "BestFitnessControlUpdate" },
                { "classname": "AverageFitnessControlUpdate" },
                { "classname": "CurrentFitnessControlUpdate" }
            ]
        })", "test_dicf_parity_isade_f.json");
        auto json_cm = adef::make_and_setup_type<adef::ControlMechanism<double>>(cfg, pm);

        if (!run_cm_parity_loop("ISADE F", direct_cm, json_cm, kPop, kGens, 303u)) {
            return false;
        }
    }

    // 4. SDE F (SdeFControlMechanism default fractional + SdeFFunction + Function initial_value)
    {
        auto direct_cm = std::make_shared<adef::SdeFControlMechanism>(
            adef::SdeFControlMechanism::Config{
                std::make_shared<adef::RealControlRange>(0.0, 1.0),
                std::make_shared<adef::RealMultipleControlParameter>(
                    kPop, std::make_shared<adef::RealNormalDisFunction>(0.5, 0.15)),
                std::make_shared<adef::SingleControlFunction>(
                    std::make_shared<adef::SdeFFunction>(
                        std::make_shared<adef::RealNormalDisFunction>(0.0, 0.5), 3)),
                std::make_shared<adef::NonInfoControlSelection>(),
                {std::make_shared<adef::SdeFControlUpdate>()},
                std::nullopt
            });

        auto cfg = load_json_config(R"({
            "classname": "SdeFControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
            "ControlParameter": {
                "classname": "RealMultipleControlParameter",
                "number_of_objects": 6,
                "initial_value": {
                    "classname": "RealNormalDisFunction",
                    "mean": { "classname": "RealConstantFunction", "object": 0.5 },
                    "stddev": { "classname": "RealConstantFunction", "object": 0.15 }
                }
            },
            "ControlFunction": {
                "classname": "SingleControlFunction",
                "Function": {
                    "classname": "SdeFFunction",
                    "rand": {
                        "classname": "RealNormalDisFunction",
                        "mean": { "classname": "RealConstantFunction", "object": 0.0 },
                        "stddev": { "classname": "RealConstantFunction", "object": 0.5 }
                    },
                    "number_of_parameters": 3
                }
            },
            "ControlSelection": { "classname": "NonInfoControlSelection" },
            "ControlUpdate": [{ "classname": "SdeFControlUpdate" }]
        })", "test_dicf_parity_sde_f.json");
        auto json_cm = adef::make_and_setup_type<adef::ControlMechanism<double>>(cfg, pm);

        if (!run_cm_parity_loop("SDE F", direct_cm, json_cm, kPop, kGens, 404u)) {
            return false;
        }
    }

    // 5. SaNSDE F (IndirectControlMechanism + RouletteWheelSelectionFunction + Normal/Cauchy)
    {
        auto inner_rws = std::make_shared<adef::RealControlRouletteWheelSelectionFunction>(
            adef::RealControlRouletteWheelSelectionFunction::Config{
                std::make_shared<adef::SuccessScoringFunction>(),
                50,
                {
                    std::make_shared<adef::RealNormalDisFunction>(0.5, 0.3),
                    std::make_shared<adef::RealCauchyDisFunction>(0.0, 1.0)
                },
                0.01,
                adef::MemoryRetention::Reset
            });
        auto inner_lp = std::make_shared<adef::RealControlLearningPeriodFunction>(
            inner_rws, 2, adef::LearningPeriodMode::FixedPeriod);
        auto inner_cm = std::make_shared<adef::RealControlControlMechanism>(
            adef::RealControlControlMechanism::Config{
                std::make_shared<adef::RealControlControlRange>(),
                std::make_shared<adef::RealControlMultipleControlParameter>(kPop),
                std::make_shared<adef::SingleControlFunction>(inner_lp),
                std::make_shared<adef::RealControlAllOffspringControlSelection>(),
                {std::make_shared<adef::GenerationControlUpdate>()},
                std::nullopt
            });
        auto direct_cm = std::make_shared<adef::RealIndirectControlMechanism>(
            adef::RealIndirectControlMechanism::Config{
                std::make_shared<adef::RealControlRange>(),
                std::make_shared<adef::RealMultipleControlParameter>(kPop),
                std::make_shared<adef::NonInfoControlSelection>(),
                {},
                inner_cm,
                std::nullopt
            });

        auto cfg = load_json_config(R"({
            "classname": "RealIndirectControlMechanism",
            "ControlRange": { "classname": "RealControlRange" },
            "ControlParameter": { "classname": "RealMultipleControlParameter", "number_of_objects": 6 },
            "ControlSelection": { "classname": "NonInfoControlSelection" },
            "ControlUpdate": [],
            "ControlMechanism": {
                "classname": "RealControlControlMechanism",
                "ControlRange": { "classname": "RealControlControlRange" },
                "ControlParameter": { "classname": "RealControlMultipleControlParameter", "number_of_objects": 6 },
                "ControlFunction": {
                    "classname": "SingleControlFunction",
                    "Function": {
                        "classname": "RealControlLearningPeriodFunction",
                        "learning_period": 2,
                        "mode": "fixed_period",
                        "object": {
                            "classname": "RealControlRouletteWheelSelectionFunction",
                            "scoring_function": { "classname": "SuccessScoringFunction" },
                            "score_size": 50,
                            "probability_floor": 0.01,
                            "object": [
                                {
                                    "classname": "RealNormalDisFunction",
                                    "mean": { "classname": "RealConstantFunction", "object": 0.5 },
                                    "stddev": { "classname": "RealConstantFunction", "object": 0.3 }
                                },
                                {
                                    "classname": "RealCauchyDisFunction",
                                    "location": { "classname": "RealConstantFunction", "object": 0.0 },
                                    "scale": { "classname": "RealConstantFunction", "object": 1.0 }
                                }
                            ]
                        }
                    }
                },
                "ControlSelection": { "classname": "RealControlAllOffspringControlSelection" },
                "ControlUpdate": [{ "classname": "GenerationControlUpdate" }]
            }
        })", "test_dicf_parity_sansde_f.json");
        auto json_cm = adef::make_and_setup_type<adef::ControlMechanism<double>>(cfg, pm);

        if (!run_cm_parity_loop("SaNSDE F", direct_cm, json_cm, kPop, kGens, 505u)) {
            return false;
        }
    }

    return true;
}

} // namespace

int main()
{
    if (!test_control_parameters()) { return 1; }
    if (!test_control_functions()) { return 1; }
    if (!test_leaf_and_memory_functions()) { return 1; }
    if (!test_learning_period_without_pm()) { return 1; }
    if (!test_distributions_and_composite_functions()) { return 1; }
    if (!test_control_mechanisms()) { return 1; }
    if (!test_json_equivalence_and_clone_isolation()) { return 1; }

    std::cout << "All direct-init ControlMechanism & Function tests passed." << std::endl;
    return 0;
}
