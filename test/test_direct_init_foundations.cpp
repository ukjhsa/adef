#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "adef.h"
#include "Configuration.h"
#include "DEVariantY.h"
#include "Evaluator.h"
#include "Evolution.h"
#include "Experiment.h"
#include "ExperimentalStatistics.h"
#include "Individual.h"
#include "Population.h"
#include "Problem.h"
#include "PrototypeManager.h"
#include "Random.h"
#include "Repository.h"
#include "Statistics.h"
#include "SystemStatistics.h"
#include "problem/problem.h"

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
    return std::abs(lhs - rhs) <= tolerance;
}

class TempFilesGuard
{
public:
    TempFilesGuard() = default;
    explicit TempFilesGuard(std::string filename)
    {
        files_.push_back(std::move(filename));
    }

    ~TempFilesGuard()
    {
        for (const auto& file : files_) {
            std::remove(file.c_str());
        }
    }

    void track(std::string filename)
    {
        files_.push_back(std::move(filename));
    }

    void track_system_csvs(const std::string& prefix)
    {
        track(prefix + "_FEs.csv");
        track(prefix + "_Error.csv");
        track(prefix + "_Fitness_so_far.csv");
        track(prefix + "_success_performance.csv");
    }

    TempFilesGuard(const TempFilesGuard&) = delete;
    TempFilesGuard& operator=(const TempFilesGuard&) = delete;

private:
    std::vector<std::string> files_;
};

adef::Configuration load_json_config(const std::string& json_text,
                                     const std::string& filename)
{
    TempFilesGuard guard(filename);
    {
        std::ofstream ofs(filename, std::ios::binary);
        if (!ofs.is_open()) {
            throw std::runtime_error("Failed to create temp JSON: " + filename);
        }
        ofs << json_text;
    }

    adef::Configuration config;
    if (!config.load_config(filename)) {
        throw std::runtime_error("Failed to load test JSON: " + filename);
    }
    return config;
}

std::string read_file_text(const std::string& filename)
{
    std::ifstream ifs(filename, std::ios::binary);
    if (!ifs.is_open()) {
        throw std::runtime_error("Failed to open file: " + filename);
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

// Compile-time SFINAE detectors for public mutator exposure contracts
template<typename T, typename = void>
struct has_public_set_decision_space : std::false_type {};
template<typename T>
struct has_public_set_decision_space<
    T,
    std::void_t<decltype(std::declval<T&>().set_decision_space(1u, 0.0, 1.0))>>
    : std::true_type {};

template<typename T, typename = void>
struct has_public_set_objective_space : std::false_type {};
template<typename T>
struct has_public_set_objective_space<
    T,
    std::void_t<decltype(std::declval<T&>().set_objective_space(1u, 0.0, 1.0))>>
    : std::true_type {};

template<typename T, typename = void>
struct has_public_set_problem_kind : std::false_type {};
template<typename T>
struct has_public_set_problem_kind<
    T,
    std::void_t<decltype(std::declval<T&>().set_problem_kind(adef::Problem::MIN))>>
    : std::true_type {};

template<typename T, typename = void>
struct has_public_set_dimension : std::false_type {};
template<typename T>
struct has_public_set_dimension<
    T,
    std::void_t<decltype(std::declval<T&>().set_dimension_of_decision_space(1u))>>
    : std::true_type {};

template<typename T, typename = void>
struct has_public_set_bounds : std::false_type {};
template<typename T>
struct has_public_set_bounds<
    T,
    std::void_t<decltype(std::declval<T&>().set_decision_space_bounds(0.0, 1.0))>>
    : std::true_type {};

template<typename T, typename = void>
struct has_public_set_optimal : std::false_type {};
template<typename T>
struct has_public_set_optimal<
    T,
    std::void_t<decltype(std::declval<T&>().set_optimal_solution(0.0))>>
    : std::true_type {};

// Static contract checks on Problem, fixed benchmarks, QuarticFunctionWithNoise,
// SystemStatistics::Config, and Evaluator
static_assert(!has_public_set_decision_space<adef::Problem>::value,
              "Problem::set_decision_space must remain protected");
static_assert(!has_public_set_objective_space<adef::Problem>::value,
              "Problem::set_objective_space must remain protected");
static_assert(!has_public_set_problem_kind<adef::Problem>::value,
              "Problem::set_problem_kind must remain protected");
static_assert(!has_public_set_optimal<adef::Problem>::value,
              "Problem::set_optimal_solution must remain protected");

static_assert(!has_public_set_dimension<adef::Branin>::value &&
                  !has_public_set_bounds<adef::Branin>::value &&
                  !has_public_set_optimal<adef::Branin>::value,
              "Branin must not expose public dimension/bounds/optimal mutators");
static_assert(!has_public_set_dimension<adef::GoldsteinPrice>::value &&
                  !has_public_set_bounds<adef::GoldsteinPrice>::value,
              "GoldsteinPrice must not expose public dimension/bounds mutators");
static_assert(!has_public_set_dimension<adef::HartmanNo1>::value &&
                  !has_public_set_bounds<adef::HartmanNo1>::value,
              "HartmanNo1 must not expose public dimension/bounds mutators");
static_assert(!has_public_set_dimension<adef::HartmanNo2>::value &&
                  !has_public_set_bounds<adef::HartmanNo2>::value,
              "HartmanNo2 must not expose public dimension/bounds mutators");
static_assert(!has_public_set_dimension<adef::Kowalik>::value &&
                  !has_public_set_bounds<adef::Kowalik>::value,
              "Kowalik must not expose public dimension/bounds mutators");
static_assert(!has_public_set_dimension<adef::ShekelFoxholes>::value &&
                  !has_public_set_bounds<adef::ShekelFoxholes>::value,
              "ShekelFoxholes must not expose public dimension/bounds mutators");
static_assert(!has_public_set_dimension<adef::ShekelNo1>::value &&
                  !has_public_set_bounds<adef::ShekelNo1>::value,
              "ShekelNo1 must not expose public dimension/bounds mutators");
static_assert(!has_public_set_dimension<adef::ShekelNo2>::value &&
                  !has_public_set_bounds<adef::ShekelNo2>::value,
              "ShekelNo2 must not expose public dimension/bounds mutators");
static_assert(!has_public_set_dimension<adef::ShekelNo3>::value &&
                  !has_public_set_bounds<adef::ShekelNo3>::value,
              "ShekelNo3 must not expose public dimension/bounds mutators");
static_assert(!has_public_set_dimension<adef::SixHumpCamelBack>::value &&
                  !has_public_set_bounds<adef::SixHumpCamelBack>::value,
              "SixHumpCamelBack must not expose public dimension/bounds mutators");

static_assert(has_public_set_dimension<adef::QuarticFunctionWithNoise>::value &&
                  !has_public_set_bounds<adef::QuarticFunctionWithNoise>::value &&
                  !has_public_set_optimal<adef::QuarticFunctionWithNoise>::value,
              "QuarticFunctionWithNoise must expose only dimension mutator");

static_assert(std::is_aggregate<adef::SystemStatistics::Config>::value,
              "SystemStatistics::Config must be a C++17 aggregate");

static_assert(std::is_default_constructible<adef::Evaluator>::value,
              "Evaluator must remain default-constructible");
static_assert(std::is_copy_constructible<adef::Evaluator>::value,
              "Evaluator must remain copy-constructible");
static_assert(!std::is_copy_assignable<adef::Evaluator>::value,
              "Evaluator copy assignment operator must be deleted");

// Custom Problem subclass exercising protected helpers
class CustomHelperProblem : public adef::Problem
{
public:
    explicit CustomHelperProblem(const std::string& name = "CustomHelper") :
        adef::Problem(name)
    {
        set_problem_kind(MAX);
        set_decision_space({ Boundary(-2.0, 4.0), Boundary(1.0, 5.0) });
        set_objective_space(1, -100.0, 100.0);
        set_optimal_solution(25.0);
    }
    CustomHelperProblem(const CustomHelperProblem&) = default;

    void configure_kind(ProblemKind kind) { set_problem_kind(kind); }
    void configure_decision(unsigned int dim, Object lb, Object ub)
    {
        set_decision_space(dim, lb, ub);
    }
    void configure_decision(std::vector<Boundary> bounds)
    {
        set_decision_space(std::move(bounds));
    }
    void configure_objective(unsigned int dim, Object lb, Object ub)
    {
        set_objective_space(dim, lb, ub);
    }
    void configure_objective(std::vector<Boundary> bounds)
    {
        set_objective_space(std::move(bounds));
    }
    void configure_optimal(Object optimal) { set_optimal_solution(optimal); }

    void evaluation_function(std::shared_ptr<adef::Individual> individual) const override
    {
        Object sum = 0.0;
        for (unsigned int idx = 0; idx < dimension_of_decision_space_; ++idx) {
            sum += individual->variables(idx);
        }
        individual->objectives() = sum;
        individual->set_fitness_value(sum);
    }

private:
    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<CustomHelperProblem>(*this);
    }
};

class TaggedIndividual : public adef::Individual
{
public:
    TaggedIndividual() = default;
    TaggedIndividual(std::vector<VariableType> vars, int tag) :
        adef::Individual(std::move(vars), {0.0}, 0.0),
        tag_(tag)
    {
    }
    TaggedIndividual(const TaggedIndividual&) = default;

    int tag() const noexcept { return tag_; }
    void set_tag(int tag) noexcept { tag_ = tag; }

private:
    int tag_ = 0;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<TaggedIndividual>(*this);
    }
};

class TestRepository : public adef::Repository
{
public:
    TestRepository() = default;
    TestRepository(const TestRepository&) = default;

    void set_problem(std::shared_ptr<adef::Problem> prob) { problem_ = std::move(prob); }
    void set_population(std::shared_ptr<adef::Population> pop) { population_ = std::move(pop); }
    void set_random(std::shared_ptr<adef::Random> rnd) { random_ = std::move(rnd); }
    void set_algorithm_name(std::string name) { algorithm_name_ = std::move(name); }
};

class TaggedRepository : public adef::Repository
{
public:
    explicit TaggedRepository(std::string tag = "default") :
        tag_(std::move(tag))
    {
        algorithm_name_ = "TaggedAlg";
        problem_ = std::make_shared<adef::Sphere>(4);
    }
    TaggedRepository(const TaggedRepository&) = default;

    const std::string& tag() const noexcept { return tag_; }
    void set_tag(std::string tag) { tag_ = std::move(tag); }

private:
    std::string tag_;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<TaggedRepository>(*this);
    }
};

class ScriptedExperimentalStatistics : public adef::ExperimentalStatistics
{
public:
    ScriptedExperimentalStatistics(std::vector<double> fes,
                                   std::vector<double> error,
                                   std::vector<double> best_fitness)
    {
        fes_ = std::move(fes);
        error_ = std::move(error);
        best_fitness_ = std::move(best_fitness);
    }
    ScriptedExperimentalStatistics(const ScriptedExperimentalStatistics&) = default;

private:
    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<ScriptedExperimentalStatistics>(*this);
    }
};

class StubExperiment : public adef::Experiment
{
public:
    StubExperiment(std::string algorithm_name,
                   std::shared_ptr<adef::Problem> problem,
                   double fes,
                   double error,
                   double best_fitness)
    {
        auto repo = std::make_shared<TestRepository>();
        repo->set_algorithm_name(std::move(algorithm_name));
        repo->set_problem(std::move(problem));
        repository_ = std::move(repo);
        statistics_ = std::make_shared<ScriptedExperimentalStatistics>(
            std::vector<double>{fes},
            std::vector<double>{error},
            std::vector<double>{best_fitness});
    }
    StubExperiment(const StubExperiment&) = default;

private:
    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<StubExperiment>(*this);
    }
};

class InspectableStatistics : public adef::Statistics
{
public:
    using adef::Statistics::Statistics;

    bool has_recorded_item(Item item) const
    {
        return statistics_all_individuals_.find(item) !=
               statistics_all_individuals_.end();
    }

private:
    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<InspectableStatistics>(*this);
    }
};

// ============================================================================
// 1. Problem base class Boundary & protected helpers + setup() validation
// ============================================================================
bool test_problem_base_helpers()
{
    // Public Problem::Boundary default initialization
    alignas(adef::Problem::Boundary) unsigned char dirty[sizeof(adef::Problem::Boundary)];
    std::memset(dirty, 0xA5, sizeof(dirty));
    auto* b = ::new (static_cast<void*>(dirty)) adef::Problem::Boundary();
    struct Destroyer {
        adef::Problem::Boundary* ptr;
        ~Destroyer() { ptr->~Boundary(); }
    } guard{ b };
    if (!require(b->lower_bound_ == 0.0 && b->upper_bound_ == 0.0,
                 "Default-constructed Problem::Boundary must zero-initialize bounds")) {
        return false;
    }

    adef::Problem::Boundary explicit_b(-3.5, 7.25);
    if (!require(approx_equal(explicit_b.lower_bound_, -3.5) &&
                     approx_equal(explicit_b.upper_bound_, 7.25),
                 "Problem::Boundary(lb, ub) must store bounds")) {
        return false;
    }

    CustomHelperProblem prob;
    if (!require(prob.problem_type() == adef::Problem::MAX &&
                     prob.dimension_of_decision_space() == 2 &&
                     approx_equal(prob.lower_bound_of_decision_space(0), -2.0) &&
                     approx_equal(prob.upper_bound_of_decision_space(0), 4.0) &&
                     approx_equal(prob.lower_bound_of_decision_space(1), 1.0) &&
                     approx_equal(prob.upper_bound_of_decision_space(1), 5.0) &&
                     prob.dimension_of_objective_space() == 1 &&
                     approx_equal(prob.lower_bound_of_objective_space(0), -100.0) &&
                     approx_equal(prob.upper_bound_of_objective_space(0), 100.0) &&
                     approx_equal(prob.optimal_solution(), 25.0),
                 "Custom Problem using protected helpers must configure all fields")) {
        return false;
    }

    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();

    // Invalid ProblemKind throws std::domain_error and preserves prior state
    if (!require_throws<std::domain_error>(
            [&]() { prob.configure_kind(static_cast<adef::Problem::ProblemKind>(99)); },
            "set_problem_kind with invalid enumerator must throw std::domain_error")) {
        return false;
    }
    if (!require(prob.problem_type() == adef::Problem::MAX,
                 "Failed set_problem_kind must preserve prior kind")) {
        return false;
    }

    // Invalid decision-space bounds throw std::invalid_argument and preserve state
    if (!require_throws<std::invalid_argument>(
            [&]() { prob.configure_decision(3, 5.0, 4.0); },
            "Inverted uniform decision bounds must throw std::invalid_argument") ||
        !require_throws<std::invalid_argument>(
            [&]() { prob.configure_decision(3, nan, 1.0); },
            "NaN uniform decision lower bound must throw std::invalid_argument") ||
        !require_throws<std::invalid_argument>(
            [&]() { prob.configure_decision(3, 0.0, inf); },
            "Inf uniform decision upper bound must throw std::invalid_argument") ||
        !require_throws<std::invalid_argument>(
            [&]() {
                prob.configure_decision({ adef::Problem::Boundary(0.0, 1.0),
                                          adef::Problem::Boundary(2.0, 1.0) });
            },
            "Inverted per-dimension decision boundary must throw std::invalid_argument") ||
        !require_throws<std::invalid_argument>(
            [&]() {
                prob.configure_decision({ adef::Problem::Boundary(-inf, 1.0) });
            },
            "Non-finite per-dimension decision boundary must throw std::invalid_argument")) {
        return false;
    }
    if (!require(prob.dimension_of_decision_space() == 2 &&
                     approx_equal(prob.lower_bound_of_decision_space(0), -2.0) &&
                     approx_equal(prob.upper_bound_of_decision_space(1), 5.0),
                 "Failed set_decision_space calls must preserve prior decision space")) {
        return false;
    }

    // Invalid objective-space bounds and optimal_solution
    if (!require_throws<std::invalid_argument>(
            [&]() { prob.configure_objective(2, 10.0, -10.0); },
            "Inverted uniform objective bounds must throw std::invalid_argument") ||
        !require_throws<std::invalid_argument>(
            [&]() {
                prob.configure_objective({ adef::Problem::Boundary(0.0, nan) });
            },
            "NaN per-dimension objective boundary must throw std::invalid_argument") ||
        !require_throws<std::invalid_argument>(
            [&]() { prob.configure_optimal(nan); },
            "NaN optimal_solution must throw std::invalid_argument") ||
        !require_throws<std::invalid_argument>(
            [&]() { prob.configure_optimal(-inf); },
            "-Inf optimal_solution must throw std::invalid_argument")) {
        return false;
    }
    if (!require(prob.dimension_of_objective_space() == 1 &&
                     approx_equal(prob.optimal_solution(), 25.0),
                 "Failed set_objective_space/set_optimal_solution must preserve prior state")) {
        return false;
    }

    // Valid per-dimension objective space and uniform decision space replacement
    prob.configure_decision(3, -1.0, 1.0);
    prob.configure_objective({ adef::Problem::Boundary(-5.0, 5.0),
                               adef::Problem::Boundary(0.0, 10.0) });
    if (!require(prob.dimension_of_decision_space() == 3 &&
                     approx_equal(prob.lower_bound_of_decision_space(0), -1.0) &&
                     approx_equal(prob.upper_bound_of_decision_space(2), 1.0) &&
                     prob.dimension_of_objective_space() == 2 &&
                     approx_equal(prob.lower_bound_of_objective_space(0), -5.0) &&
                     approx_equal(prob.upper_bound_of_objective_space(1), 10.0),
                 "Valid protected helpers must cleanly replace decision and objective spaces")) {
        return false;
    }

    // Problem::setup() rejects inverted bounds atomically
    adef::PrototypeManager pm;
    adef::register_type(pm);
    auto bad_setup_cfg = load_json_config(R"({
        "classname": "CustomHelper",
        "kind": "min",
        "dimension_of_decision_space": 4,
        "lower_bound_of_decision_space": 10.0,
        "upper_bound_of_decision_space": 5.0
    })", "test_dif_bad_prob_setup.json");
    if (!require_throws<std::invalid_argument>(
            [&]() { prob.setup(bad_setup_cfg, pm); },
            "Problem::setup with inverted bounds must throw std::invalid_argument")) {
        return false;
    }
    if (!require(prob.problem_type() == adef::Problem::MAX &&
                     prob.dimension_of_decision_space() == 3,
                 "Failed Problem::setup must preserve prior state")) {
        return false;
    }

    // Clone isolation
    auto cloned = std::dynamic_pointer_cast<CustomHelperProblem>(prob.clone());
    if (!require(cloned != nullptr, "CustomHelperProblem::clone must preserve dynamic type")) {
        return false;
    }
    cloned->configure_decision(5, -9.0, 9.0);
    cloned->configure_optimal(-1.0);
    if (!require(prob.dimension_of_decision_space() == 3 &&
                     approx_equal(prob.optimal_solution(), 25.0) &&
                     cloned->dimension_of_decision_space() == 5 &&
                     approx_equal(cloned->optimal_solution(), -1.0),
                 "Mutating cloned Problem must not affect original")) {
        return false;
    }

    return true;
}

// ============================================================================
// 2. All 28 concrete benchmarks: default construction == setup() defaults
// ============================================================================
std::shared_ptr<adef::Individual> make_in_bounds_individual(const adef::Problem& problem)
{
    const unsigned int dim = problem.dimension_of_decision_space();
    auto ind = std::make_shared<adef::Individual>(dim, problem.dimension_of_objective_space());
    for (unsigned int d = 0; d < dim; ++d) {
        const double lb = problem.lower_bound_of_decision_space(d);
        const double ub = problem.upper_bound_of_decision_space(d);
        ind->variables(d) = lb + 0.65 * (ub - lb);
    }
    return ind;
}

template<typename Benchmark>
bool verify_benchmark_default_matches_setup(const std::string& classname,
                                            const adef::PrototypeManager& pm,
                                            bool evaluate_directly = true)
{
    Benchmark def_inst;
    auto cfg = load_json_config(
        R"({"classname":")" + classname + R"("})",
        "test_dif_def_" + classname + ".json");
    auto setup_inst = adef::make_and_setup_type<adef::Problem>(cfg, pm);
    if (!require(setup_inst != nullptr,
                 classname + ": PrototypeManager setup must succeed")) {
        return false;
    }

    if (!require(def_inst.name() == setup_inst->name() &&
                     def_inst.problem_type() == setup_inst->problem_type() &&
                     def_inst.problem_type() == adef::Problem::MIN &&
                     def_inst.dimension_of_decision_space() ==
                         setup_inst->dimension_of_decision_space() &&
                     def_inst.dimension_of_decision_space() > 0 &&
                     def_inst.dimension_of_objective_space() ==
                         setup_inst->dimension_of_objective_space() &&
                     def_inst.dimension_of_objective_space() == 1 &&
                     approx_equal(def_inst.optimal_solution(),
                                  setup_inst->optimal_solution()),
                 classname + ": default ctor metadata must match setup() defaults")) {
        return false;
    }

    for (unsigned int d = 0; d < def_inst.dimension_of_decision_space(); ++d) {
        if (!require(approx_equal(def_inst.lower_bound_of_decision_space(d),
                                  setup_inst->lower_bound_of_decision_space(d)) &&
                         approx_equal(def_inst.upper_bound_of_decision_space(d),
                                      setup_inst->upper_bound_of_decision_space(d)),
                     classname + ": default ctor bounds at dim " + std::to_string(d) +
                         " must match setup() defaults")) {
            return false;
        }
    }

    if (evaluate_directly) {
        auto ind_def = make_in_bounds_individual(def_inst);
        auto ind_setup = make_in_bounds_individual(*setup_inst);
        def_inst.evaluate(ind_def);
        setup_inst->evaluate(ind_setup);
        if (!require(std::isfinite(ind_def->fitness()) &&
                         approx_equal(ind_def->fitness(), ind_setup->fitness()) &&
                         approx_equal(ind_def->objectives(0), ind_setup->objectives(0)),
                     classname + ": default ctor evaluation must match setup() evaluation")) {
            return false;
        }
    }
    return true;
}

bool test_all_28_benchmarks_default_vs_setup()
{
    adef::PrototypeManager pm;
    adef::register_type(pm);

    // 15 configurable 4-field benchmarks
    if (!verify_benchmark_default_matches_setup<adef::Ackley>("Ackley", pm) ||
        !verify_benchmark_default_matches_setup<adef::BentCigar>("BentCigar", pm) ||
        !verify_benchmark_default_matches_setup<adef::Discus>("Discus", pm) ||
        !verify_benchmark_default_matches_setup<adef::GeneralizedPenalizedNo1>("GeneralizedPenalizedNo1", pm) ||
        !verify_benchmark_default_matches_setup<adef::GeneralizedPenalizedNo2>("GeneralizedPenalizedNo2", pm) ||
        !verify_benchmark_default_matches_setup<adef::GeneralizedSchwefel2pt26>("GeneralizedSchwefel2pt26", pm) ||
        !verify_benchmark_default_matches_setup<adef::Griewank>("Griewank", pm) ||
        !verify_benchmark_default_matches_setup<adef::Katsuura>("Katsuura", pm) ||
        !verify_benchmark_default_matches_setup<adef::Rastrigin>("Rastrigin", pm) ||
        !verify_benchmark_default_matches_setup<adef::Rosenbrock>("Rosenbrock", pm) ||
        !verify_benchmark_default_matches_setup<adef::Schwefel1pt2>("Schwefel1pt2", pm) ||
        !verify_benchmark_default_matches_setup<adef::Schwefel2pt21>("Schwefel2pt21", pm) ||
        !verify_benchmark_default_matches_setup<adef::Schwefel2pt22>("Schwefel2pt22", pm) ||
        !verify_benchmark_default_matches_setup<adef::Sphere>("Sphere", pm) ||
        !verify_benchmark_default_matches_setup<adef::Step>("Step", pm)) {
        return false;
    }

    // 2 configurable 5-field benchmarks (HappyCat, HGBat)
    if (!verify_benchmark_default_matches_setup<adef::HappyCat>("HappyCat", pm) ||
        !verify_benchmark_default_matches_setup<adef::HGBat>("HGBat", pm)) {
        return false;
    }

    // 1 dimension-configurable benchmark (QuarticFunctionWithNoise)
    if (!verify_benchmark_default_matches_setup<adef::QuarticFunctionWithNoise>(
            "QuarticFunctionWithNoise", pm, false)) {
        return false;
    }
    {
        auto def_q = std::make_shared<adef::QuarticFunctionWithNoise>();
        auto cfg_q = load_json_config(R"({"classname":"QuarticFunctionWithNoise"})",
                                      "test_dif_def_quartic_eval.json");
        auto setup_q = adef::make_and_setup_type<adef::QuarticFunctionWithNoise>(cfg_q, pm);

        auto repo1 = std::make_shared<TestRepository>();
        repo1->set_random(std::make_shared<adef::Random>(777u));
        auto repo2 = std::make_shared<TestRepository>();
        repo2->set_random(std::make_shared<adef::Random>(777u));

        def_q->init(repo1);
        setup_q->init(repo2);

        auto ind1 = make_in_bounds_individual(*def_q);
        auto ind2 = make_in_bounds_individual(*setup_q);
        def_q->evaluate(ind1);
        setup_q->evaluate(ind2);
        if (!require(std::isfinite(ind1->fitness()) &&
                         approx_equal(ind1->fitness(), ind2->fitness()),
                     "QuarticFunctionWithNoise default ctor evaluation must match setup()")) {
            return false;
        }
    }

    // 10 fixed-dimension benchmarks
    if (!verify_benchmark_default_matches_setup<adef::Branin>("Branin", pm) ||
        !verify_benchmark_default_matches_setup<adef::GoldsteinPrice>("GoldsteinPrice", pm) ||
        !verify_benchmark_default_matches_setup<adef::HartmanNo1>("HartmanNo1", pm) ||
        !verify_benchmark_default_matches_setup<adef::HartmanNo2>("HartmanNo2", pm) ||
        !verify_benchmark_default_matches_setup<adef::Kowalik>("Kowalik", pm) ||
        !verify_benchmark_default_matches_setup<adef::ShekelFoxholes>("ShekelFoxholes", pm) ||
        !verify_benchmark_default_matches_setup<adef::ShekelNo1>("ShekelNo1", pm) ||
        !verify_benchmark_default_matches_setup<adef::ShekelNo2>("ShekelNo2", pm) ||
        !verify_benchmark_default_matches_setup<adef::ShekelNo3>("ShekelNo3", pm) ||
        !verify_benchmark_default_matches_setup<adef::SixHumpCamelBack>("SixHumpCamelBack", pm)) {
        return false;
    }

    // Explicit checks for Branin non-uniform bounds, HappyCat/HGBat alpha, and
    // GeneralizedSchwefel2pt26 dynamic optimum
    adef::Branin branin;
    if (!require(branin.dimension_of_decision_space() == 2 &&
                     approx_equal(branin.lower_bound_of_decision_space(0), -5.0) &&
                     approx_equal(branin.upper_bound_of_decision_space(0), 10.0) &&
                     approx_equal(branin.lower_bound_of_decision_space(1), 0.0) &&
                     approx_equal(branin.upper_bound_of_decision_space(1), 15.0) &&
                     approx_equal(branin.optimal_solution(), 0.39788735772973816),
                 "Branin default bounds and optimal must match exact specification")) {
        return false;
    }

    adef::GeneralizedSchwefel2pt26 gs;
    const double expected_gs_opt = -418.982887272433799807913601398 * 30;
    if (!require(approx_equal(gs.optimal_solution(), expected_gs_opt),
                 "GeneralizedSchwefel2pt26 default optimal must match dynamic formula")) {
        return false;
    }

    return true;
}

// ============================================================================
// 3. Configurable benchmarks: ctors, setters, validation, repeated setup, clone
// ============================================================================
template<typename Benchmark>
bool verify_4field_benchmark(const std::string& classname,
                             double default_lb,
                             double default_ub,
                             const adef::PrototypeManager& pm)
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();

    // Parameterized ctors with defaults
    Benchmark b_dim(7);
    if (!require(b_dim.dimension_of_decision_space() == 7 &&
                     approx_equal(b_dim.lower_bound_of_decision_space(0), default_lb) &&
                     approx_equal(b_dim.upper_bound_of_decision_space(6), default_ub) &&
                     approx_equal(b_dim.optimal_solution(), 0.0),
                 classname + "(dim) must preserve benchmark default bounds and optimal")) {
        return false;
    }

    Benchmark b_full(5, -3.5, 4.5, 1.25);
    if (!require(b_full.dimension_of_decision_space() == 5 &&
                     approx_equal(b_full.lower_bound_of_decision_space(0), -3.5) &&
                     approx_equal(b_full.upper_bound_of_decision_space(4), 4.5) &&
                     approx_equal(b_full.optimal_solution(), 1.25),
                 classname + "(dim, lb, ub, opt) must configure all 4 fields")) {
        return false;
    }

    // Setters preserve orthogonal fields
    b_full.set_decision_space_bounds(-2.0, 2.0);
    b_full.set_dimension_of_decision_space(9);
    b_full.set_optimal_solution(-0.5);
    if (!require(b_full.dimension_of_decision_space() == 9 &&
                     approx_equal(b_full.lower_bound_of_decision_space(0), -2.0) &&
                     approx_equal(b_full.upper_bound_of_decision_space(8), 2.0) &&
                     approx_equal(b_full.optimal_solution(), -0.5),
                 classname + " setters must preserve bounds on dimension resize and update optimal")) {
        return false;
    }

    // Invalid inputs throw std::invalid_argument and preserve prior state
    if (!require_throws<std::invalid_argument>(
            []() { Benchmark bad(0); },
            classname + "(0) must throw std::invalid_argument") ||
        !require_throws<std::invalid_argument>(
            []() { Benchmark bad(4, 5.0, 4.0); },
            classname + "(dim, lb > ub) must throw std::invalid_argument") ||
        !require_throws<std::invalid_argument>(
            [&]() { Benchmark bad(4, -1.0, 1.0, nan); },
            classname + "(dim, lb, ub, NaN) must throw std::invalid_argument") ||
        !require_throws<std::invalid_argument>(
            [&]() { b_full.set_dimension_of_decision_space(0); },
            classname + "::set_dimension_of_decision_space(0) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { b_full.set_decision_space_bounds(3.0, -3.0); },
            classname + "::set_decision_space_bounds(inverted) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { b_full.set_decision_space_bounds(-inf, 1.0); },
            classname + "::set_decision_space_bounds(non-finite) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { b_full.set_optimal_solution(inf); },
            classname + "::set_optimal_solution(non-finite) must throw")) {
        return false;
    }
    if (!require(b_full.dimension_of_decision_space() == 9 &&
                     approx_equal(b_full.lower_bound_of_decision_space(0), -2.0) &&
                     approx_equal(b_full.upper_bound_of_decision_space(8), 2.0) &&
                     approx_equal(b_full.optimal_solution(), -0.5),
                 classname + ": failed setters must preserve prior valid state")) {
        return false;
    }

    // Repeated setup() replaces prior bounds cleanly (regression for resize() bug)
    auto cfg1 = load_json_config(
        R"({"classname":")" + classname +
            R"(","dimension_of_decision_space":4,"lower_bound_of_decision_space":-1.5,"upper_bound_of_decision_space":2.5,"optimal_solution":0.75})",
        "test_dif_rep1_" + classname + ".json");
    auto cfg2 = load_json_config(
        R"({"classname":")" + classname +
            R"(","dimension_of_decision_space":6,"lower_bound_of_decision_space":-8.0,"upper_bound_of_decision_space":9.0,"optimal_solution":-2.0})",
        "test_dif_rep2_" + classname + ".json");
    auto cfg_bad = load_json_config(
        R"({"classname":")" + classname +
            R"(","dimension_of_decision_space":0})",
        "test_dif_repbad_" + classname + ".json");

    b_full.setup(cfg1, pm);
    b_full.setup(cfg2, pm);
    for (unsigned int d = 0; d < 6; ++d) {
        if (!require(approx_equal(b_full.lower_bound_of_decision_space(d), -8.0) &&
                         approx_equal(b_full.upper_bound_of_decision_space(d), 9.0),
                     classname + ": repeated setup() must replace all prior bounds at dim " +
                         std::to_string(d))) {
            return false;
        }
    }
    if (!require_throws<std::invalid_argument>(
            [&]() { b_full.setup(cfg_bad, pm); },
            classname + "::setup(dim=0) must throw std::invalid_argument")) {
        return false;
    }
    if (!require(b_full.dimension_of_decision_space() == 6 &&
                     approx_equal(b_full.lower_bound_of_decision_space(0), -8.0) &&
                     approx_equal(b_full.optimal_solution(), -2.0),
                 classname + ": failed setup() must preserve prior state")) {
        return false;
    }

    // Clone isolation
    auto cloned = b_full.clone();
    cloned->set_decision_space_bounds(-1.0, 1.0);
    cloned->set_dimension_of_decision_space(2);
    if (!require(b_full.dimension_of_decision_space() == 6 &&
                     approx_equal(b_full.lower_bound_of_decision_space(0), -8.0) &&
                     cloned->dimension_of_decision_space() == 2 &&
                     approx_equal(cloned->lower_bound_of_decision_space(0), -1.0),
                 classname + "::clone() must be isolated")) {
        return false;
    }

    return true;
}

bool test_configurable_benchmarks()
{
    adef::PrototypeManager pm;
    adef::register_type(pm);

    // 14 standard 4-field benchmarks
    if (!verify_4field_benchmark<adef::Ackley>("Ackley", -32.0, 32.0, pm) ||
        !verify_4field_benchmark<adef::BentCigar>("BentCigar", -100.0, 100.0, pm) ||
        !verify_4field_benchmark<adef::Discus>("Discus", -100.0, 100.0, pm) ||
        !verify_4field_benchmark<adef::GeneralizedPenalizedNo1>("GeneralizedPenalizedNo1", -50.0, 50.0, pm) ||
        !verify_4field_benchmark<adef::GeneralizedPenalizedNo2>("GeneralizedPenalizedNo2", -50.0, 50.0, pm) ||
        !verify_4field_benchmark<adef::Griewank>("Griewank", -600.0, 600.0, pm) ||
        !verify_4field_benchmark<adef::Katsuura>("Katsuura", -100.0, 100.0, pm) ||
        !verify_4field_benchmark<adef::Rastrigin>("Rastrigin", -5.12, 5.12, pm) ||
        !verify_4field_benchmark<adef::Rosenbrock>("Rosenbrock", -30.0, 30.0, pm) ||
        !verify_4field_benchmark<adef::Schwefel1pt2>("Schwefel1pt2", -100.0, 100.0, pm) ||
        !verify_4field_benchmark<adef::Schwefel2pt21>("Schwefel2pt21", -100.0, 100.0, pm) ||
        !verify_4field_benchmark<adef::Schwefel2pt22>("Schwefel2pt22", -10.0, 10.0, pm) ||
        !verify_4field_benchmark<adef::Sphere>("Sphere", -100.0, 100.0, pm) ||
        !verify_4field_benchmark<adef::Step>("Step", -100.0, 100.0, pm)) {
        return false;
    }

    // GeneralizedSchwefel2pt26 dynamic vs explicit optimal
    {
        constexpr double kPerDim = -418.982887272433799807913601398;
        adef::GeneralizedSchwefel2pt26 gs_dyn(10);
        if (!require(gs_dyn.dimension_of_decision_space() == 10 &&
                         approx_equal(gs_dyn.lower_bound_of_decision_space(0), -500.0) &&
                         approx_equal(gs_dyn.upper_bound_of_decision_space(9), 500.0) &&
                         approx_equal(gs_dyn.optimal_solution(), kPerDim * 10),
                     "GeneralizedSchwefel2pt26(10) must compute dynamic optimum")) {
            return false;
        }
        gs_dyn.set_decision_space_bounds(-200.0, 200.0);
        gs_dyn.set_dimension_of_decision_space(6);
        if (!require(gs_dyn.dimension_of_decision_space() == 6 &&
                         approx_equal(gs_dyn.lower_bound_of_decision_space(5), -200.0) &&
                         approx_equal(gs_dyn.optimal_solution(), kPerDim * 6),
                     "GeneralizedSchwefel2pt26 must update dynamic optimum on dimension resize")) {
            return false;
        }

        // Explicit optimal stays fixed across dimension changes
        gs_dyn.set_optimal_solution(-999.0);
        gs_dyn.set_dimension_of_decision_space(12);
        if (!require(gs_dyn.dimension_of_decision_space() == 12 &&
                         approx_equal(gs_dyn.optimal_solution(), -999.0),
                     "GeneralizedSchwefel2pt26 must preserve explicit optimal across resize")) {
            return false;
        }

        adef::GeneralizedSchwefel2pt26 gs_explicit(4, -50.0, 50.0, -123.4);
        gs_explicit.set_dimension_of_decision_space(8);
        if (!require(approx_equal(gs_explicit.optimal_solution(), -123.4),
                     "GeneralizedSchwefel2pt26 explicit ctor optimal must stay fixed on resize")) {
            return false;
        }

        // setup() omitting optimal_solution returns to dynamic mode and replaces bounds
        auto cfg_dyn = load_json_config(
            R"({"classname":"GeneralizedSchwefel2pt26","dimension_of_decision_space":5,"lower_bound_of_decision_space":-10.0,"upper_bound_of_decision_space":10.0})",
            "test_dif_gs_dyn.json");
        gs_explicit.setup(cfg_dyn, pm);
        if (!require(gs_explicit.dimension_of_decision_space() == 5 &&
                         approx_equal(gs_explicit.lower_bound_of_decision_space(0), -10.0) &&
                         approx_equal(gs_explicit.optimal_solution(), kPerDim * 5),
                     "GeneralizedSchwefel2pt26::setup() without optimal_solution must use dynamic optimum")) {
            return false;
        }
        gs_explicit.set_dimension_of_decision_space(3);
        if (!require(approx_equal(gs_explicit.optimal_solution(), kPerDim * 3),
                     "GeneralizedSchwefel2pt26 after setup() without optimal must resume dynamic updates")) {
            return false;
        }
    }

    // HappyCat & HGBat (including dirty-memory placement-new alpha_ regression)
    {
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double inf = std::numeric_limits<double>::infinity();

        alignas(adef::HappyCat) unsigned char hc_buf[sizeof(adef::HappyCat)];
        std::memset(hc_buf, 0xA5, sizeof(hc_buf));
        auto* hc_placed = ::new (static_cast<void*>(hc_buf)) adef::HappyCat();
        struct HcDestroy { adef::HappyCat* p; ~HcDestroy() { p->~HappyCat(); } } hc_guard{ hc_placed };

        alignas(adef::HGBat) unsigned char hg_buf[sizeof(adef::HGBat)];
        std::memset(hg_buf, 0xA5, sizeof(hg_buf));
        auto* hg_placed = ::new (static_cast<void*>(hg_buf)) adef::HGBat();
        struct HgDestroy { adef::HGBat* p; ~HgDestroy() { p->~HGBat(); } } hg_guard{ hg_placed };

        if (!require(approx_equal(hc_placed->alpha(), 0.125) &&
                         approx_equal(hg_placed->alpha(), 0.25),
                     "Placement-new HappyCat/HGBat must initialize alpha to 0.125 / 0.25")) {
            return false;
        }

        adef::HappyCat hc(6, -10.0, 10.0, 0.5, 0.375);
        adef::HGBat hg(6, -10.0, 10.0, 0.5, 0.5);
        if (!require(hc.dimension_of_decision_space() == 6 &&
                         approx_equal(hc.alpha(), 0.375) &&
                         hg.dimension_of_decision_space() == 6 &&
                         approx_equal(hg.alpha(), 0.5),
                     "HappyCat/HGBat 5-field constructors must initialize alpha")) {
            return false;
        }

        auto ind_a = std::make_shared<adef::Individual>(std::vector<double>(6, 2.0),
                                                        std::vector<double>{0.0});
        auto ind_b = std::make_shared<adef::Individual>(std::vector<double>(6, 2.0),
                                                        std::vector<double>{0.0});
        hc.evaluate(ind_a);
        hc.set_alpha(0.5);
        hc.evaluate(ind_b);
        if (!require(approx_equal(hc.alpha(), 0.5) &&
                         !approx_equal(ind_a->fitness(), ind_b->fitness()),
                     "HappyCat::set_alpha must update alpha and affect evaluation")) {
            return false;
        }

        if (!require_throws<std::invalid_argument>(
                [&]() { adef::HappyCat bad(4, -1.0, 1.0, 0.0, nan); },
                "HappyCat with NaN alpha must throw") ||
            !require_throws<std::invalid_argument>(
                [&]() { hc.set_alpha(inf); },
                "HappyCat::set_alpha(Inf) must throw") ||
            !require_throws<std::invalid_argument>(
                [&]() { adef::HGBat bad(4, -1.0, 1.0, 0.0, -inf); },
                "HGBat with -Inf alpha must throw") ||
            !require_throws<std::invalid_argument>(
                [&]() { hg.set_alpha(nan); },
                "HGBat::set_alpha(NaN) must throw")) {
            return false;
        }
        if (!require(approx_equal(hc.alpha(), 0.5) && approx_equal(hg.alpha(), 0.5),
                     "Failed set_alpha must preserve prior alpha")) {
            return false;
        }

        auto hc_clone = hc.clone();
        hc_clone->set_alpha(0.125);
        auto hg_clone = hg.clone();
        hg_clone->set_alpha(0.25);
        if (!require(approx_equal(hc.alpha(), 0.5) && approx_equal(hc_clone->alpha(), 0.125) &&
                         approx_equal(hg.alpha(), 0.5) && approx_equal(hg_clone->alpha(), 0.25),
                     "HappyCat/HGBat clone must isolate alpha")) {
            return false;
        }
    }

    // QuarticFunctionWithNoise (1-field dimension-configurable)
    {
        adef::QuarticFunctionWithNoise q(8);
        if (!require(q.dimension_of_decision_space() == 8 &&
                         approx_equal(q.lower_bound_of_decision_space(0), -1.28) &&
                         approx_equal(q.upper_bound_of_decision_space(7), 1.28) &&
                         approx_equal(q.optimal_solution(), 0.0),
                     "QuarticFunctionWithNoise(dim) must set dimension with fixed bounds")) {
            return false;
        }
        q.set_dimension_of_decision_space(12);
        if (!require(q.dimension_of_decision_space() == 12 &&
                         approx_equal(q.lower_bound_of_decision_space(11), -1.28) &&
                         approx_equal(q.upper_bound_of_decision_space(11), 1.28),
                     "QuarticFunctionWithNoise::set_dimension_of_decision_space must preserve fixed bounds")) {
            return false;
        }
        if (!require_throws<std::invalid_argument>(
                []() { adef::QuarticFunctionWithNoise bad(0); },
                "QuarticFunctionWithNoise(0) must throw") ||
            !require_throws<std::invalid_argument>(
                [&]() { q.set_dimension_of_decision_space(0); },
                "QuarticFunctionWithNoise::set_dimension_of_decision_space(0) must throw")) {
            return false;
        }
        if (!require(q.dimension_of_decision_space() == 12,
                     "Failed QuarticFunctionWithNoise setter must preserve dimension")) {
            return false;
        }
        auto cfg_q_bad = load_json_config(
            R"({"classname":"QuarticFunctionWithNoise","dimension_of_decision_space":0})",
            "test_dif_q_bad.json");
        if (!require_throws<std::invalid_argument>(
                [&]() { q.setup(cfg_q_bad, pm); },
                "QuarticFunctionWithNoise::setup(dim=0) must throw")) {
            return false;
        }
        if (!require(q.dimension_of_decision_space() == 12,
                     "Failed QuarticFunctionWithNoise::setup must preserve dimension")) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// 4. Individual direct initialization & dirty-memory fitness_ regression
// ============================================================================
bool test_individual_direct_init()
{
    alignas(adef::Individual) unsigned char buf[sizeof(adef::Individual)];
    std::memset(buf, 0xA5, sizeof(buf));
    auto* placed = ::new (static_cast<void*>(buf)) adef::Individual();
    struct Destroy { adef::Individual* p; ~Destroy() { p->~Individual(); } } guard{ placed };

    if (!require(placed->dimension_of_variable() == 0 &&
                     placed->dimension_of_objective() == 0 &&
                     placed->fitness() == 0.0,
                 "Default-constructed Individual over dirty memory must initialize fitness_ to 0.0")) {
        return false;
    }

    adef::Individual ind_dim(4);
    if (!require(ind_dim.dimension_of_variable() == 4 &&
                     ind_dim.dimension_of_objective() == 1 &&
                     ind_dim.fitness() == 0.0 &&
                     ind_dim.variables(3) == 0.0 &&
                     ind_dim.objectives(0) == 0.0,
                 "Individual(dim_var) must default dim_obj=1, fitness=0.0, and zero-fill")) {
        return false;
    }

    adef::Individual ind_dim_full(3, 2, -7.5);
    if (!require(ind_dim_full.dimension_of_variable() == 3 &&
                     ind_dim_full.dimension_of_objective() == 2 &&
                     approx_equal(ind_dim_full.fitness(), -7.5),
                 "Individual(dim_var, dim_obj, fitness) must initialize dimensions and fitness")) {
        return false;
    }

    adef::Individual ind_vec(std::vector<double>{1.0, 2.0, 3.0});
    if (!require(ind_vec.dimension_of_variable() == 3 &&
                     ind_vec.dimension_of_objective() == 0 &&
                     ind_vec.fitness() == 0.0 &&
                     approx_equal(ind_vec.variables(2), 3.0),
                 "Individual(variables) must default empty objectives and 0.0 fitness")) {
        return false;
    }

    adef::Individual ind_vec_full({1.0, -2.0}, {5.0}, 5.0);
    if (!require(ind_vec_full.dimension_of_variable() == 2 &&
                     ind_vec_full.dimension_of_objective() == 1 &&
                     approx_equal(ind_vec_full.objectives(0), 5.0) &&
                     approx_equal(ind_vec_full.fitness(), 5.0),
                 "Individual(variables, objectives, fitness) must store all values")) {
        return false;
    }

    // Resize & setter methods
    ind_vec.resize_variables(5);
    ind_vec.resize_objectives(1);
    if (!require(ind_vec.dimension_of_variable() == 5 &&
                     approx_equal(ind_vec.variables(2), 3.0) &&
                     ind_vec.variables(4) == 0.0 &&
                     ind_vec.dimension_of_objective() == 1 &&
                     ind_vec.objectives(0) == 0.0,
                 "Individual resize methods must zero-initialize new entries")) {
        return false;
    }

    ind_vec.set_variables({3.0, 4.0});
    ind_vec.set_objectives({25.0});
    if (!require(ind_vec.dimension_of_variable() == 2 &&
                     approx_equal(ind_vec.variables(0), 3.0) &&
                     approx_equal(ind_vec.variables(1), 4.0) &&
                     approx_equal(ind_vec.objectives(0), 25.0),
                 "Individual set_variables/set_objectives must replace contents")) {
        return false;
    }

    // Direct evaluation against default-constructed Sphere
    auto sphere = std::make_shared<adef::Sphere>(2);
    auto eval_ind = std::make_shared<adef::Individual>(std::vector<double>{3.0, 4.0},
                                                       std::vector<double>{0.0});
    sphere->evaluate(eval_ind);
    if (!require(approx_equal(eval_ind->fitness(), 25.0) &&
                     approx_equal(eval_ind->objectives(0), 25.0),
                 "Direct evaluation of Individual on default Sphere must produce 25.0")) {
        return false;
    }

    // Clone isolation
    auto cloned = eval_ind->clone();
    cloned->variables(0) = 10.0;
    cloned->set_fitness_value(99.0);
    if (!require(approx_equal(eval_ind->variables(0), 3.0) &&
                     approx_equal(eval_ind->fitness(), 25.0),
                 "Individual::clone() must deep-copy variables, objectives, and fitness")) {
        return false;
    }

    return true;
}

// ============================================================================
// 5. Population direct initialization, layered shared_ptr ownership, clone
// ============================================================================
bool test_population_direct_init()
{
    // Prototype-cloning with omitted / null prototype
    adef::Population pop_default(4);
    adef::Population pop_null_proto(3, nullptr);
    adef::Population pop_empty(0);
    if (!require(pop_default.population_size() == 4 &&
                     pop_null_proto.population_size() == 3 &&
                     pop_empty.population_size() == 0,
                 "Population(size, nullptr) must construct requested number of individuals")) {
        return false;
    }
    pop_default.at(0)->set_fitness_value(12.0);
    if (!require(pop_default.at(0) != pop_default.at(1) &&
                     pop_default.at(1)->fitness() == 0.0,
                 "Default-prototype Population slots must be independent")) {
        return false;
    }

    // Prototype-cloning with custom Individual subclass
    auto proto = std::make_shared<TaggedIndividual>(std::vector<double>{1.5, -2.5}, 42);
    adef::Population pop_proto(3, proto);
    proto->variables(0) = 99.0;
    proto->set_tag(7);
    if (!require(pop_proto.population_size() == 3,
                 "Population(size, prototype) must create size slots")) {
        return false;
    }
    for (std::size_t i = 0; i < 3; ++i) {
        auto tagged = std::dynamic_pointer_cast<TaggedIndividual>(pop_proto.at(i));
        if (!require(tagged != nullptr &&
                         tagged != proto &&
                         tagged->tag() == 42 &&
                         approx_equal(tagged->variables(0), 1.5),
                     "Population(size, prototype) must polymorphically clone prototype per slot")) {
            return false;
        }
    }
    std::dynamic_pointer_cast<TaggedIndividual>(pop_proto.at(0))->set_tag(100);
    if (!require(std::dynamic_pointer_cast<TaggedIndividual>(pop_proto.at(1))->tag() == 42,
                 "Mutating one cloned slot must not affect sibling slots")) {
        return false;
    }

    // Explicit vector constructor: stores pointers directly without cloning
    auto ind_a = std::make_shared<adef::Individual>(std::vector<double>{1.0}, std::vector<double>{0.0}, 1.0);
    auto ind_b = std::make_shared<adef::Individual>(std::vector<double>{2.0}, std::vector<double>{0.0}, 2.0);
    adef::Population pop_vec(std::vector<std::shared_ptr<adef::Individual>>{ ind_a, ind_b });
    if (!require(pop_vec.population_size() == 2 &&
                     pop_vec.at(0) == ind_a &&
                     pop_vec.at(1) == ind_b,
                 "Population(vector) must store provided shared_ptr handles directly")) {
        return false;
    }
    ind_a->set_fitness_value(55.0);
    if (!require(approx_equal(pop_vec.at(0)->fitness(), 55.0),
                 "External mutations to directly stored Individual must be visible")) {
        return false;
    }

    // Reject null elements with strong exception guarantee
    if (!require_throws<std::invalid_argument>(
            [&]() {
                adef::Population bad(std::vector<std::shared_ptr<adef::Individual>>{ ind_a, nullptr });
            },
            "Population(vector with null) must throw std::invalid_argument") ||
        !require_throws<std::invalid_argument>(
            [&]() {
                pop_vec.set_individuals(std::vector<std::shared_ptr<adef::Individual>>{ nullptr });
            },
            "Population::set_individuals(vector with null) must throw std::invalid_argument")) {
        return false;
    }
    if (!require(pop_vec.population_size() == 2 && pop_vec.at(0) == ind_a,
                 "Failed Population::set_individuals must preserve prior individuals")) {
        return false;
    }

    // Clone isolation of Population constructed from explicit vector
    auto pop_clone = pop_vec.clone();
    ind_a->set_fitness_value(999.0);
    if (!require(pop_clone->at(0) != ind_a &&
                     approx_equal(pop_clone->at(0)->fitness(), 55.0),
                 "Population::clone() must deep-copy every individual independently")) {
        return false;
    }

    // set_individuals(size, prototype) replaces cleanly
    pop_vec.set_individuals(5, proto);
    if (!require(pop_vec.population_size() == 5 &&
                     std::dynamic_pointer_cast<TaggedIndividual>(pop_vec.at(4))->tag() == 7,
                 "Population::set_individuals(size, prototype) must replace contents")) {
        return false;
    }

    return true;
}

// ============================================================================
// 6. Evolution direct initialization & dirty-memory max_generation_ regression
// ============================================================================
bool test_evolution_direct_init()
{
    alignas(adef::Evolution) unsigned char buf[sizeof(adef::Evolution)];
    std::memset(buf, 0xA5, sizeof(buf));
    auto* placed = ::new (static_cast<void*>(buf)) adef::Evolution();
    struct Destroy { adef::Evolution* p; ~Destroy() { p->~Evolution(); } } guard{ placed };

    if (!require(placed->max_generation() == 0,
                 "Default-constructed Evolution over dirty memory must initialize max_generation_ to 0")) {
        return false;
    }

    adef::Evolution evo(150);
    if (!require(evo.max_generation() == 150,
                 "Evolution(150) must store max_generation == 150")) {
        return false;
    }
    evo.set_max_generation(0);
    if (!require(evo.max_generation() == 0,
                 "Evolution::set_max_generation(0) must be allowed")) {
        return false;
    }
    evo.set_max_generation(42);
    auto evo_clone = evo.clone();
    evo_clone->set_max_generation(99);
    if (!require(evo.max_generation() == 42 && evo_clone->max_generation() == 99,
                 "Evolution::clone() must isolate max_generation")) {
        return false;
    }
    return true;
}

// ============================================================================
// 7. Statistics direct initialization, validation, runtime reset & clone
// ============================================================================
bool test_statistics_direct_init()
{
    using Item = adef::Statistics::Item;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();

    adef::Statistics def_stats;
    if (!require(def_stats.items().empty() &&
                     approx_equal(def_stats.success_error(), 0.00001),
                 "Default Statistics must have empty items and 0.00001 success_error")) {
        return false;
    }

    InspectableStatistics stats({ Item::cr, Item::f }, 0.25);
    const std::vector<Item> expected_initial = { Item::cr, Item::f };
    if (!require(stats.items() == expected_initial &&
                     approx_equal(stats.success_error(), 0.25),
                 "Statistics(items, success_error) must store configured items and tolerance")) {
        return false;
    }

    // Zero success_error is valid
    adef::Statistics zero_tol({ Item::parents }, 0.0);
    if (!require(zero_tol.success_error() == 0.0 &&
                     zero_tol.items() == std::vector<Item>{ Item::parents },
                 "Statistics must allow success_error == 0.0")) {
        return false;
    }

    // Populate runtime statistics before testing failed and valid setters
    auto prob = std::make_shared<adef::Sphere>(2);
    auto pop = std::make_shared<adef::Population>(std::vector<std::shared_ptr<adef::Individual>>{
        std::make_shared<adef::Individual>(std::vector<double>{0.1, 0.1}, std::vector<double>{0.1}, 0.1),
        std::make_shared<adef::Individual>(std::vector<double>{1.0, 1.0}, std::vector<double>{2.0}, 2.0)
    });
    auto repos = std::make_shared<TestRepository>();
    repos->set_problem(prob);
    repos->set_population(pop);

    stats.increase_number_of_fitness_evaluations();
    stats.increase_number_of_fitness_evaluations();
    stats.take_statistics(repos);
    stats.store_statistics_all_individuals(Item::f, { 0.5, 0.7 });

    if (!require(stats.number_of_fitness_evaluations() == 2 &&
                     stats.best_fitness().size() == 1 &&
                     stats.is_evolve_success(repos) &&
                     stats.has_recorded_item(Item::f),
                 "Statistics runtime state should be populated before setter tests")) {
        return false;
    }

    // Invalid inputs throw std::invalid_argument and preserve BOTH config and runtime state
    const auto bad_item = static_cast<Item>(99);
    if (!require_throws<std::invalid_argument>(
            [&]() { adef::Statistics bad({ bad_item }); },
            "Statistics ctor with invalid Item must throw") ||
        !require_throws<std::invalid_argument>(
            []() { adef::Statistics bad({ Item::f, Item::f }); },
            "Statistics ctor with duplicate Item must throw") ||
        !require_throws<std::invalid_argument>(
            []() { adef::Statistics bad({}, -0.01); },
            "Statistics ctor with negative success_error must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { adef::Statistics bad({}, nan); },
            "Statistics ctor with NaN success_error must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { stats.set_items({ bad_item }); },
            "set_items with invalid Item must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { stats.set_items({ Item::parents, Item::parents }); },
            "set_items with duplicate Item must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { stats.set_success_error(-1.0); },
            "set_success_error(negative) must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { stats.set_success_error(inf); },
            "set_success_error(Inf) must throw")) {
        return false;
    }

    // Invalid JSON setup() also fails fast and preserves state
    adef::PrototypeManager pm;
    adef::register_type(pm);
    auto cfg_unknown = load_json_config(
        R"({"classname":"Statistics","item":["unknown_item"]})",
        "test_dif_stats_unknown.json");
    auto cfg_dup = load_json_config(
        R"({"classname":"Statistics","item":["f","f"]})",
        "test_dif_stats_dup.json");
    auto cfg_neg = load_json_config(
        R"({"classname":"Statistics","success_error":-0.1,"item":[]})",
        "test_dif_stats_neg.json");
    if (!require_throws<std::invalid_argument>(
            [&]() { stats.setup(cfg_unknown, pm); },
            "Statistics::setup with unknown item must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { stats.setup(cfg_dup, pm); },
            "Statistics::setup with duplicate item must throw") ||
        !require_throws<std::invalid_argument>(
            [&]() { stats.setup(cfg_neg, pm); },
            "Statistics::setup with negative success_error must throw")) {
        return false;
    }

    if (!require(stats.items() == expected_initial &&
                     approx_equal(stats.success_error(), 0.25) &&
                     stats.number_of_fitness_evaluations() == 2 &&
                     stats.best_fitness().size() == 1 &&
                     stats.has_recorded_item(Item::f),
                 "Failed Statistics setters/setup must preserve config and runtime state")) {
        return false;
    }

    // Valid set_items resets runtime statistics consistently with setup()
    stats.set_items({ Item::parents, Item::offspring });
    if (!require(stats.items() == std::vector<Item>{ Item::parents, Item::offspring } &&
                     approx_equal(stats.success_error(), 0.25) &&
                     stats.number_of_fitness_evaluations() == 0 &&
                     stats.best_fitness().empty() &&
                     stats.best_fitness_so_far() == std::numeric_limits<double>::max() &&
                     !stats.is_evolve_success(repos) &&
                     !stats.has_recorded_item(Item::f),
                 "Valid set_items must update items and reset runtime statistics")) {
        return false;
    }

    // Repopulate then call valid set_success_error -> must reset runtime statistics
    stats.increase_number_of_fitness_evaluations();
    stats.take_statistics(repos);
    stats.set_success_error(0.05);
    if (!require(approx_equal(stats.success_error(), 0.05) &&
                     stats.items() == std::vector<Item>{ Item::parents, Item::offspring } &&
                     stats.number_of_fitness_evaluations() == 0 &&
                     stats.best_fitness().empty() &&
                     !stats.is_evolve_success(repos),
                 "Valid set_success_error must update tolerance and reset runtime statistics")) {
        return false;
    }

    // Clone isolation
    auto cloned = stats.clone();
    cloned->set_items({ Item::f });
    cloned->set_success_error(0.5);
    if (!require(stats.items() == std::vector<Item>{ Item::parents, Item::offspring } &&
                     approx_equal(stats.success_error(), 0.05) &&
                     cloned->items() == std::vector<Item>{ Item::f } &&
                     approx_equal(cloned->success_error(), 0.5),
                 "Statistics::clone() must isolate configuration")) {
        return false;
    }

    return true;
}

// ============================================================================
// 8. DEVariantY direct initialization, dirty-memory default & zero rejection
// ============================================================================
bool test_de_variant_y_direct_init()
{
    alignas(adef::DEVariantY) unsigned char buf[sizeof(adef::DEVariantY)];
    std::memset(buf, 0xA5, sizeof(buf));
    auto* placed = ::new (static_cast<void*>(buf)) adef::DEVariantY();
    struct Destroy { adef::DEVariantY* p; ~Destroy() { p->~DEVariantY(); } } guard{ placed };

    if (!require(placed->number_of_difference_vector() == 1 &&
                     placed->number_of_indexes() == 2,
                 "Default-constructed DEVariantY over dirty memory must default to 1")) {
        return false;
    }

    // Safe difference_vector() execution on default-constructed DEVariantY (no % 0 UB)
    auto pop = std::make_shared<adef::Population>(std::vector<std::shared_ptr<adef::Individual>>{
        std::make_shared<adef::Individual>(std::vector<double>{5.0, 2.0}, std::vector<double>{0.0}),
        std::make_shared<adef::Individual>(std::vector<double>{1.0, 3.0}, std::vector<double>{0.0}),
        std::make_shared<adef::Individual>(std::vector<double>{8.0, 4.0}, std::vector<double>{0.0}),
        std::make_shared<adef::Individual>(std::vector<double>{2.0, 1.0}, std::vector<double>{0.0})
    });
    auto diffs_default = placed->difference_vector({ 0, 1 }, pop);
    if (!require(diffs_default.size() == 1 &&
                     approx_equal(diffs_default[0]->variables(0), 4.0) &&
                     approx_equal(diffs_default[0]->variables(1), -1.0),
                 "Default DEVariantY::difference_vector must compute ind[0] - ind[1] safely")) {
        return false;
    }

    adef::DEVariantY y(2);
    if (!require(y.number_of_difference_vector() == 2 &&
                     y.number_of_indexes() == 4,
                 "DEVariantY(2) must store 2 and require 4 indexes")) {
        return false;
    }
    auto diffs_two = y.difference_vector({ 0, 1, 2, 3 }, pop);
    if (!require(diffs_two.size() == 2 &&
                     approx_equal(diffs_two[1]->variables(0), 6.0) &&
                     approx_equal(diffs_two[1]->variables(1), 3.0),
                 "DEVariantY(2)::difference_vector must compute two differences")) {
        return false;
    }

    // Reject 0 in constructor, setter, and setup()
    adef::PrototypeManager pm;
    adef::register_type(pm);
    auto cfg_zero = load_json_config(
        R"({"classname":"DEVariantY","number_of_difference_vector":0})",
        "test_dif_devy_zero.json");
    if (!require_throws<std::invalid_argument>(
            []() { adef::DEVariantY bad(0); },
            "DEVariantY(0) must throw std::invalid_argument") ||
        !require_throws<std::invalid_argument>(
            [&]() { y.set_number_of_difference_vector(0); },
            "DEVariantY::set_number_of_difference_vector(0) must throw std::invalid_argument") ||
        !require_throws<std::invalid_argument>(
            [&]() { y.setup(cfg_zero, pm); },
            "DEVariantY::setup(0) must throw std::invalid_argument")) {
        return false;
    }
    if (!require(y.number_of_difference_vector() == 2,
                 "Failed DEVariantY setter/setup must preserve prior state")) {
        return false;
    }

    y.set_number_of_difference_vector(3);
    auto y_clone = y.clone();
    y_clone->set_number_of_difference_vector(1);
    if (!require(y.number_of_difference_vector() == 3 &&
                     y_clone->number_of_difference_vector() == 1,
                 "DEVariantY::clone() must isolate state")) {
        return false;
    }

    return true;
}

// ============================================================================
// 9. SystemStatistics::Config aggregate construction & validation
// ============================================================================
bool test_system_statistics_config()
{
    using Mode = adef::SystemStatistics::OrderMode;
    using Config = adef::SystemStatistics::Config;

    // Default aggregate
    adef::SystemStatistics def_cfg_stats(Config{});
    if (!require(def_cfg_stats.problem_order_mode() == Mode::Name &&
                     def_cfg_stats.problem_order().empty() &&
                     def_cfg_stats.algorithm_order_mode() == Mode::Name &&
                     def_cfg_stats.algorithm_order().empty(),
                 "SystemStatistics(Config{}) must default both axes to Name with empty lists")) {
        return false;
    }

    // Mixed Input + Custom ordering matches setter-configured output byte-for-byte
    Config cfg;
    cfg.problem_order_mode = Mode::Custom;
    cfg.problem_order = { "Bent Cigar", "Sphere" };
    cfg.algorithm_order_mode = Mode::Input;

    adef::SystemStatistics direct_stats(cfg);
    adef::SystemStatistics setter_stats;
    setter_stats.set_problem_order({ "Bent Cigar", "Sphere" });
    setter_stats.set_algorithm_order_mode(Mode::Input);

    auto exp1 = std::make_shared<StubExperiment>(
        "jDE", std::make_shared<adef::Sphere>(2), 10.0, 0.0, 0.0);
    auto exp2 = std::make_shared<StubExperiment>(
        "DEPD", std::make_shared<adef::BentCigar>(2), 20.0, 1.0, 1.0);
    direct_stats.take_statistics(exp1);
    direct_stats.take_statistics(exp2);
    setter_stats.take_statistics(exp1);
    setter_stats.take_statistics(exp2);

    TempFilesGuard guard;
    const std::string p_direct = "test_dif_sysstat_direct";
    const std::string p_setter = "test_dif_sysstat_setter";
    guard.track_system_csvs(p_direct);
    guard.track_system_csvs(p_setter);
    direct_stats.output_statistics(p_direct);
    setter_stats.output_statistics(p_setter);

    const std::vector<std::string> suffixes = {
        "_FEs.csv", "_Error.csv", "_Fitness_so_far.csv", "_success_performance.csv"
    };
    for (const auto& suffix : suffixes) {
        if (!require(read_file_text(p_direct + suffix) == read_file_text(p_setter + suffix),
                     "SystemStatistics(Config) CSV " + suffix +
                         " must match setter-configured output byte-for-byte")) {
            return false;
        }
    }

    // Empty Custom list is valid for zero-experiment sets
    Config empty_custom{ Mode::Custom, {}, Mode::Custom, {} };
    adef::SystemStatistics empty_stats(empty_custom);
    if (!require(empty_stats.problem_order_mode() == Mode::Custom &&
                     empty_stats.problem_order().empty() &&
                     empty_stats.algorithm_order_mode() == Mode::Custom &&
                     empty_stats.algorithm_order().empty(),
                 "SystemStatistics(Config) must allow empty Custom lists")) {
        return false;
    }

    // Invalid Config combinations fail fast
    if (!require_throws<std::invalid_argument>(
            []() {
                Config bad{ Mode::Custom, { "Sphere", "Sphere" }, Mode::Name, {} };
                adef::SystemStatistics s(bad);
            },
            "Duplicate problem_order in Config must throw std::invalid_argument") ||
        !require_throws<std::invalid_argument>(
            []() {
                Config bad{ Mode::Name, {}, Mode::Custom, { "jDE", "jDE" } };
                adef::SystemStatistics s(bad);
            },
            "Duplicate algorithm_order in Config must throw std::invalid_argument") ||
        !require_throws<std::invalid_argument>(
            []() {
                Config bad{ Mode::Name, { "Sphere" }, Mode::Name, {} };
                adef::SystemStatistics s(bad);
            },
            "Non-empty problem_order with OrderMode::Name must throw std::invalid_argument") ||
        !require_throws<std::invalid_argument>(
            []() {
                Config bad{ Mode::Name, {}, Mode::Input, { "jDE" } };
                adef::SystemStatistics s(bad);
            },
            "Non-empty algorithm_order with OrderMode::Input must throw std::invalid_argument") ||
        !require_throws<std::invalid_argument>(
            []() {
                Config bad{ static_cast<Mode>(99), {}, Mode::Name, {} };
                adef::SystemStatistics s(bad);
            },
            "Invalid problem_order_mode enumerator must throw std::invalid_argument") ||
        !require_throws<std::invalid_argument>(
            []() {
                Config bad{ Mode::Name, {}, static_cast<Mode>(99), {} };
                adef::SystemStatistics s(bad);
            },
            "Invalid algorithm_order_mode enumerator must throw std::invalid_argument")) {
        return false;
    }

    // Clone isolation
    auto cloned = direct_stats.clone();
    cloned->set_problem_order_mode(Mode::Name);
    if (!require(direct_stats.problem_order_mode() == Mode::Custom &&
                     direct_stats.problem_order() == std::vector<std::string>{ "Bent Cigar", "Sphere" } &&
                     cloned->problem_order_mode() == Mode::Name,
                 "SystemStatistics::clone() must isolate ordering configuration")) {
        return false;
    }

    return true;
}

// ============================================================================
// 10. Pre-existing foundation fixes: Evaluator & Repository::clone() dispatch
// ============================================================================
bool test_foundation_bugfix_regressions()
{
    // Evaluator direct construction, clone, and evaluation
    auto eval = std::make_shared<adef::Evaluator>();
    auto eval_clone = eval->clone();
    auto prob = std::make_shared<adef::Sphere>(2);
    auto pop = std::make_shared<adef::Population>(std::vector<std::shared_ptr<adef::Individual>>{
        std::make_shared<adef::Individual>(std::vector<double>{3.0, 4.0}, std::vector<double>{0.0}),
        std::make_shared<adef::Individual>(std::vector<double>{1.0, 2.0}, std::vector<double>{0.0})
    });
    auto stats = std::make_shared<adef::Statistics>();
    eval_clone->evaluate(pop, prob, stats);
    if (!require(stats->number_of_fitness_evaluations() == 2 &&
                     approx_equal(pop->at(0)->fitness(), 25.0) &&
                     approx_equal(pop->at(1)->fitness(), 5.0),
                 "Cloned Evaluator must evaluate population and account for FEs")) {
        return false;
    }

    // Repository::clone() polymorphic dispatch through clone_impl()
    auto derived = std::make_shared<TaggedRepository>("alpha");
    std::shared_ptr<adef::Repository> base_view = derived;
    auto cloned_base = base_view->clone();
    auto cloned_derived = std::dynamic_pointer_cast<TaggedRepository>(cloned_base);
    if (!require(cloned_derived != nullptr &&
                     cloned_derived != derived &&
                     cloned_derived->tag() == "alpha" &&
                     cloned_derived->algorithm_name() == "TaggedAlg" &&
                     cloned_derived->problem() != nullptr &&
                     cloned_derived->problem() != derived->problem() &&
                     cloned_derived->problem()->dimension_of_decision_space() == 4,
                 "Repository::clone() must dispatch polymorphically via clone_impl() and deep-copy")) {
        return false;
    }
    cloned_derived->set_tag("beta");
    if (!require(derived->tag() == "alpha" && cloned_derived->tag() == "beta",
                 "Cloned custom Repository must be isolated from original")) {
        return false;
    }

    return true;
}

} // namespace

int main()
{
    int failures = 0;
    auto run = [&](const char* name, bool (*fn)()) {
        try {
            if (fn()) {
                std::cout << "PASS: " << name << std::endl;
            }
            else {
                std::cerr << "FAILED: " << name << std::endl;
                ++failures;
            }
        }
        catch (const std::exception& ex) {
            std::cerr << "FAILED (uncaught std::exception): " << name
                      << " -> " << ex.what() << std::endl;
            ++failures;
        }
        catch (...) {
            std::cerr << "FAILED (uncaught unknown exception): " << name << std::endl;
            ++failures;
        }
    };

    run("test_problem_base_helpers", test_problem_base_helpers);
    run("test_all_28_benchmarks_default_vs_setup", test_all_28_benchmarks_default_vs_setup);
    run("test_configurable_benchmarks", test_configurable_benchmarks);
    run("test_individual_direct_init", test_individual_direct_init);
    run("test_population_direct_init", test_population_direct_init);
    run("test_evolution_direct_init", test_evolution_direct_init);
    run("test_statistics_direct_init", test_statistics_direct_init);
    run("test_de_variant_y_direct_init", test_de_variant_y_direct_init);
    run("test_system_statistics_config", test_system_statistics_config);
    run("test_foundation_bugfix_regressions", test_foundation_bugfix_regressions);

    if (failures == 0) {
        std::cout << "All direct initialization foundation tests passed." << std::endl;
        return 0;
    }
    std::cerr << failures << " test group(s) failed." << std::endl;
    return 1;
}
