#include <any>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "adef.h"
#include "Configuration.h"
#include "Evolution.h"
#include "Individual.h"
#include "Parameters.h"
#include "Population.h"
#include "Problem.h"
#include "PrototypeManager.h"
#include "Random.h"
#include "Repository.h"
#include "Statistics.h"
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
        std::cerr << "FAIL: " << message << " (unexpected exception: "
                  << ex.what() << ")" << std::endl;
        return false;
    }
    catch (...) {
        std::cerr << "FAIL: " << message << " (unknown exception)" << std::endl;
        return false;
    }
    std::cerr << "FAIL: " << message << " (no exception thrown)" << std::endl;
    return false;
}

bool approx_equal(double lhs, double rhs, double tolerance = 1e-12)
{
    return std::abs(lhs - rhs) <= tolerance;
}

class TempFileGuard
{
public:
    explicit TempFileGuard(std::string filename) :
        filename_(std::move(filename))
    {
    }

    ~TempFileGuard()
    {
        std::remove(filename_.c_str());
    }

    TempFileGuard(const TempFileGuard&) = delete;
    TempFileGuard& operator=(const TempFileGuard&) = delete;

private:
    std::string filename_;
};

adef::Configuration load_json_config(const std::string& json_text,
                                     const std::string& filename)
{
    TempFileGuard guard(filename);
    {
        std::ofstream ofs(filename);
        ofs << json_text;
    }

    adef::Configuration config;
    if (!config.load_config(filename)) {
        throw std::runtime_error("Failed to load test configuration: " + filename);
    }
    return config;
}

class TestRepository : public adef::Repository
{
public:
    TestRepository()
    {
        parameters_ = std::make_shared<adef::Parameters>();
    }

    void set_problem(std::shared_ptr<adef::Problem> prob)
    {
        problem_ = std::move(prob);
    }

    void set_random(std::shared_ptr<adef::Random> rng)
    {
        random_ = std::move(rng);
    }

    void set_population(std::shared_ptr<adef::Population> pop)
    {
        population_ = std::move(pop);
    }

    void set_offspring(std::shared_ptr<adef::Population> off)
    {
        offspring_ = std::move(off);
    }
};

class ConfigurableKindProblem : public adef::Problem
{
public:
    explicit ConfigurableKindProblem(ProblemKind kind) :
        adef::Problem(kind == MIN ? "MinTestProblem" : "MaxTestProblem")
    {
        problem_kind_ = kind;
        dimension_of_decision_space_ = 5;
        boundaries_of_decision_space_.assign(5, Boundary(-10.0, 10.0));
        dimension_of_objective_space_ = 1;
        optimal_solution_ = 0.0;
    }

    void setup(const adef::Configuration& config,
               const adef::PrototypeManager& pm) override
    {
        adef::Problem::setup(config, pm);
    }

    void evaluation_function(std::shared_ptr<adef::Individual> individual) const override
    {
        double sum = 0.0;
        for (unsigned int i = 0; i < dimension_of_decision_space_; ++i) {
            sum += individual->variables(i) * individual->variables(i);
        }
        const double val = (problem_kind_ == MAX) ? -sum : sum;
        individual->objectives() = val;
        individual->set_fitness_value(val);
    }

private:
    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<ConfigurableKindProblem>(*this);
    }
};

// Spy RealFunction that tracks prepare(), generate(), and consolidate() calls
// and optionally consumes one RNG draw in generate() to verify lazy branching.
class SpyRealFunction : public adef::RealFunction
{
public:
    explicit SpyRealFunction(double value = 0.0, bool draw_rng = false) :
        value_(value),
        draw_rng_(draw_rng)
    {
    }

    std::shared_ptr<SpyRealFunction> clone() const
    {
        return std::dynamic_pointer_cast<SpyRealFunction>(clone_impl());
    }

    void setup(const adef::Configuration& config,
               const adef::PrototypeManager& /*pm*/) override
    {
        ++global_setup_count_;
        auto val_cfg = config.get_config("value");
        if (!val_cfg.is_null()) {
            value_ = val_cfg.get_double_value();
        }
        auto draw_cfg = config.get_config("draw_rng");
        if (!draw_cfg.is_null()) {
            draw_rng_ = draw_cfg.get_bool_value();
        }
    }

    void prepare() override
    {
        ++prepare_count_;
    }

    Object generate() override
    {
        ++generate_count_;
        if (draw_rng_ && random_) {
            std::uniform_real_distribution<double> u(0.0, 1.0);
            return value_ + random_->generate(u);
        }
        return value_;
    }

    void consolidate() override
    {
        ++consolidate_count_;
        ++global_consolidate_count_;
    }

    static int global_setup_count() { return global_setup_count_; }
    static void reset_global_consolidate_count() { global_consolidate_count_ = 0; }
    static int global_consolidate_count() { return global_consolidate_count_; }

    bool record(const std::vector<std::any>& params,
                const std::string& /*name*/ = "") override
    {
        if (!params.empty()) {
            value_ = std::any_cast<double>(params.front());
        }
        ++record_count_;
        return true;
    }

    bool record(const std::vector<std::any>& params,
                std::shared_ptr<const adef::Individual> /*parent*/,
                std::shared_ptr<const adef::Individual> /*offspring*/,
                const std::string& name = "") override
    {
        return record(params, name);
    }

    unsigned int number_of_parameters() const override { return 1; }

    int prepare_count() const { return prepare_count_; }
    int generate_count() const { return generate_count_; }
    int consolidate_count() const { return consolidate_count_; }
    int record_count() const { return record_count_; }

private:
    double value_ = 0.0;
    bool draw_rng_ = false;
    int prepare_count_ = 0;
    int generate_count_ = 0;
    int consolidate_count_ = 0;
    int record_count_ = 0;
    inline static int global_setup_count_ = 0;
    inline static int global_consolidate_count_ = 0;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<SpyRealFunction>(*this);
    }
};

// Counting Random wrapper to observe exact number of raw PRNG draws.
class CountingRandom : public adef::Random
{
public:
    explicit CountingRandom(SeedType seed_value) :
        adef::Random(seed_value)
    {
    }

    result_type next() override
    {
        ++draw_count_;
        return adef::Random::next();
    }

    std::size_t draw_count() const noexcept { return draw_count_; }

private:
    std::size_t draw_count_ = 0;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<CountingRandom>(*this);
    }
};

std::string build_repo_json(const std::string& algorithm_name,
                            const std::string& problem_classname,
                            const std::string& f_mechanism_json,
                            const std::string& cr_mechanism_json,
                            unsigned int pop_size = 12,
                            unsigned int max_gen = 25)
{
    std::ostringstream oss;
    oss << R"({
        "classname": "Repository",
        "algorithm_name": ")" << algorithm_name << R"(",
        "Evolution": { "classname": "Evolution", "max_generation": )" << max_gen << R"( },
        "Problem": { "classname": ")" << problem_classname << R"(" },
        "Statistics": { "classname": "Statistics", "item": [] },
        "Parameters": { "classname": "Parameters" },
        "Initializer": { "classname": "Initializer" },
        "Evaluator": { "classname": "Evaluator" },
        "Population": {
            "classname": "Population",
            "population_size": )" << pop_size << R"(,
            "Individual": { "classname": "Individual" }
        },
        "Reproduction": { "classname": "DEReproduction" },
        "EnvironmentalSelection": { "classname": "DEEnvironmentalSelection" },
        "Mutation": {
            "classname": "DEMutation",
            "DEVariantX": { "classname": "DERand" },
            "DEVariantY": { "classname": "DEVariantY", "number_of_difference_vector": 1 },
            "F": )" << f_mechanism_json << R"(
        },
        "Crossover": {
            "classname": "DECrossover",
            "DEVariantZ": { "classname": "DEBinomial" },
            "CR": )" << cr_mechanism_json << R"(
        },
        "Repair": { "classname": "ReflectiveRepair" }
    })";
    return oss.str();
}

struct RunOutcome
{
    double best_fitness = 0.0;
    unsigned int fes = 0;
    std::vector<double> final_fitnesses;
};

RunOutcome run_repo(const std::string& repo_json,
                    const std::string& filename,
                    const adef::PrototypeManager& pm,
                    adef::Random::SeedType seed)
{
    auto cfg = load_json_config(repo_json, filename);
    auto repo = adef::make_and_setup_type<adef::Repository>(cfg, pm);
    auto rng = std::make_shared<adef::Random>(seed);
    repo->init(rng);
    repo->evolution()->evolve(repo);

    RunOutcome out;
    out.best_fitness = repo->statistics()->best_fitness_so_far();
    out.fes = repo->statistics()->number_of_fitness_evaluations();
    for (std::size_t i = 0; i < repo->population()->population_size(); ++i) {
        out.final_fitnesses.push_back(repo->population()->at(i)->fitness());
    }
    return out;
}

bool outcomes_bit_exact(const RunOutcome& lhs, const RunOutcome& rhs)
{
    return lhs.best_fitness == rhs.best_fitness &&
           lhs.fes == rhs.fes &&
           lhs.final_fitnesses == rhs.final_fitnesses;
}

// ============================================================================
// 1. FitnessGuidedFunction & IsadeFFunction / IsadeCrFunction compatibility
// ============================================================================
bool test_fitness_guided_function(const adef::PrototypeManager& pm)
{
    auto min_prob = std::make_shared<ConfigurableKindProblem>(adef::Problem::MIN);
    auto max_prob = std::make_shared<ConfigurableKindProblem>(adef::Problem::MAX);

    auto repos_min = std::make_shared<TestRepository>();
    repos_min->set_problem(min_prob);
    repos_min->set_random(std::make_shared<adef::Random>(101u));

    auto repos_max = std::make_shared<TestRepository>();
    repos_max->set_problem(max_prob);
    repos_max->set_random(std::make_shared<adef::Random>(101u));

    // 1a. Default omitted bounds [0.0, 1.0] match IsadeCrFunction; custom bounds [0.25, 0.75]
    {
        auto default_cfg = load_json_config(R"({
            "classname": "FitnessGuidedFunction",
            "object": { "classname": "RealVariableFunction", "object": 0.8 },
            "best": { "classname": "RealVariableFunction" },
            "average": { "classname": "RealVariableFunction" },
            "current": { "classname": "RealVariableFunction" },
            "tau": { "classname": "RealConstantFunction", "object": 1.0 }
        })", "test_gf_fg_default.json");
        auto fg_default = adef::make_and_setup_type<adef::FitnessGuidedFunction>(default_cfg, pm);
        if (!require(fg_default != nullptr, "FitnessGuidedFunction should be registered")) {
            return false;
        }
        fg_default->init(repos_min);
        // MIN: best=10, avg=50, cur=20 => ratio = (20-10)/(50-10) = 0.25 => 0.0 + 0.8*0.25 = 0.2
        fg_default->record({ 10.0 }, "best");
        fg_default->record({ 50.0 }, "average");
        fg_default->record({ 20.0 }, "current");
        fg_default->prepare();
        if (!require(approx_equal(fg_default->generate(), 0.2),
                     "FitnessGuidedFunction default lower_bound=0.0 expected 0.2")) {
            return false;
        }

        // Custom dynamic bounds [0.25, 0.75]
        auto custom_cfg = load_json_config(R"({
            "classname": "FitnessGuidedFunction",
            "object": { "classname": "RealVariableFunction", "object": 0.65 },
            "best": { "classname": "RealVariableFunction" },
            "average": { "classname": "RealVariableFunction" },
            "current": { "classname": "RealVariableFunction" },
            "tau": { "classname": "RealConstantFunction", "object": 1.0 },
            "lower_bound": { "classname": "RealVariableFunction", "object": 0.25 },
            "upper_bound": { "classname": "RealVariableFunction", "object": 0.75 }
        })", "test_gf_fg_custom.json");
        auto fg_custom = adef::make_and_setup_type<adef::FitnessGuidedFunction>(custom_cfg, pm);
        fg_custom->init(repos_min);
        fg_custom->record({ 10.0 }, "best");
        fg_custom->record({ 50.0 }, "average");
        fg_custom->record({ 20.0 }, "current");
        fg_custom->prepare();
        // 0.25 + (0.65 - 0.25) * 0.25 = 0.35
        if (!require(approx_equal(fg_custom->generate(), 0.35),
                     "FitnessGuidedFunction custom [0.25, 0.75] expected 0.35")) {
            return false;
        }

        // Worse than average => draws within [0.25, 0.75)
        fg_custom->record({ 60.0 }, "current");
        fg_custom->prepare();
        for (int i = 0; i < 30; ++i) {
            const double v = fg_custom->generate();
            if (!require(v >= 0.25 && v < 0.75,
                         "FitnessGuidedFunction worse-than-average draw must lie in [0.25, 0.75)")) {
                return false;
            }
        }

        // Equal bounds [0.4, 0.4] => returns 0.4 deterministically
        fg_custom->record({ 0.4 }, "lower_bound");
        fg_custom->record({ 0.4 }, "upper_bound");
        fg_custom->prepare();
        if (!require(fg_custom->generate() == 0.4,
                     "FitnessGuidedFunction equal bounds must return lower_bound")) {
            return false;
        }

        // A retained object can lie outside the new bounds after they change.
        fg_custom->record({ 30.0 }, "current"); // halfway from best to average
        fg_custom->record({ -1e308 }, "lower_bound");
        fg_custom->record({ 1.0 }, "upper_bound");
        fg_custom->record({ 1e308 }, "object");
        fg_custom->prepare();
        if (!require(fg_custom->generate() == 0.0,
                     "Interpolation across opposite signs must avoid overflowing the difference")) {
            return false;
        }

        // Invalid bounds: inverted, NaN, Inf, overflowing span
        const std::vector<std::pair<double, double>> bad_bounds = {
            { 0.8, 0.2 },
            { std::numeric_limits<double>::quiet_NaN(), 1.0 },
            { 0.0, std::numeric_limits<double>::infinity() },
            { -1e308, 1e308 }
        };
        for (const auto& bp : bad_bounds) {
            fg_custom->record({ bp.first }, "lower_bound");
            fg_custom->record({ bp.second }, "upper_bound");
            fg_custom->prepare();
            if (!require_throws<std::invalid_argument>(
                    [&]() { (void)fg_custom->generate(); },
                    "FitnessGuidedFunction invalid bounds must throw std::invalid_argument")) {
                return false;
            }
        }

        // Invalid bounds must fail fast unconditionally BEFORE consuming RNG,
        // even when tau == 0.0 (branch 3) or current is better than average (branch 1).
        auto fg_upfront_cfg = load_json_config(R"({
            "classname": "FitnessGuidedFunction",
            "object": { "classname": "RealVariableFunction", "object": 0.5 },
            "best": { "classname": "RealVariableFunction" },
            "average": { "classname": "RealVariableFunction" },
            "current": { "classname": "RealVariableFunction" },
            "tau": { "classname": "RealVariableFunction", "object": 0.0 },
            "lower_bound": { "classname": "RealVariableFunction", "object": 2.0 }
        })", "test_gf_fg_upfront.json");
        auto fg_upfront = adef::make_and_setup_type<adef::FitnessGuidedFunction>(fg_upfront_cfg, pm);
        auto counting_rng = std::make_shared<CountingRandom>(88u);
        auto repos_counting = std::make_shared<TestRepository>();
        repos_counting->set_problem(min_prob);
        repos_counting->set_random(counting_rng);
        fg_upfront->init(repos_counting);
        fg_upfront->record({ 10.0 }, "best");
        fg_upfront->record({ 50.0 }, "average");
        fg_upfront->record({ 20.0 }, "current");
        fg_upfront->prepare();
        // Branch 3 (tau == 0.0) with lower_bound=2.0 > default upper_bound=1.0
        if (!require_throws<std::invalid_argument>(
                [&]() { (void)fg_upfront->generate(); },
                "FitnessGuidedFunction inverted bounds must fail fast even when tau=0.0") ||
            !require(counting_rng->draw_count() == 0,
                     "FitnessGuidedFunction upfront bounds check must not consume RNG")) {
            return false;
        }
        // Branch 1 (tau == 1.0, current better than average) with inverted bounds
        fg_upfront->record({ 1.0 }, "tau");
        fg_upfront->prepare();
        if (!require_throws<std::invalid_argument>(
                [&]() { (void)fg_upfront->generate(); },
                "FitnessGuidedFunction inverted bounds must fail fast on branch 1") ||
            !require(counting_rng->draw_count() == 0,
                     "FitnessGuidedFunction branch 1 upfront bounds check must not consume RNG")) {
            return false;
        }

        // Repeated setup() dropping optional bounds resets to defaults [0.0, 1.0]
        fg_custom->setup(default_cfg, pm);
        fg_custom->init(repos_min);
        fg_custom->record({ 10.0 }, "best");
        fg_custom->record({ 50.0 }, "average");
        fg_custom->record({ 20.0 }, "current");
        fg_custom->prepare();
        if (!require(approx_equal(fg_custom->generate(), 0.2),
                     "Repeated FitnessGuidedFunction::setup dropping bounds must reset defaults")) {
            return false;
        }
    }

    // 1b. Exact MIN/MAX negation duality & degenerate inputs
    {
        auto make_fg = [&](const std::string& filename) {
            auto cfg = load_json_config(R"({
                "classname": "FitnessGuidedFunction",
                "object": { "classname": "RealVariableFunction", "object": 0.9 },
                "best": { "classname": "RealVariableFunction" },
                "average": { "classname": "RealVariableFunction" },
                "current": { "classname": "RealVariableFunction" },
                "tau": { "classname": "RealConstantFunction", "object": 0.5 },
                "lower_bound": { "classname": "RealConstantFunction", "object": 0.1 },
                "upper_bound": { "classname": "RealConstantFunction", "object": 1.0 }
            })", filename);
            return adef::make_and_setup_type<adef::FitnessGuidedFunction>(cfg, pm);
        };
        auto fg_min = make_fg("test_gf_fg_dual_min.json");
        auto fg_max = make_fg("test_gf_fg_dual_max.json");

        auto r_min = std::make_shared<TestRepository>();
        r_min->set_problem(min_prob);
        r_min->set_random(std::make_shared<adef::Random>(777u));
        auto r_max = std::make_shared<TestRepository>();
        r_max->set_problem(max_prob);
        r_max->set_random(std::make_shared<adef::Random>(777u));
        fg_min->init(r_min);
        fg_max->init(r_max);

        for (double cur_min : { -100.0, -90.0, -60.0, -30.0 }) {
            fg_min->record({ -100.0 }, "best");
            fg_min->record({ -60.0 }, "average");
            fg_min->record({ cur_min }, "current");
            fg_min->prepare();

            fg_max->record({ 100.0 }, "best");
            fg_max->record({ 60.0 }, "average");
            fg_max->record({ -cur_min }, "current");
            fg_max->prepare();

            for (int k = 0; k < 20; ++k) {
                if (!require(fg_min->generate() == fg_max->generate(),
                             "FitnessGuidedFunction MIN/MAX negation duality must be bit-exact")) {
                    return false;
                }
            }
        }

        // Overflow-safe half-scaling & infinite fitness safety
        fg_max->record({ 1.0 }, "tau"); // ConstantFunction ignores record; test via new instance
        auto fg_inf_cfg = load_json_config(R"({
            "classname": "FitnessGuidedFunction",
            "object": { "classname": "RealVariableFunction", "object": 0.9 },
            "best": { "classname": "RealVariableFunction" },
            "average": { "classname": "RealVariableFunction" },
            "current": { "classname": "RealVariableFunction" },
            "tau": { "classname": "RealConstantFunction", "object": 1.0 },
            "lower_bound": { "classname": "RealConstantFunction", "object": 0.1 },
            "upper_bound": { "classname": "RealConstantFunction", "object": 1.0 }
        })", "test_gf_fg_inf.json");
        auto fg_inf = adef::make_and_setup_type<adef::FitnessGuidedFunction>(fg_inf_cfg, pm);
        fg_inf->init(r_max);
        fg_inf->record({ 1e308 }, "best");
        fg_inf->record({ -1e308 }, "average");
        fg_inf->record({ 0.5e308 }, "current");
        fg_inf->prepare();
        if (!require(approx_equal(fg_inf->generate(), 0.3),
                     "FitnessGuidedFunction overflow-safe half-scaling expected 0.3")) {
            return false;
        }
        fg_inf->record({ std::numeric_limits<double>::infinity() }, "best");
        fg_inf->record({ 0.0 }, "average");
        fg_inf->record({ 1.0 }, "current");
        fg_inf->prepare();
        if (!require(std::isfinite(fg_inf->generate()),
                     "FitnessGuidedFunction must stay finite on infinite fitness")) {
            return false;
        }
    }

    // 1c. Validation & state preservation + clone isolation
    {
        auto valid_cfg = load_json_config(R"({
            "classname": "FitnessGuidedFunction",
            "object": { "classname": "RealVariableFunction", "object": 0.9 },
            "min": { "classname": "RealVariableFunction" },
            "average": { "classname": "RealVariableFunction" },
            "current": { "classname": "RealVariableFunction" },
            "tau": { "classname": "RealConstantFunction", "object": 1.0 },
            "lower_bound": { "classname": "RealConstantFunction", "object": 0.1 }
        })", "test_gf_fg_valid.json");
        auto fg = adef::make_and_setup_type<adef::FitnessGuidedFunction>(valid_cfg, pm);
        fg->init(repos_min);
        fg->record({ 10.0 }, "min");
        fg->record({ 50.0 }, "average");
        fg->record({ 20.0 }, "current");
        fg->prepare();

        // Wrong direction in init()
        if (!require_throws<std::invalid_argument>(
                [&]() { fg->init(repos_max); },
                "FitnessGuidedFunction(min) on MAX must throw std::invalid_argument") ||
            !require_throws<std::invalid_argument>(
                [&]() { fg->init(nullptr); },
                "FitnessGuidedFunction::init(nullptr) must throw std::invalid_argument")) {
            return false;
        }

        // Bad optional bound type (bare number or integer function) must preserve prior state
        const std::vector<std::string> bad_cfgs = {
            R"({
                "classname": "FitnessGuidedFunction",
                "object": { "classname": "RealVariableFunction", "object": 0.5 },
                "best": { "classname": "RealVariableFunction" },
                "average": { "classname": "RealVariableFunction" },
                "current": { "classname": "RealVariableFunction" },
                "tau": { "classname": "RealConstantFunction", "object": 0.1 },
                "lower_bound": 0.1
            })",
            R"({
                "classname": "FitnessGuidedFunction",
                "object": { "classname": "RealVariableFunction", "object": 0.5 },
                "best": { "classname": "RealVariableFunction" },
                "average": { "classname": "RealVariableFunction" },
                "current": { "classname": "RealVariableFunction" },
                "tau": { "classname": "RealConstantFunction", "object": 0.1 },
                "upper_bound": { "classname": "IntegerConstantFunction", "object": 1 }
            })"
        };
        for (std::size_t i = 0; i < bad_cfgs.size(); ++i) {
            auto bad_cfg = load_json_config(bad_cfgs[i], "test_gf_fg_bad_" + std::to_string(i) + ".json");
            if (!require_throws<std::invalid_argument>(
                    [&]() { fg->setup(bad_cfg, pm); },
                    "FitnessGuidedFunction invalid optional bound must throw std::invalid_argument")) {
                return false;
            }
            fg->prepare();
            if (!require(approx_equal(fg->generate(), 0.3),
                         "Failed FitnessGuidedFunction::setup must preserve prior state")) {
                return false;
            }
        }

        // Clone deep-copy isolation
        auto cloned = fg->clone();
        cloned->init(repos_min);
        cloned->record({ 0.5 }, "object");
        cloned->prepare();
        fg->prepare();
        if (!require(approx_equal(fg->generate(), 0.3) && approx_equal(cloned->generate(), 0.2),
                     "FitnessGuidedFunction::clone must isolate child states")) {
            return false;
        }
    }

    // 1d. End-to-end bit-exact equivalence between FitnessGuidedFunction and IsadeF/CrFunction
    {
        auto make_isade_f_cm = [](const std::string& fn_json) {
            return R"({
                "classname": "RealControlMechanism",
                "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
                "ControlParameter": { "classname": "RealMultipleControlParameter", "number_of_objects": 12 },
                "ControlFunction": {
                    "classname": "MultipleControlFunction",
                    "number_of_functions": 12,
                    "Function": )" + fn_json + R"(
                },
                "ControlSelection": { "classname": "RealBetterOffspringControlSelection" },
                "ControlUpdate": [
                    { "classname": "MinFitnessControlUpdate" },
                    { "classname": "AverageFitnessControlUpdate" },
                    { "classname": "CurrentFitnessControlUpdate" }
                ]
            })";
        };
        auto legacy_f = make_isade_f_cm(R"({
            "classname": "IsadeFFunction",
            "object": { "classname": "RealVariableFunction", "object": 0.5 },
            "min": { "classname": "RealVariableFunction" },
            "average": { "classname": "RealVariableFunction" },
            "current": { "classname": "RealVariableFunction" },
            "tau": { "classname": "RealConstantFunction", "object": 0.1 }
        })");
        auto legacy_cr = make_isade_f_cm(R"({
            "classname": "IsadeCrFunction",
            "object": { "classname": "RealVariableFunction", "object": 0.9 },
            "min": { "classname": "RealVariableFunction" },
            "average": { "classname": "RealVariableFunction" },
            "current": { "classname": "RealVariableFunction" },
            "tau": { "classname": "RealConstantFunction", "object": 0.1 }
        })");
        auto gen_f = make_isade_f_cm(R"({
            "classname": "FitnessGuidedFunction",
            "object": { "classname": "RealVariableFunction", "object": 0.5 },
            "min": { "classname": "RealVariableFunction" },
            "average": { "classname": "RealVariableFunction" },
            "current": { "classname": "RealVariableFunction" },
            "tau": { "classname": "RealConstantFunction", "object": 0.1 },
            "lower_bound": { "classname": "RealConstantFunction", "object": 0.1 },
            "upper_bound": { "classname": "RealConstantFunction", "object": 1.0 }
        })");
        auto gen_cr = make_isade_f_cm(R"({
            "classname": "FitnessGuidedFunction",
            "object": { "classname": "RealVariableFunction", "object": 0.9 },
            "min": { "classname": "RealVariableFunction" },
            "average": { "classname": "RealVariableFunction" },
            "current": { "classname": "RealVariableFunction" },
            "tau": { "classname": "RealConstantFunction", "object": 0.1 }
        })");

        const auto out_legacy = run_repo(
            build_repo_json("ISADE_legacy", "Sphere", legacy_f, legacy_cr),
            "test_gf_isade_legacy.json", pm, 2026u);
        const auto out_gen = run_repo(
            build_repo_json("ISADE_gen", "Sphere", gen_f, gen_cr),
            "test_gf_isade_gen.json", pm, 2026u);
        if (!require(outcomes_bit_exact(out_legacy, out_gen),
                     "FitnessGuidedFunction must be bit-exact equivalent to IsadeF/CrFunction")) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// 2. ProbabilisticSwitchFunction<T> & JdeFFunction / JdeCrFunction compatibility
// ============================================================================
bool test_switch_stochastic_parameters(const adef::PrototypeManager& pm)
{
    auto cfg = load_json_config(R"({
        "classname": "RealProbabilisticSwitchFunction",
        "object": {
            "classname": "RealUniformDisFunction",
            "lower_bound": { "classname": "RealConstantFunction", "object": 0.0 },
            "upper_bound": { "classname": "RealConstantFunction", "object": 1.0 }
        },
        "candidate": {
            "classname": "RealNormalDisFunction",
            "mean": {
                "classname": "RealUniformDisFunction",
                "lower_bound": { "classname": "RealConstantFunction", "object": 0.0 },
                "upper_bound": { "classname": "RealConstantFunction", "object": 1.0 }
            },
            "stddev": { "classname": "RealConstantFunction", "object": 0.0 }
        },
        "probability": { "classname": "RealVariableFunction" }
    })", "test_gf_ps_nested_rng.json");
    auto ps = adef::make_and_setup_type<adef::RealProbabilisticSwitchFunction>(cfg, pm);
    auto repos = std::make_shared<TestRepository>();
    repos->set_random(std::make_shared<adef::Random>(42u));
    ps->init(repos);

    adef::Random reference(42u);
    std::uniform_real_distribution<double> uniform;
    for (double p : { 0.0, 1.0, 0.5, 1.0 }) {
        ps->record({ p }, "probability");
        ps->prepare();
        bool sampled_mean = false;
        double mean = 0.0;
        for (int i = 0; i < 10; ++i) {
            const bool candidate = reference.generate(uniform) < p;
            if (candidate && !sampled_mean) {
                mean = reference.generate(uniform);
                sampled_mean = true;
            }
            const double expected = candidate ? mean : reference.generate(uniform);
            if (!require(ps->generate() == expected,
                         "Only the first selection per cycle may sample the candidate mean")) {
                return false;
            }
        }
    }
    return true;
}

bool test_switch_generation_window(const adef::PrototypeManager& pm)
{
    auto cfg = load_json_config(R"({
        "classname": "RealLearningPeriodFunction",
        "learning_period": 2, "mode": "sliding_window",
        "object": {
            "classname": "RealProbabilisticSwitchFunction",
            "object": { "classname": "RealMedianFunction", "initial_value": 0, "storage_size": 5 },
            "candidate": { "classname": "RealMedianFunction", "initial_value": 0, "storage_size": 5 },
            "probability": { "classname": "RealMedianFunction", "initial_value": 0, "storage_size": 5 }
        }
    })", "test_gf_ps_window.json");
    auto lp = adef::make_and_setup_type<adef::RealLearningPeriodFunction>(cfg, pm);
    auto repos = std::make_shared<TestRepository>();
    repos->set_random(std::make_shared<adef::Random>(42u));
    lp->init(repos);
    auto ps = lp->get_function("object");
    for (int generation = 1; generation <= 3; ++generation) {
        const double value = generation;
        lp->record({ value }, "object");
        ps->record({ 10 * value }, "candidate");
        ps->record({ -value }, "probability");
        lp->record({ generation }, "generation");
        lp->consolidate();
    }
    lp->prepare();
    if (!require(lp->generate() == 2.5 &&
                     ps->get_function("candidate")->generate() == 25.0 &&
                     ps->get_function("probability")->generate() == -2.5,
                 "All switch children must retain the trailing two generations")) {
        return false;
    }
    ps->reset_generation_window();
    ps->record({ 9.0 }, "object");
    ps->consolidate();
    if (!require(ps->get_function("object")->generate() == 9.0,
                 "Resetting the switch window must clear retained child samples")) {
        return false;
    }

    auto rolling = load_json_config(R"({
        "learning_period": 2, "mode": "sliding_window",
        "object": {
            "classname": "RealProbabilisticSwitchFunction",
            "object": { "classname": "RealConstantFunction", "object": 1.0 },
            "candidate": { "classname": "RealMedianFunction", "initial_value": 0,
                           "storage_size": 5, "memory_retention": "rolling" },
            "probability": { "classname": "RealConstantFunction", "object": 0.0 }
        }
    })", "test_gf_ps_rolling.json");
    return require_throws<std::invalid_argument>(
        [&]() { lp->setup(rolling, pm); }, "Sliding windows must reject even unselected rolling children");
}

class SequenceRealFunction : public adef::RealFunction
{
public:
    explicit SequenceRealFunction(std::vector<double> values) :
        values_(std::move(values))
    {
    }

    void setup(const adef::Configuration& /*config*/,
               const adef::PrototypeManager& /*pm*/) override
    {
    }

    Object generate() override
    {
        if (values_.empty()) {
            return 0.0;
        }
        const double val = values_[cursor_ % values_.size()];
        ++cursor_;
        return val;
    }

    bool record(const std::vector<std::any>& /*params*/,
                const std::string& /*name*/ = "") override
    {
        return true;
    }

    bool record(const std::vector<std::any>& /*params*/,
                std::shared_ptr<const adef::Individual> /*parent*/,
                std::shared_ptr<const adef::Individual> /*offspring*/,
                const std::string& /*name*/ = "") override
    {
        return true;
    }

    unsigned int number_of_parameters() const override
    {
        return 0;
    }

private:
    std::vector<double> values_;
    std::size_t cursor_ = 0;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<SequenceRealFunction>(*this);
    }
};

bool test_composite_generation_window_and_nested_lp(adef::PrototypeManager pm)
{
    auto repos = std::make_shared<TestRepository>();
    repos->set_random(std::make_shared<adef::Random>(42u));

    // 2A. Recursive generation-window propagation and rolling-conflict detection across
    //     LP -> Switch -> Median, LP -> Switch -> Normal -> Median, and LP -> Normal -> Median.
    auto make_window_config = [](const std::string& variant, const std::string& retention_clause) {
        const std::string median_json =
            R"({ "classname": "RealMedianFunction", "initial_value": 0.0, "storage_size": 5)" +
            retention_clause + " }";
        if (variant == "switch_median") {
            return R"({
                "classname": "RealLearningPeriodFunction",
                "learning_period": 2,
                "mode": "sliding_window",
                "object": {
                    "classname": "RealProbabilisticSwitchFunction",
                    "object": { "classname": "RealConstantFunction", "object": 1.0 },
                    "candidate": )" + median_json + R"(,
                    "probability": { "classname": "RealConstantFunction", "object": 1.0 }
                }
            })";
        }
        if (variant == "switch_normal_median") {
            return R"({
                "classname": "RealLearningPeriodFunction",
                "learning_period": 2,
                "mode": "sliding_window",
                "object": {
                    "classname": "RealProbabilisticSwitchFunction",
                    "object": { "classname": "RealConstantFunction", "object": 1.0 },
                    "candidate": {
                        "classname": "RealNormalDisFunction",
                        "mean": )" + median_json + R"(,
                        "stddev": { "classname": "RealConstantFunction", "object": 0.0 }
                    },
                    "probability": { "classname": "RealConstantFunction", "object": 1.0 }
                }
            })";
        }
        return R"({
            "classname": "RealLearningPeriodFunction",
            "learning_period": 2,
            "mode": "sliding_window",
            "object": {
                "classname": "RealNormalDisFunction",
                "mean": )" + median_json + R"(,
                "stddev": { "classname": "RealConstantFunction", "object": 0.0 }
            }
        })";
    };

    for (const std::string& variant :
         { std::string("switch_median"),
           std::string("switch_normal_median"),
           std::string("normal_median") }) {
        auto cfg = load_json_config(
            make_window_config(variant, ""),
            "test_gf_win_" + variant + ".json");
        auto lp = adef::make_and_setup_type<adef::RealLearningPeriodFunction>(cfg, pm);
        lp->init(repos);

        adef::Function<double>::FunctionPtr median_leaf;
        if (variant == "switch_median") {
            median_leaf = lp->get_function("object")->get_function("candidate");
        }
        else if (variant == "switch_normal_median") {
            median_leaf = lp->get_function("object")
                              ->get_function("candidate")
                              ->get_function("mean");
        }
        else {
            median_leaf = lp->get_function("object")->get_function("mean");
        }

        const std::vector<double> inputs = { 10.0, 20.0, 30.0 };
        const std::vector<double> expected_outputs = { 0.0, 15.0, 25.0 };
        for (int gen = 1; gen <= 3; ++gen) {
            median_leaf->record({ inputs[static_cast<std::size_t>(gen - 1)] });
            lp->record({ gen }, "generation");
            lp->consolidate();
            lp->prepare();
            const double out = lp->generate();
            if (!require(approx_equal(out, expected_outputs[static_cast<std::size_t>(gen - 1)]),
                         variant + " gen " + std::to_string(gen) + " expected " +
                             std::to_string(expected_outputs[static_cast<std::size_t>(gen - 1)]) +
                             ", got " + std::to_string(out))) {
                return false;
            }
        }

        // Resetting generation window on intermediate composite clears leaf windowed storage.
        lp->get_function("object")->reset_generation_window();
        median_leaf->record({ 99.0 });
        lp->get_function("object")->consolidate();
        lp->prepare();
        if (!require(approx_equal(lp->generate(), 99.0),
                     variant + " reset_generation_window must propagate through composite")) {
            return false;
        }

        // Rolling retention anywhere in the wrapped subtree must be rejected in sliding_window mode.
        auto rolling_cfg = load_json_config(
            make_window_config(variant, R"(, "memory_retention": "rolling")"),
            "test_gf_win_roll_" + variant + ".json");
        if (!require_throws<std::invalid_argument>(
                [&]() {
                    (void)adef::make_and_setup_type<adef::RealLearningPeriodFunction>(
                        rolling_cfg, pm);
                },
                variant + " with rolling leaf must throw std::invalid_argument")) {
            return false;
        }
    }

    // Fixed-period outer LP wrapping Normal -> rolling Median remains valid.
    {
        auto fixed_rolling_cfg = load_json_config(R"({
            "classname": "RealLearningPeriodFunction",
            "learning_period": 2,
            "mode": "fixed_period",
            "object": {
                "classname": "RealNormalDisFunction",
                "mean": {
                    "classname": "RealMedianFunction",
                    "initial_value": 0.0,
                    "storage_size": 5,
                    "memory_retention": "rolling"
                },
                "stddev": { "classname": "RealConstantFunction", "object": 0.0 }
            }
        })", "test_gf_fixed_norm_rolling.json");
        auto fixed_lp = adef::make_and_setup_type<adef::RealLearningPeriodFunction>(
            fixed_rolling_cfg, pm);
        fixed_lp->init(repos);
        fixed_lp->prepare();
        if (!require(approx_equal(fixed_lp->generate(), 0.0),
                     "Fixed-period LP wrapping composite rolling Median must succeed")) {
            return false;
        }
    }

    // 2B. Reject nested LearningPeriodFunction sharing the same consolidate() chain
    //     (direct or across intermediate composites, fixed_period or sliding_window, and cross-type),
    //     while preserving prior valid state on failed repeated setup().
    {
        auto valid_lp_cfg = load_json_config(R"({
            "classname": "RealLearningPeriodFunction",
            "learning_period": 3,
            "mode": "sliding_window",
            "object": {
                "classname": "RealMedianFunction",
                "initial_value": 4.25,
                "storage_size": 4
            }
        })", "test_gf_nested_lp_base.json");
        auto lp = adef::make_and_setup_type<adef::RealLearningPeriodFunction>(valid_lp_cfg, pm);

        const std::vector<std::string> nested_real_configs = {
            // Direct fixed -> fixed
            R"({
                "classname": "RealLearningPeriodFunction",
                "learning_period": 2,
                "mode": "fixed_period",
                "object": {
                    "classname": "RealLearningPeriodFunction",
                    "learning_period": 3,
                    "mode": "fixed_period",
                    "object": { "classname": "RealMedianFunction", "initial_value": 0.0, "storage_size": 5 }
                }
            })",
            // Direct fixed -> sliding
            R"({
                "classname": "RealLearningPeriodFunction",
                "learning_period": 2,
                "mode": "fixed_period",
                "object": {
                    "classname": "RealLearningPeriodFunction",
                    "learning_period": 3,
                    "mode": "sliding_window",
                    "object": { "classname": "RealMedianFunction", "initial_value": 0.0, "storage_size": 5 }
                }
            })",
            // Direct sliding -> fixed
            R"({
                "classname": "RealLearningPeriodFunction",
                "learning_period": 3,
                "mode": "sliding_window",
                "object": {
                    "classname": "RealLearningPeriodFunction",
                    "learning_period": 2,
                    "mode": "fixed_period",
                    "object": { "classname": "RealMedianFunction", "initial_value": 0.0, "storage_size": 5 }
                }
            })",
            // Direct sliding -> sliding
            R"({
                "classname": "RealLearningPeriodFunction",
                "learning_period": 3,
                "mode": "sliding_window",
                "object": {
                    "classname": "RealLearningPeriodFunction",
                    "learning_period": 2,
                    "mode": "sliding_window",
                    "object": { "classname": "RealMedianFunction", "initial_value": 0.0, "storage_size": 5 }
                }
            })",
            // Across NormalDisFunction
            R"({
                "classname": "RealLearningPeriodFunction",
                "learning_period": 2,
                "mode": "fixed_period",
                "object": {
                    "classname": "RealNormalDisFunction",
                    "mean": {
                        "classname": "RealLearningPeriodFunction",
                        "learning_period": 2,
                        "mode": "sliding_window",
                        "object": { "classname": "RealMedianFunction", "initial_value": 0.0, "storage_size": 5 }
                    },
                    "stddev": { "classname": "RealConstantFunction", "object": 0.0 }
                }
            })",
            // Across ProbabilisticSwitchFunction
            R"({
                "classname": "RealLearningPeriodFunction",
                "learning_period": 2,
                "mode": "sliding_window",
                "object": {
                    "classname": "RealProbabilisticSwitchFunction",
                    "object": { "classname": "RealConstantFunction", "object": 1.0 },
                    "candidate": {
                        "classname": "RealLearningPeriodFunction",
                        "learning_period": 2,
                        "mode": "fixed_period",
                        "object": { "classname": "RealMedianFunction", "initial_value": 0.0, "storage_size": 5 }
                    },
                    "probability": { "classname": "RealConstantFunction", "object": 0.5 }
                }
            })"
        };

        for (std::size_t idx = 0; idx < nested_real_configs.size(); ++idx) {
            auto bad_cfg = load_json_config(
                nested_real_configs[idx],
                "test_gf_nested_lp_bad_" + std::to_string(idx) + ".json");
            if (!require_throws<std::invalid_argument>(
                    [&]() { lp->setup(bad_cfg, pm); },
                    "Nested LearningPeriodFunction case #" + std::to_string(idx) +
                        " must throw std::invalid_argument")) {
                return false;
            }
            if (!require(lp->learning_period() == 3u &&
                             lp->mode() == adef::LearningPeriodMode::SlidingWindow &&
                             approx_equal(lp->generate(), 4.25),
                         "Failed nested LearningPeriodFunction::setup must preserve prior state")) {
                return false;
            }
        }

        // Cross-type nesting: IntegerLearningPeriodFunction -> IntegerProbabilisticSwitchFunction
        // whose real-valued "probability" child is a RealLearningPeriodFunction.
        auto cross_type_cfg = load_json_config(R"({
            "classname": "IntegerLearningPeriodFunction",
            "learning_period": 2,
            "mode": "fixed_period",
            "object": {
                "classname": "IntegerProbabilisticSwitchFunction",
                "object": { "classname": "IntegerConstantFunction", "object": 1 },
                "candidate": { "classname": "IntegerConstantFunction", "object": 2 },
                "probability": {
                    "classname": "RealLearningPeriodFunction",
                    "learning_period": 2,
                    "mode": "sliding_window",
                    "object": { "classname": "RealMedianFunction", "initial_value": 0.5, "storage_size": 5 }
                }
            }
        })", "test_gf_nested_lp_crosstype.json");
        if (!require_throws<std::invalid_argument>(
                [&]() {
                    (void)adef::make_and_setup_type<adef::IntegerLearningPeriodFunction>(
                        cross_type_cfg, pm);
                },
                "Cross-type nested LearningPeriodFunction on probability branch must throw")) {
            return false;
        }

        // Programmatic guard on set_generation_window_mode(true), including atomic rollback
        // across earlier sibling children when a later sibling contains LearningPeriodFunction.
        if (!require_throws<std::invalid_argument>(
                [&]() { lp->set_generation_window_mode(true); },
                "LearningPeriodFunction::set_generation_window_mode(true) must throw")) {
            return false;
        }

        auto mixed_switch_cfg = load_json_config(R"({
            "classname": "RealProbabilisticSwitchFunction",
            "object": {
                "classname": "RealMedianFunction",
                "initial_value": 0.0,
                "storage_size": 5
            },
            "candidate": {
                "classname": "RealLearningPeriodFunction",
                "learning_period": 2,
                "mode": "fixed_period",
                "object": {
                    "classname": "RealMedianFunction",
                    "initial_value": 0.0,
                    "storage_size": 5
                }
            },
            "probability": { "classname": "RealConstantFunction", "object": 0.0 }
        })", "test_gf_mixed_switch_atomicity.json");
        auto mixed_switch = adef::make_and_setup_type<adef::RealProbabilisticSwitchFunction>(
            mixed_switch_cfg, pm);
        auto first_median = mixed_switch->get_function("object");
        first_median->record({ 10.0 });
        if (!require_throws<std::invalid_argument>(
                [&]() { mixed_switch->set_generation_window_mode(true); },
                "Composite set_generation_window_mode(true) with nested LP sibling must throw")) {
            return false;
        }
        // First sibling must remain in non-window reset mode (retaining its buffered 10.0 sample
        // for the current batch and resetting cleanly afterward).
        first_median->consolidate();
        if (!require(approx_equal(first_median->generate(), 10.0),
                     "Failed set_generation_window_mode(true) must not wipe first sibling's buffer")) {
            return false;
        }
        first_median->record({ 30.0 });
        first_median->consolidate();
        if (!require(approx_equal(first_median->generate(), 30.0),
                     "Failed set_generation_window_mode(true) must leave first sibling in reset mode")) {
            return false;
        }

        // Direct in-place consolidate-chain inspection is noexcept and handles non-nested
        // composite children (e.g., NormalDisFunction with mean/stddev) and nested trees cleanly.
        static_assert(
            noexcept(std::declval<const adef::BaseFunction&>()
                         .contains_learning_period_in_consolidate_chain()),
            "BaseFunction::contains_learning_period_in_consolidate_chain must be noexcept");
        auto lp_norm_cfg = load_json_config(R"({
            "classname": "RealLearningPeriodFunction",
            "learning_period": 2,
            "mode": "fixed_period",
            "object": {
                "classname": "RealNormalDisFunction",
                "mean": { "classname": "RealConstantFunction", "object": 0.0 },
                "stddev": { "classname": "RealConstantFunction", "object": 1.0 }
            }
        })", "test_gf_lp_normal_ok.json");
        auto lp_norm = adef::make_and_setup_type<adef::RealLearningPeriodFunction>(
            lp_norm_cfg, pm);
        auto inner_norm = lp_norm->get_function("object");
        if (!require(inner_norm != nullptr &&
                         !inner_norm->contains_learning_period_in_consolidate_chain() &&
                         lp_norm->contains_learning_period_in_consolidate_chain() &&
                         mixed_switch->contains_learning_period_in_consolidate_chain(),
                     "contains_learning_period_in_consolidate_chain must accurately classify subtrees")) {
            return false;
        }
    }

    // 2C. Independently consolidated controlled-object candidates (roulette wheel & random selection)
    //     remain permitted and advance their own sliding windows accurately under IndirectControlMechanism.
    {
        auto rs_lp_cfg = load_json_config(R"({
            "classname": "RealControlLearningPeriodFunction",
            "learning_period": 1,
            "object": {
                "classname": "RealControlRandomSelectionFunction",
                "object": [
                    {
                        "classname": "RealLearningPeriodFunction",
                        "learning_period": 2,
                        "mode": "sliding_window",
                        "object": { "classname": "RealMedianFunction", "initial_value": 0.0, "storage_size": 6 }
                    }
                ]
            }
        })", "test_gf_rs_candidate_lp.json");
        auto rs_lp = adef::make_and_setup_type<adef::RealControlLearningPeriodFunction>(
            rs_lp_cfg, pm);
        if (!require(rs_lp != nullptr,
                     "RandomSelectionFunction candidate with LearningPeriodFunction must remain allowed")) {
            return false;
        }

        pm.register_type("ToggleProbFunction",
                         std::make_shared<SequenceRealFunction>(std::vector<double>{ 0.0, 1.0 }));
        pm.register_type("SampleFeedFunction",
                         std::make_shared<SequenceRealFunction>(
                             std::vector<double>{ 10.0, 20.0, 30.0, 40.0 }));

        auto icm_cfg = load_json_config(R"({
            "classname": "RealIndirectControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 200.0 },
            "ControlParameter": { "classname": "RealMultipleControlParameter", "number_of_objects": 2 },
            "ControlSelection": { "classname": "RealBetterOffspringControlSelection" },
            "ControlUpdate": [ { "classname": "GenerationControlUpdate" } ],
            "ControlMechanism": {
                "classname": "RealControlControlMechanism",
                "ControlRange": { "classname": "RealControlControlRange" },
                "ControlParameter": { "classname": "RealControlMultipleControlParameter", "number_of_objects": 2 },
                "ControlFunction": {
                    "classname": "SingleControlFunction",
                    "Function": {
                        "classname": "RealControlLearningPeriodFunction",
                        "learning_period": 1,
                        "object": {
                            "classname": "RealControlRouletteWheelSelectionFunction",
                            "scoring_function": { "classname": "SuccessScoringFunction" },
                            "score_size": 10,
                            "object": [
                                {
                                    "classname": "RealLearningPeriodFunction",
                                    "learning_period": 2,
                                    "mode": "sliding_window",
                                    "object": {
                                        "classname": "RealProbabilisticSwitchFunction",
                                        "object": {
                                            "classname": "RealMedianFunction",
                                            "initial_value": 0.0,
                                            "storage_size": 6
                                        },
                                        "candidate": { "classname": "SampleFeedFunction" },
                                        "probability": { "classname": "ToggleProbFunction" }
                                    }
                                }
                            ]
                        }
                    }
                },
                "ControlSelection": { "classname": "RealControlAllOffspringControlSelection" },
                "ControlUpdate": [ { "classname": "GenerationControlUpdate" } ]
            }
        })", "test_gf_icm_candidate_lp.json");
        auto icm = adef::make_and_setup_type<adef::RealIndirectControlMechanism>(icm_cfg, pm);

        auto pop_cfg = load_json_config(
            R"({"classname":"Population","population_size":2,"Individual":{"classname":"Individual"}})",
            "test_gf_icm_pop.json");
        auto pop = adef::make_and_setup_type<adef::Population>(pop_cfg, pm);
        auto off = adef::make_and_setup_type<adef::Population>(pop_cfg, pm);
        // Individual 0 loses (reads current median without recording), individual 1 wins (records sample).
        pop->at(0)->set_fitness_value(10.0);
        off->at(0)->set_fitness_value(20.0);
        pop->at(1)->set_fitness_value(10.0);
        off->at(1)->set_fitness_value(5.0);

        auto icm_repos = std::make_shared<TestRepository>();
        icm_repos->set_random(std::make_shared<adef::Random>(123u));
        icm_repos->set_population(pop);
        icm_repos->set_offspring(off);
        icm->init(icm_repos);

        const std::vector<double> samples = { 10.0, 20.0, 30.0, 40.0 };
        const std::vector<double> expected_after_gen = { 0.0, 15.0, 25.0, 35.0 };
        for (unsigned int gen = 1; gen <= 4; ++gen) {
            icm_repos->parameters()->store("generation", gen);
            icm->prepare_generation(icm_repos);

            // Individual 0: ToggleProbFunction yields 0.0 -> reads Median ("object" branch)
            icm_repos->parameters()->store("target_index", std::size_t{ 0 });
            icm->prepare_individual(icm_repos);
            const double before_val = icm->generate(icm_repos);
            const double expected_before = (gen == 1) ? 0.0 : expected_after_gen[gen - 2];
            if (!require(approx_equal(before_val, expected_before),
                         "Roulette candidate LP(2, sliding_window) pre-consolidate gen " +
                             std::to_string(gen) + " expected " + std::to_string(expected_before) +
                             ", got " + std::to_string(before_val))) {
                return false;
            }
            icm->select(icm_repos);

            // Individual 1: ToggleProbFunction yields 1.0 -> draws SampleFeedFunction and records into Median
            icm_repos->parameters()->store("target_index", std::size_t{ 1 });
            icm->prepare_individual(icm_repos);
            const double fed_val = icm->generate(icm_repos);
            if (!require(approx_equal(fed_val, samples[gen - 1]),
                         "Expected SampleFeedFunction draw " + std::to_string(samples[gen - 1]))) {
                return false;
            }
            icm->select(icm_repos);

            icm->consolidate(icm_repos);
        }

        // Start of generation 5: ToggleProbFunction yields 0.0 -> observes generation 4 consolidated 35.0.
        icm->prepare_generation(icm_repos);
        icm_repos->parameters()->store("target_index", std::size_t{ 0 });
        icm->prepare_individual(icm_repos);
        if (!require(approx_equal(icm->generate(icm_repos), 35.0),
                     "Roulette candidate LP(2, sliding_window) after gen 4 expected 35.0")) {
            return false;
        }
    }

    return true;
}

bool test_probabilistic_switch_function(adef::PrototypeManager pm)
{
    pm.register_type("SpyRealFunction", std::make_shared<SpyRealFunction>());

    // 2a. Lazy branch evaluation & RNG consumption + probability edge cases
    {
        auto cfg = load_json_config(R"({
            "classname": "RealProbabilisticSwitchFunction",
            "object": { "classname": "SpyRealFunction", "value": 10.0, "draw_rng": true },
            "candidate": { "classname": "SpyRealFunction", "value": 20.0, "draw_rng": true },
            "probability": { "classname": "RealVariableFunction", "object": 0.0 }
        })", "test_gf_ps_lazy.json");
        auto ps = adef::make_and_setup_type<adef::RealProbabilisticSwitchFunction>(cfg, pm);
        auto rng = std::make_shared<CountingRandom>(42u);
        auto repos = std::make_shared<TestRepository>();
        repos->set_random(rng);
        ps->init(repos);

        auto obj_spy = std::dynamic_pointer_cast<SpyRealFunction>(ps->get_function("object"));
        auto cand_spy = std::dynamic_pointer_cast<SpyRealFunction>(ps->get_function("candidate"));

        // Even prepare() can draw random parameters in a composite branch.
        ps->prepare();
        if (!require(obj_spy->prepare_count() == 0 &&
                         cand_spy->prepare_count() == 0 &&
                         obj_spy->generate_count() == 0 &&
                         cand_spy->generate_count() == 0 &&
                         rng->draw_count() == 0,
                     "ProbabilisticSwitchFunction::prepare must not eagerly evaluate branches")) {
            return false;
        }

        // probability == 0.0 => always selects object, never calls candidate->generate()
        for (int i = 0; i < 5; ++i) {
            const double val = ps->generate();
            if (!require(val >= 10.0 && val < 11.0,
                         "probability=0.0 must select object branch")) {
                return false;
            }
        }
        if (!require(obj_spy->prepare_count() == 1 && cand_spy->prepare_count() == 0 &&
                         obj_spy->generate_count() == 5 && cand_spy->generate_count() == 0,
                     "Resampling must prepare only the selected object, exactly once")) {
            return false;
        }

        // probability == 1.0 => always selects candidate, never calls object->generate()
        ps->record({ 1.0 }, "probability");
        ps->prepare();
        for (int i = 0; i < 5; ++i) {
            const double val = ps->generate();
            if (!require(val >= 20.0 && val < 21.0,
                         "probability=1.0 must select candidate branch")) {
                return false;
            }
        }
        if (!require(obj_spy->prepare_count() == 1 && cand_spy->prepare_count() == 1 &&
                         obj_spy->generate_count() == 5 && cand_spy->generate_count() == 5,
                     "Resampling must prepare only the selected candidate, exactly once")) {
            return false;
        }

        // probability < 0.0 and > 1.0 finite bounds
        ps->record({ -0.5 }, "probability");
        ps->prepare();
        const double v_neg = ps->generate();
        ps->record({ 1.5 }, "probability");
        ps->prepare();
        const double v_gt1 = ps->generate();
        if (!require(obj_spy->prepare_count() == 2 && cand_spy->prepare_count() == 2 &&
                         v_neg >= 10.0 && v_neg < 11.0 && v_gt1 >= 20.0 && v_gt1 < 21.0,
                     "Finite probabilities <= 0 and >= 1 must deterministically pick object/candidate")) {
            return false;
        }

        // Non-finite probability (NaN, +Inf, -Inf) must throw std::invalid_argument
        for (double bad_p : { std::numeric_limits<double>::quiet_NaN(),
                              std::numeric_limits<double>::infinity(),
                              -std::numeric_limits<double>::infinity() }) {
            ps->record({ bad_p }, "probability");
            ps->prepare();
            if (!require_throws<std::invalid_argument>(
                    [&]() { (void)ps->generate(); },
                    "ProbabilisticSwitchFunction non-finite probability must throw std::invalid_argument")) {
                return false;
            }
        }

        // Named record() and consolidate() propagation
        ps->record({ 30.0 }, "object");
        ps->record({ 40.0 }, "candidate");
        ps->consolidate();
        if (!require(obj_spy->record_count() == 1 &&
                         cand_spy->record_count() == 1 &&
                         obj_spy->consolidate_count() == 1 &&
                         cand_spy->consolidate_count() == 1,
                     "ProbabilisticSwitchFunction must route named record() and propagate consolidate()")) {
            return false;
        }
    }

    // 2b. IntegerProbabilisticSwitchFunction (int object/candidate + double probability)
    {
        auto int_cfg = load_json_config(R"({
            "classname": "IntegerProbabilisticSwitchFunction",
            "object": { "classname": "IntegerVariableFunction", "object": 7 },
            "candidate": {
                "classname": "IntegerUniformDisFunction",
                "lower_bound": { "classname": "IntegerConstantFunction", "object": 100 },
                "upper_bound": { "classname": "IntegerConstantFunction", "object": 105 }
            },
            "probability": { "classname": "RealVariableFunction", "object": 0.0 }
        })", "test_gf_ps_int.json");
        auto int_ps = adef::make_and_setup_type<adef::IntegerProbabilisticSwitchFunction>(int_cfg, pm);
        auto repos = std::make_shared<TestRepository>();
        repos->set_random(std::make_shared<adef::Random>(55u));
        int_ps->init(repos);
        int_ps->prepare();
        if (!require(int_ps->generate() == 7,
                     "IntegerProbabilisticSwitchFunction(p=0) expected 7")) {
            return false;
        }
        int_ps->record({ 1.0 }, "probability");
        int_ps->prepare();
        const int drawn = int_ps->generate();
        if (!require(drawn >= 100 && drawn <= 105,
                     "IntegerProbabilisticSwitchFunction(p=1) expected value in [100, 105]")) {
            return false;
        }
    }

    // 2c. Control-valued variants + IndirectControlMechanism consolidation of unselected leaf
    {
        auto ctrl_int_cfg = load_json_config(R"({
            "classname": "IntegerControlProbabilisticSwitchFunction",
            "object": {
                "classname": "IntegerControlConstantFunction",
                "object": { "classname": "IntegerConstantFunction", "object": 1 }
            },
            "candidate": {
                "classname": "IntegerControlConstantFunction",
                "object": { "classname": "IntegerConstantFunction", "object": 2 }
            },
            "probability": { "classname": "RealConstantFunction", "object": 1.0 }
        })", "test_gf_ps_ctrl_int.json");
        auto ctrl_int = adef::make_and_setup_type<adef::IntegerControlProbabilisticSwitchFunction>(
            ctrl_int_cfg, pm);
        auto repos = std::make_shared<TestRepository>();
        repos->set_random(std::make_shared<adef::Random>(99u));
        ctrl_int->init(repos);
        ctrl_int->prepare();
        auto picked_int_fn = ctrl_int->generate();
        if (!require(picked_int_fn && picked_int_fn->generate() == 2,
                     "IntegerControlProbabilisticSwitchFunction(p=1) expected leaf returning 2")) {
            return false;
        }

        // RealControlProbabilisticSwitchFunction inside RealIndirectControlMechanism
        auto icm_cfg = load_json_config(R"({
            "classname": "RealIndirectControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 100.0 },
            "ControlParameter": { "classname": "RealSingleControlParameter" },
            "ControlSelection": { "classname": "NonInfoControlSelection" },
            "ControlUpdate": [],
            "ControlMechanism": {
                "classname": "RealControlControlMechanism",
                "ControlRange": { "classname": "RealControlControlRange" },
                "ControlParameter": { "classname": "RealControlSingleControlParameter" },
                "ControlFunction": {
                    "classname": "SingleControlFunction",
                    "Function": {
                        "classname": "RealControlProbabilisticSwitchFunction",
                        "object": {
                            "classname": "RealControlConstantFunction",
                            "object": { "classname": "SpyRealFunction", "value": 5.0 }
                        },
                        "candidate": {
                            "classname": "RealControlConstantFunction",
                            "object": { "classname": "SpyRealFunction", "value": 9.0 }
                        },
                        "probability": { "classname": "RealConstantFunction", "object": 0.0 }
                    }
                },
                "ControlSelection": { "classname": "NonInfoControlSelection" },
                "ControlUpdate": []
            }
        })", "test_gf_ps_icm.json");
        auto icm = adef::make_and_setup_type<adef::RealIndirectControlMechanism>(icm_cfg, pm);
        icm->init(repos);
        repos->parameters()->store("target_index", std::size_t{0});
        icm->prepare_generation(repos);
        icm->prepare_individual(repos);
        const double val = icm->generate(repos);
        if (!require(approx_equal(val, 5.0),
                     "RealIndirectControlMechanism with RealControlProbabilisticSwitchFunction expected 5.0")) {
            return false;
        }

        // Verify for_each_controlled_function discovers BOTH leaves (including unselected candidate)
        // and consolidate() consolidates both leaves.
        auto ctrl_real_cfg = load_json_config(R"({
            "classname": "RealControlProbabilisticSwitchFunction",
            "object": {
                "classname": "RealControlConstantFunction",
                "object": { "classname": "SpyRealFunction", "value": 1.0 }
            },
            "candidate": {
                "classname": "RealControlConstantFunction",
                "object": { "classname": "SpyRealFunction", "value": 2.0 }
            },
            "probability": { "classname": "RealConstantFunction", "object": 0.0 }
        })", "test_gf_ps_ctrl_real.json");
        auto ctrl_real = adef::make_and_setup_type<adef::RealControlProbabilisticSwitchFunction>(
            ctrl_real_cfg, pm);
        std::vector<adef::BaseFunction::BaseFunctionPtr> leaves;
        ctrl_real->for_each_controlled_function([&](adef::BaseFunction::BaseFunctionPtr leaf) {
            leaves.push_back(std::move(leaf));
        });
        if (!require(leaves.size() == 2,
                     "RealControlProbabilisticSwitchFunction must expose both object and candidate leaves")) {
            return false;
        }
        SpyRealFunction::reset_global_consolidate_count();
        icm->consolidate(repos);
        if (!require(SpyRealFunction::global_consolidate_count() == 2,
                     "RealIndirectControlMechanism::consolidate must consolidate both selected and unselected leaves")) {
            return false;
        }
    }

    // 2d. Validation, state preservation, repeated setup(), clone isolation
    {
        auto valid_cfg = load_json_config(R"({
            "classname": "RealProbabilisticSwitchFunction",
            "object": { "classname": "RealConstantFunction", "object": 1.0 },
            "candidate": { "classname": "RealConstantFunction", "object": 2.0 },
            "probability": { "classname": "RealConstantFunction", "object": 1.0 }
        })", "test_gf_ps_valid.json");
        auto ps = adef::make_and_setup_type<adef::RealProbabilisticSwitchFunction>(valid_cfg, pm);
        auto repos = std::make_shared<TestRepository>();
        repos->set_random(std::make_shared<adef::Random>(12u));
        ps->init(repos);
        ps->prepare();

        const std::vector<std::string> bad_cfgs = {
            R"({
                "classname": "RealProbabilisticSwitchFunction",
                "object": { "classname": "IntegerConstantFunction", "object": 1 },
                "candidate": { "classname": "RealConstantFunction", "object": 2.0 },
                "probability": { "classname": "RealConstantFunction", "object": 0.5 }
            })",
            R"({
                "classname": "RealProbabilisticSwitchFunction",
                "object": { "classname": "RealConstantFunction", "object": 1.0 },
                "candidate": { "classname": "IntegerConstantFunction", "object": 2 },
                "probability": { "classname": "RealConstantFunction", "object": 0.5 }
            })",
            R"({
                "classname": "RealProbabilisticSwitchFunction",
                "object": { "classname": "RealConstantFunction", "object": 1.0 },
                "candidate": { "classname": "RealConstantFunction", "object": 2.0 },
                "probability": { "classname": "IntegerConstantFunction", "object": 1 }
            })"
        };
        for (std::size_t i = 0; i < bad_cfgs.size(); ++i) {
            auto bad = load_json_config(bad_cfgs[i], "test_gf_ps_bad_" + std::to_string(i) + ".json");
            if (!require_throws<std::invalid_argument>(
                    [&]() { ps->setup(bad, pm); },
                    "ProbabilisticSwitchFunction invalid child type must throw std::invalid_argument")) {
                return false;
            }
            ps->prepare();
            if (!require(approx_equal(ps->generate(), 2.0),
                         "Failed ProbabilisticSwitchFunction::setup must preserve prior state")) {
                return false;
            }
        }

        // Repeated setup() atomically replaces prior children
        auto updated_cfg = load_json_config(R"({
            "classname": "RealProbabilisticSwitchFunction",
            "object": { "classname": "RealVariableFunction", "object": 3.0 },
            "candidate": { "classname": "RealConstantFunction", "object": 4.0 },
            "probability": { "classname": "RealConstantFunction", "object": 0.0 }
        })", "test_gf_ps_updated.json");
        ps->setup(updated_cfg, pm);
        ps->init(repos);
        ps->prepare();
        if (!require(approx_equal(ps->generate(), 3.0),
                     "Repeated ProbabilisticSwitchFunction::setup must replace children")) {
            return false;
        }

        auto cloned = ps->clone();
        cloned->init(repos);
        cloned->record({ 9.0 }, "object");
        cloned->prepare();
        ps->prepare();
        if (!require(approx_equal(ps->generate(), 3.0) && approx_equal(cloned->generate(), 9.0),
                     "ProbabilisticSwitchFunction::clone must isolate child states")) {
            return false;
        }
    }

    // 2e. Stochastic mixture + resample repair policy + end-to-end jDE composition
    {
        auto mix_cm_cfg = load_json_config(R"({
            "classname": "RealControlMechanism",
            "repair_policy": "resample",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.1, "upper_bound": 1.0 },
            "ControlParameter": { "classname": "RealSingleControlParameter" },
            "ControlFunction": {
                "classname": "SingleControlFunction",
                "Function": {
                    "classname": "RealProbabilisticSwitchFunction",
                    "object": {
                        "classname": "RealNormalDisFunction",
                        "mean": { "classname": "RealConstantFunction", "object": 0.5 },
                        "stddev": { "classname": "RealConstantFunction", "object": 0.3 }
                    },
                    "candidate": {
                        "classname": "RealCauchyDisFunction",
                        "location": { "classname": "RealConstantFunction", "object": 0.5 },
                        "scale": { "classname": "RealConstantFunction", "object": 0.2 }
                    },
                    "probability": { "classname": "RealConstantFunction", "object": 0.3 }
                }
            },
            "ControlSelection": { "classname": "NonInfoControlSelection" },
            "ControlUpdate": []
        })", "test_gf_ps_mix.json");
        auto mix_cm = adef::make_and_setup_type<adef::RealControlMechanism>(mix_cm_cfg, pm);
        auto repos = std::make_shared<TestRepository>();
        repos->set_random(std::make_shared<adef::Random>(321u));
        mix_cm->init(repos);
        repos->parameters()->store("target_index", std::size_t{0});
        for (int g = 0; g < 25; ++g) {
            mix_cm->prepare_generation(repos);
            const double val = mix_cm->generate(repos);
            if (!require(val >= 0.1 && val <= 1.0,
                         "ProbabilisticSwitchFunction stochastic mixture with resample must stay in [0.1, 1.0]")) {
                return false;
            }
        }

        // End-to-end jDE composition vs legacy JdeF/CrFunction
        auto make_jde_cm = [](double lb, const std::string& fn_json) {
            std::ostringstream oss;
            oss << R"({
                "classname": "RealControlMechanism",
                "ControlRange": { "classname": "RealControlRange", "lower_bound": )" << lb << R"(, "upper_bound": 1.0 },
                "ControlParameter": { "classname": "RealMultipleControlParameter", "number_of_objects": 12 },
                "ControlFunction": {
                    "classname": "MultipleControlFunction",
                    "number_of_functions": 12,
                    "Function": )" << fn_json << R"(
                },
                "ControlSelection": { "classname": "RealBetterOffspringControlSelection" },
                "ControlUpdate": []
            })";
            return oss.str();
        };

        auto legacy_f = make_jde_cm(0.1, R"({
            "classname": "JdeFFunction",
            "object": { "classname": "RealVariableFunction", "object": 0.5 },
            "lower_bound": { "classname": "RealConstantFunction", "object": 0.1 },
            "upper_bound": { "classname": "RealConstantFunction", "object": 0.9 },
            "tau": { "classname": "RealConstantFunction", "object": 0.1 }
        })");
        auto legacy_cr = make_jde_cm(0.0, R"({
            "classname": "JdeCrFunction",
            "object": { "classname": "RealVariableFunction", "object": 0.9 },
            "tau": { "classname": "RealConstantFunction", "object": 0.1 }
        })");
        auto gen_f = make_jde_cm(0.1, R"({
            "classname": "RealProbabilisticSwitchFunction",
            "object": { "classname": "RealVariableFunction", "object": 0.5 },
            "candidate": {
                "classname": "RealUniformDisFunction",
                "lower_bound": { "classname": "RealConstantFunction", "object": 0.1 },
                "upper_bound": { "classname": "RealConstantFunction", "object": 1.0 }
            },
            "probability": { "classname": "RealConstantFunction", "object": 0.1 }
        })");
        auto gen_cr = make_jde_cm(0.0, R"({
            "classname": "RealProbabilisticSwitchFunction",
            "object": { "classname": "RealVariableFunction", "object": 0.9 },
            "candidate": {
                "classname": "RealUniformDisFunction",
                "lower_bound": { "classname": "RealConstantFunction", "object": 0.0 },
                "upper_bound": { "classname": "RealConstantFunction", "object": 1.0 }
            },
            "probability": { "classname": "RealConstantFunction", "object": 0.1 }
        })");

        const auto out_legacy = run_repo(
            build_repo_json("jDE_legacy", "Sphere", legacy_f, legacy_cr),
            "test_gf_jde_legacy.json", pm, 2026u);
        const auto out_gen = run_repo(
            build_repo_json("jDE_gen", "Sphere", gen_f, gen_cr),
            "test_gf_jde_gen.json", pm, 2026u);
        if (!require(std::isfinite(out_gen.best_fitness) &&
                         out_gen.fes == out_legacy.fes &&
                         out_gen.best_fitness < 100000.0 &&
                         approx_equal(out_gen.best_fitness, out_legacy.best_fitness, 1e-6),
                     "RealProbabilisticSwitchFunction jDE composition must match JdeF/CrFunction behavior")) {
            return false;
        }
    }

    // 2f. Legacy JdeFFunction & JdeCrFunction hardened setup() & span formula preservation
    {
        auto jde_f_cfg = load_json_config(R"({
            "classname": "JdeFFunction",
            "object": { "classname": "RealVariableFunction", "object": 0.5 },
            "lower_bound": { "classname": "RealConstantFunction", "object": 0.2 },
            "upper_bound": { "classname": "RealConstantFunction", "object": 0.7 },
            "tau": { "classname": "RealConstantFunction", "object": 1.0 }
        })", "test_gf_jdef_span.json");
        auto jde_f = adef::make_and_setup_type<adef::JdeFFunction>(jde_f_cfg, pm);
        auto repos = std::make_shared<TestRepository>();
        repos->set_random(std::make_shared<adef::Random>(19u));
        jde_f->init(repos);
        jde_f->prepare();
        // Historical span formula: 0.2 + u * 0.7 in [0.2, 0.9)
        bool saw_above_07 = false;
        for (int i = 0; i < 40; ++i) {
            const double v = jde_f->generate();
            if (!require(v >= 0.2 && v < 0.9,
                         "JdeFFunction must preserve historical lower_bound + u * upper_bound span semantics")) {
                return false;
            }
            if (v > 0.7) {
                saw_above_07 = true;
            }
        }
        if (!require(saw_above_07,
                     "JdeFFunction span [0.2, 0.2 + 0.7) should generate values > 0.7")) {
            return false;
        }

        // Invalid setup preserves prior state; repeated valid setup replaces children
        auto bad_jdef = load_json_config(R"({
            "classname": "JdeFFunction",
            "object": { "classname": "IntegerConstantFunction", "object": 1 },
            "lower_bound": { "classname": "RealConstantFunction", "object": 0.1 },
            "upper_bound": { "classname": "RealConstantFunction", "object": 0.9 },
            "tau": { "classname": "RealConstantFunction", "object": 0.1 }
        })", "test_gf_jdef_bad.json");
        if (!require_throws<std::invalid_argument>(
                [&]() { jde_f->setup(bad_jdef, pm); },
                "JdeFFunction with non-double child must throw std::invalid_argument")) {
            return false;
        }
        auto new_jdef_cfg = load_json_config(R"({
            "classname": "JdeFFunction",
            "object": { "classname": "RealConstantFunction", "object": 0.77 },
            "lower_bound": { "classname": "RealConstantFunction", "object": 0.1 },
            "upper_bound": { "classname": "RealConstantFunction", "object": 0.9 },
            "tau": { "classname": "RealConstantFunction", "object": 0.0 }
        })", "test_gf_jdef_repeat.json");
        jde_f->setup(new_jdef_cfg, pm);
        jde_f->init(repos);
        jde_f->prepare();
        if (!require(approx_equal(jde_f->generate(), 0.77),
                     "Repeated JdeFFunction::setup must atomically replace children")) {
            return false;
        }

        auto jde_cr_cfg = load_json_config(R"({
            "classname": "JdeCrFunction",
            "object": { "classname": "RealConstantFunction", "object": 0.42 },
            "tau": { "classname": "RealConstantFunction", "object": 0.0 }
        })", "test_gf_jdecr_ok.json");
        auto jde_cr = adef::make_and_setup_type<adef::JdeCrFunction>(jde_cr_cfg, pm);
        jde_cr->init(repos);
        jde_cr->prepare();
        auto bad_jdecr = load_json_config(R"({
            "classname": "JdeCrFunction",
            "object": { "classname": "RealConstantFunction", "object": 0.5 },
            "tau": { "classname": "IntegerConstantFunction", "object": 1 }
        })", "test_gf_jdecr_bad.json");
        if (!require_throws<std::invalid_argument>(
                [&]() { jde_cr->setup(bad_jdecr, pm); },
                "JdeCrFunction with non-double tau must throw std::invalid_argument")) {
            return false;
        }
        jde_cr->prepare();
        if (!require(approx_equal(jde_cr->generate(), 0.42),
                     "Failed JdeCrFunction::setup must preserve prior state")) {
            return false;
        }
        auto repeat_jdecr = load_json_config(R"({
            "classname": "JdeCrFunction",
            "object": { "classname": "RealConstantFunction", "object": 0.88 },
            "tau": { "classname": "RealConstantFunction", "object": 0.0 }
        })", "test_gf_jdecr_repeat.json");
        jde_cr->setup(repeat_jdecr, pm);
        jde_cr->init(repos);
        jde_cr->prepare();
        if (!require(approx_equal(jde_cr->generate(), 0.88),
                     "Repeated JdeCrFunction::setup must atomically replace children")) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// 3. ExtremumRatioFunction & DepdFFunction compatibility
// ============================================================================
bool test_extremum_ratio_function(const adef::PrototypeManager& pm)
{
    // 3a. Optional lower_bound defaults to 0.0; explicit lower_bound honored; edge cases
    {
        auto default_cfg = load_json_config(R"({
            "classname": "ExtremumRatioFunction",
            "min": { "classname": "RealVariableFunction" },
            "max": { "classname": "RealVariableFunction" }
        })", "test_gf_er_default.json");
        auto er = adef::make_and_setup_type<adef::ExtremumRatioFunction>(default_cfg, pm);
        if (!require(er != nullptr, "ExtremumRatioFunction should be registered")) {
            return false;
        }

        // min==max => default 0.0; subnormal ratio => 0.9; symmetric signs => 0.0
        struct Case { double min_v; double max_v; double expected; };
        const std::vector<Case> cases = {
            { 0.0, 0.0, 0.0 },
            { -5.0, 5.0, 0.0 },
            { 2.0, 10.0, 0.8 },
            { -10.0, -2.0, 0.8 },
            { std::numeric_limits<double>::denorm_min() * 4.0,
              std::numeric_limits<double>::denorm_min() * 40.0, 0.9 }
        };
        for (const auto& tc : cases) {
            er->record({ tc.min_v }, "min");
            er->record({ tc.max_v }, "max");
            er->prepare();
            if (!require(approx_equal(er->generate(), tc.expected) &&
                             approx_equal(er->generate(), tc.expected),
                         "ExtremumRatioFunction default lower_bound=0.0 mismatch")) {
                return false;
            }
        }

        // Explicit lower_bound=0.4, then repeated setup() omitting lower_bound resets to 0.0
        auto lb_cfg = load_json_config(R"({
            "classname": "ExtremumRatioFunction",
            "min": { "classname": "RealVariableFunction" },
            "max": { "classname": "RealVariableFunction" },
            "lower_bound": { "classname": "RealConstantFunction", "object": 0.4 }
        })", "test_gf_er_lb.json");
        er->setup(lb_cfg, pm);
        er->record({ 8.0 }, "min");
        er->record({ 10.0 }, "max");
        er->prepare();
        if (!require(approx_equal(er->generate(), 0.4),
                     "ExtremumRatioFunction with lower_bound=0.4 expected 0.4")) {
            return false;
        }

        // Failed setup preserves prior state
        auto bad_er = load_json_config(R"({
            "classname": "ExtremumRatioFunction",
            "min": { "classname": "RealVariableFunction" },
            "max": { "classname": "RealVariableFunction" },
            "lower_bound": 0.4
        })", "test_gf_er_bad.json");
        if (!require_throws<std::invalid_argument>(
                [&]() { er->setup(bad_er, pm); },
                "ExtremumRatioFunction non-object lower_bound must throw std::invalid_argument")) {
            return false;
        }
        er->prepare();
        if (!require(approx_equal(er->generate(), 0.4),
                     "Failed ExtremumRatioFunction::setup must preserve prior state")) {
            return false;
        }

        // Clone isolation
        auto cloned = er->clone();
        cloned->record({ 2.0 }, "min");
        cloned->prepare();
        er->prepare();
        if (!require(approx_equal(er->generate(), 0.4) && approx_equal(cloned->generate(), 0.8),
                     "ExtremumRatioFunction::clone must isolate child states")) {
            return false;
        }

        // Repeated setup() dropping lower_bound resets to 0.0
        er->setup(default_cfg, pm);
        er->record({ 8.0 }, "min");
        er->record({ 10.0 }, "max");
        er->prepare();
        if (!require(approx_equal(er->generate(), 0.2),
                     "Repeated ExtremumRatioFunction::setup dropping lower_bound must reset to 0.0")) {
            return false;
        }
    }

    // 3b. Legacy DepdFFunction still requires lower_bound & end-to-end bit-exact parity
    {
        auto missing_lb = load_json_config(R"({
            "classname": "DepdFFunction",
            "min": { "classname": "RealVariableFunction" },
            "max": { "classname": "RealVariableFunction" }
        })", "test_gf_depd_missing_lb.json");
        auto depd = std::make_shared<adef::DepdFFunction>();
        if (!require_throws<std::invalid_argument>(
                [&]() { depd->setup(missing_lb, pm); },
                "DepdFFunction missing lower_bound must throw std::invalid_argument")) {
            return false;
        }

        auto make_depd_cm = [](const std::string& cls) {
            return R"({
                "classname": "RealControlMechanism",
                "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.4, "upper_bound": 1.0 },
                "ControlParameter": { "classname": "RealSingleControlParameter" },
                "ControlFunction": {
                    "classname": "SingleControlFunction",
                    "Function": {
                        "classname": ")" + cls + R"(",
                        "min": { "classname": "RealVariableFunction" },
                        "max": { "classname": "RealVariableFunction" },
                        "lower_bound": { "classname": "RealConstantFunction", "object": 0.4 }
                    }
                },
                "ControlSelection": { "classname": "NonInfoControlSelection" },
                "ControlUpdate": [
                    { "classname": "MinFitnessControlUpdate" },
                    { "classname": "MaxFitnessControlUpdate" }
                ]
            })";
        };
        const std::string const_cr = R"({
            "classname": "RealControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
            "ControlParameter": { "classname": "RealSingleControlParameter" },
            "ControlFunction": {
                "classname": "SingleControlFunction",
                "Function": { "classname": "RealConstantFunction", "object": 0.5 }
            },
            "ControlSelection": { "classname": "NonInfoControlSelection" },
            "ControlUpdate": []
        })";

        const auto out_legacy = run_repo(
            build_repo_json("DEPD_legacy", "Sphere", make_depd_cm("DepdFFunction"), const_cr),
            "test_gf_depd_legacy.json", pm, 2026u);
        const auto out_gen = run_repo(
            build_repo_json("DEPD_gen", "Sphere", make_depd_cm("ExtremumRatioFunction"), const_cr),
            "test_gf_depd_gen.json", pm, 2026u);
        if (!require(outcomes_bit_exact(out_legacy, out_gen),
                     "ExtremumRatioFunction must be bit-exact equivalent to DepdFFunction")) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// 4. DifferentialCombinationFunction & SdeFFunction compatibility and fixes
// ============================================================================
bool test_differential_combination_function(const adef::PrototypeManager& pm)
{
    // 4a. Formula for m=3 and m=5, named record() forwarding, unknown name returns false
    {
        auto cfg3 = load_json_config(R"({
            "classname": "DifferentialCombinationFunction",
            "scale": { "classname": "RealVariableFunction", "object": 0.5 },
            "number_of_parameters": 3
        })", "test_gf_dc_3.json");
        auto dc = adef::make_and_setup_type<adef::DifferentialCombinationFunction>(cfg3, pm);
        if (!require(dc != nullptr && dc->number_of_parameters() == 3u,
                     "DifferentialCombinationFunction should register with number_of_parameters == 3")) {
            return false;
        }
        dc->record({ 0.4, 0.9, 0.1 });
        dc->prepare();
        // 0.4 + 0.5 * (0.9 - 0.1) = 0.8
        if (!require(approx_equal(dc->generate(), 0.8),
                     "DifferentialCombinationFunction(m=3) expected 0.8")) {
            return false;
        }

        // Named record("scale") updates child "scale" (both 2-arg and 4-arg overloads)
        if (!require(dc->record({ 0.25 }, "scale") &&
                         !dc->record({ 0.25 }, "unknown"),
                     "DifferentialCombinationFunction named record() must route to 'scale' and return false on unknown")) {
            return false;
        }
        dc->prepare();
        // 0.4 + 0.25 * 0.8 = 0.6
        if (!require(approx_equal(dc->generate(), 0.6),
                     "DifferentialCombinationFunction after named record('scale') expected 0.6")) {
            return false;
        }
        if (!require(dc->record({ 0.75 }, nullptr, nullptr, "scale") &&
                         !dc->record({ 0.75 }, nullptr, nullptr, "nonexistent"),
                     "DifferentialCombinationFunction 4-arg named record() must route to 'scale'")) {
            return false;
        }
        dc->prepare();
        // 0.4 + 0.75 * 0.8 = 1.0
        if (!require(approx_equal(dc->generate(), 1.0),
                     "DifferentialCombinationFunction after 4-arg named record('scale') expected 1.0")) {
            return false;
        }

        // Unnamed record() wrong size throws std::logic_error
        if (!require_throws<std::logic_error>(
                [&]() { dc->record({ 0.1, 0.2 }); },
                "DifferentialCombinationFunction unnamed record() wrong size must throw std::logic_error")) {
            return false;
        }

        // m=5: p0 + scale * ((p1 - p2) + (p3 - p4))
        auto cfg5 = load_json_config(R"({
            "classname": "DifferentialCombinationFunction",
            "scale": { "classname": "RealConstantFunction", "object": 0.5 },
            "number_of_parameters": 5
        })", "test_gf_dc_5.json");
        dc->setup(cfg5, pm);
        if (!require(dc->number_of_parameters() == 5u,
                     "Repeated DifferentialCombinationFunction::setup must update number_of_parameters to 5")) {
            return false;
        }
        dc->record({ 0.2, 0.8, 0.4, 0.7, 0.1 });
        dc->prepare();
        // 0.2 + 0.5 * ((0.8 - 0.4) + (0.7 - 0.1)) = 0.2 + 0.5 * 1.0 = 0.7
        if (!require(approx_equal(dc->generate(), 0.7),
                     "DifferentialCombinationFunction(m=5) expected 0.7")) {
            return false;
        }

        // Clone isolation
        auto cloned = dc->clone();
        cloned->record({ 0.5, 0.5, 0.5, 0.5, 0.5 });
        if (!require(approx_equal(dc->generate(), 0.7) && approx_equal(cloned->generate(), 0.5),
                     "DifferentialCombinationFunction::clone must isolate parameters")) {
            return false;
        }

        // Unconfigured unnamed record({}) must throw std::logic_error
        auto unconfigured_dc = std::make_shared<adef::DifferentialCombinationFunction>();
        auto unconfigured_sde = std::make_shared<adef::SdeFFunction>();
        if (!require_throws<std::logic_error>(
                [&]() { unconfigured_dc->record({}); },
                "Unconfigured DifferentialCombinationFunction::record({}) must throw std::logic_error") ||
            !require_throws<std::logic_error>(
                [&]() { unconfigured_sde->record({}); },
                "Unconfigured SdeFFunction::record({}) must throw std::logic_error")) {
            return false;
        }

        // Reject invalid number_of_parameters (0, 1, 2, 4, -3, 3.5, "3", null) and preserve state
        const std::vector<std::string> bad_nums = {
            "0", "1", "2", "4", "-3", "3.5", "\"3\"", "null"
        };
        for (std::size_t i = 0; i < bad_nums.size(); ++i) {
            auto bad_cfg = load_json_config(
                R"({
                    "classname": "DifferentialCombinationFunction",
                    "scale": { "classname": "RealConstantFunction", "object": 0.5 },
                    "number_of_parameters": )" + bad_nums[i] + R"(
                })",
                "test_gf_dc_badnum_" + std::to_string(i) + ".json");
            if (!require_throws<std::invalid_argument>(
                    [&]() { dc->setup(bad_cfg, pm); },
                    "DifferentialCombinationFunction invalid number_of_parameters=" + bad_nums[i] +
                        " must throw std::invalid_argument")) {
                return false;
            }
            if (!require(dc->number_of_parameters() == 5u && approx_equal(dc->generate(), 0.7),
                         "Failed DifferentialCombinationFunction::setup must preserve prior state")) {
                return false;
            }
        }
    }

    // A parent forwards the name it used to address its differential child.
    {
        auto cfg = load_json_config(R"({
            "classname": "RealNormalDisFunction",
            "mean": {
                "classname": "SdeFFunction",
                "rand": { "classname": "RealVariableFunction", "object": 0.5 },
                "number_of_parameters": 3
            },
            "stddev": { "classname": "RealConstantFunction", "object": 0.0 }
        })", "test_gf_nested_sde.json");
        auto normal = adef::make_and_setup_type<adef::RealNormalDisFunction>(cfg, pm);
        auto repos = std::make_shared<TestRepository>();
        repos->set_random(std::make_shared<adef::Random>(101u));
        normal->init(repos);
        if (!require(normal->record({ 0.4, 0.9, 0.1 }, "mean"),
                     "Nested SdeFFunction must accept parameters addressed to mean")) {
            return false;
        }
        normal->prepare();
        if (!require(approx_equal(normal->generate(), 0.8), "Incorrect nested SDE mean") ||
            !require(normal->record({ 0.2, 0.9, 0.1 }, nullptr, nullptr, "mean") &&
                         normal->get_function("mean")->record({ 0.25 }, nullptr, nullptr, "rand"),
                     "Nested SDE feedback must distinguish mean from rand")) {
            return false;
        }
        normal->prepare();
        if (!require(approx_equal(normal->generate(), 0.4), "Incorrect updated SDE mean")) {
            return false;
        }
    }

    // Same-name parent/child slot routing ("scale" on DifferentialCombinationFunction,
    // "rand" on legacy SdeFFunction) across both record() overloads.
    {
        auto cauchy_cfg = load_json_config(R"({
            "classname": "RealCauchyDisFunction",
            "location": { "classname": "RealConstantFunction", "object": 0.0 },
            "scale": {
                "classname": "DifferentialCombinationFunction",
                "scale": { "classname": "RealVariableFunction", "object": 0.5 },
                "number_of_parameters": 3
            }
        })", "test_gf_same_name_scale.json");
        auto cauchy = adef::make_and_setup_type<adef::RealCauchyDisFunction>(cauchy_cfg, pm);
        auto dc = cauchy->get_function("scale");
        auto inner_scale = dc->get_function("scale");

        if (!require(cauchy->record({ 0.4, 0.9, 0.1 }, "scale") &&
                         approx_equal(dc->generate(), 0.8) &&
                         approx_equal(inner_scale->generate(), 0.5),
                     "Same-name record(params, 'scale') must update outer DifferentialCombinationFunction")) {
            return false;
        }
        if (!require(cauchy->record({ 0.2, 0.9, 0.1 }, nullptr, nullptr, "scale") &&
                         approx_equal(dc->generate(), 0.6) &&
                         approx_equal(inner_scale->generate(), 0.5),
                     "4-arg record(params, parent, offspring, 'scale') must also update outer dc")) {
            return false;
        }
        cauchy->record({ 0.4, 0.9, 0.1 }, "scale");

        // Direct named "scale" call on dc matches dc->function_name() ("scale") and fails size check.
        if (!require_throws<std::logic_error>(
                [&]() { (void)dc->record({ 0.25 }, "scale"); },
                "2-arg dc->record({0.25}, 'scale') must target dc itself and throw std::logic_error") ||
            !require_throws<std::logic_error>(
                [&]() { (void)dc->record({ 0.25 }, nullptr, nullptr, "scale"); },
                "4-arg dc->record({0.25}, ..., 'scale') must target dc itself and throw std::logic_error")) {
            return false;
        }

        // Updating the inner "scale" child explicitly via get_function("scale").
        if (!require(dc->get_function("scale")->record({ 0.25 }) &&
                         approx_equal(inner_scale->generate(), 0.25) &&
                         approx_equal(dc->generate(), 0.6),
                     "Explicit dc->get_function('scale')->record({0.25}) must update inner scale to 0.25") ||
            !require(dc->get_function("scale")->record({ 0.125 }, nullptr, nullptr) &&
                         approx_equal(inner_scale->generate(), 0.125) &&
                         approx_equal(dc->generate(), 0.5),
                     "Explicit 4-arg record on inner scale child must update inner scale to 0.125")) {
            return false;
        }

        // Legacy SdeFFunction mounted under a parent slot also named "rand".
        auto sde_cfg = load_json_config(R"({
            "classname": "SdeFFunction",
            "rand": { "classname": "RealVariableFunction", "object": 0.5 },
            "number_of_parameters": 3
        })", "test_gf_same_name_rand.json");
        auto sde = adef::make_and_setup_type<adef::SdeFFunction>(sde_cfg, pm);
        sde->set_function_name("rand");
        auto parent_holder = std::make_shared<adef::RealNormalDisFunction>();
        parent_holder->add_function(adef::RealFunction::FunctionPtr(sde));

        if (!require(parent_holder->record({ 0.4, 0.9, 0.1 }, "rand") &&
                         approx_equal(sde->generate(), 0.8) &&
                         approx_equal(sde->get_function("rand")->generate(), 0.5),
                     "Same-name 2-arg record(..., 'rand') must update SdeFFunction itself") ||
            !require(parent_holder->record({ 0.3, 0.9, 0.1 }, nullptr, nullptr, "rand") &&
                         approx_equal(sde->generate(), 0.7),
                     "Same-name 4-arg record(..., 'rand') must update SdeFFunction itself")) {
            return false;
        }
        if (!require_throws<std::logic_error>(
                [&]() { (void)sde->record({ 0.25 }, "rand"); },
                "2-arg sde->record({0.25}, 'rand') when named 'rand' must throw std::logic_error") ||
            !require_throws<std::logic_error>(
                [&]() { (void)sde->record({ 0.25 }, nullptr, nullptr, "rand"); },
                "4-arg sde->record({0.25}, ..., 'rand') when named 'rand' must throw std::logic_error")) {
            return false;
        }
        if (!require(sde->get_function("rand")->record({ 0.25 }) &&
                         approx_equal(sde->generate(), 0.5) &&
                         sde->get_function("rand")->record({ 0.5 }, nullptr, nullptr) &&
                         approx_equal(sde->generate(), 0.7),
                     "Explicit sde->get_function('rand')->record(...) must update inner rand child")) {
            return false;
        }
    }

    // 4b. Legacy SdeFFunction fixes: odd >= 3 validation, named record("rand"), end-to-end parity
    {
        auto sde_cfg = load_json_config(R"({
            "classname": "SdeFFunction",
            "rand": { "classname": "RealVariableFunction", "object": 0.5 },
            "number_of_parameters": 3
        })", "test_gf_sdef.json");
        auto sde = adef::make_and_setup_type<adef::SdeFFunction>(sde_cfg, pm);
        sde->record({ 0.4, 0.8, 0.2 });
        if (!require(sde->record({ 0.25 }, "rand") && !sde->record({ 0.25 }, "other"),
                     "SdeFFunction must route named record('rand') and return false on unknown")) {
            return false;
        }
        sde->prepare();
        // 0.4 + 0.25 * (0.8 - 0.2) = 0.55
        if (!require(approx_equal(sde->generate(), 0.55),
                     "SdeFFunction after named record('rand') expected 0.55")) {
            return false;
        }

        auto bad_sde_even = load_json_config(R"({
            "classname": "SdeFFunction",
            "rand": { "classname": "RealConstantFunction", "object": 0.5 },
            "number_of_parameters": 2
        })", "test_gf_sdef_even.json");
        auto bad_sde_zero = load_json_config(R"({
            "classname": "SdeFFunction",
            "rand": { "classname": "RealConstantFunction", "object": 0.5 },
            "number_of_parameters": 0
        })", "test_gf_sdef_zero.json");
        if (!require_throws<std::invalid_argument>(
                [&]() { sde->setup(bad_sde_even, pm); },
                "SdeFFunction even number_of_parameters must throw std::invalid_argument") ||
            !require_throws<std::invalid_argument>(
                [&]() { sde->setup(bad_sde_zero, pm); },
                "SdeFFunction zero number_of_parameters must throw std::invalid_argument")) {
            return false;
        }
        if (!require(approx_equal(sde->generate(), 0.55),
                     "Failed SdeFFunction::setup must preserve prior state")) {
            return false;
        }

        // End-to-end bit-exact equivalence between DifferentialCombinationFunction and SdeFFunction
        auto make_sde_f_cm = [](const std::string& cls, const std::string& scale_key) {
            return R"({
                "classname": "SdeFControlMechanism",
                "repair_policy": "fractional",
                "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
                "ControlParameter": {
                    "classname": "RealMultipleControlParameter",
                    "number_of_objects": 12,
                    "initial_value": {
                        "classname": "RealNormalDisFunction",
                        "mean": { "classname": "RealConstantFunction", "object": 0.5 },
                        "stddev": { "classname": "RealConstantFunction", "object": 0.15 }
                    }
                },
                "ControlFunction": {
                    "classname": "MultipleControlFunction",
                    "number_of_functions": 12,
                    "Function": {
                        "classname": ")" + cls + R"(",
                        ")" + scale_key + R"(": {
                            "classname": "RealNormalDisFunction",
                            "mean": { "classname": "RealConstantFunction", "object": 0.0 },
                            "stddev": { "classname": "RealConstantFunction", "object": 0.5 }
                        },
                        "number_of_parameters": 3
                    }
                },
                "ControlSelection": { "classname": "NonInfoControlSelection" },
                "ControlUpdate": [ { "classname": "SdeFControlUpdate" } ]
            })";
        };
        const std::string sde_cr = R"({
            "classname": "RealControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
            "ControlParameter": { "classname": "RealMultipleControlParameter", "number_of_objects": 12 },
            "ControlFunction": {
                "classname": "SingleControlFunction",
                "Function": {
                    "classname": "RealNormalDisFunction",
                    "mean": { "classname": "RealConstantFunction", "object": 0.5 },
                    "stddev": { "classname": "RealConstantFunction", "object": 0.15 }
                }
            },
            "ControlSelection": { "classname": "NonInfoControlSelection" },
            "ControlUpdate": []
        })";

        const auto out_legacy = run_repo(
            build_repo_json("SDE_legacy", "Sphere", make_sde_f_cm("SdeFFunction", "rand"), sde_cr),
            "test_gf_sde_legacy.json", pm, 2026u);
        const auto out_gen = run_repo(
            build_repo_json("SDE_gen", "Sphere", make_sde_f_cm("DifferentialCombinationFunction", "scale"), sde_cr),
            "test_gf_sde_gen.json", pm, 2026u);
        if (!require(outcomes_bit_exact(out_legacy, out_gen),
                     "DifferentialCombinationFunction must be bit-exact equivalent to SdeFFunction")) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// 5. Hardened setup() validation & atomic reset across legacy Functions
// ============================================================================
bool test_child_prototype_validation(adef::PrototypeManager pm)
{
    for (const std::string& child : { R"({})", R"({"classname":false})", R"({"classname":""})",
                                      R"({"classname":"UnregisteredFunction"})",
                                      R"({"classname":"RealMedianFunction"})" }) {
        auto required = load_json_config(R"({
            "object": { "classname": "RealVariableFunction" },
            "candidate": )" + child + R"(,
            "probability": { "classname": "RealVariableFunction" }
        })", "test_gf_required_child.json");
        auto optional = load_json_config(R"({
            "min": { "classname": "RealVariableFunction" },
            "max": { "classname": "RealVariableFunction" },
            "lower_bound": )" + child + "}", "test_gf_optional_child.json");
        auto controlled = load_json_config(
            R"({"object":[)" + child + "]}", "test_gf_controlled_child.json");
        if (!require_throws<std::invalid_argument>(
                [&]() { adef::RealProbabilisticSwitchFunction().setup(required, pm); },
                "Invalid required child " + child) ||
            !require_throws<std::invalid_argument>(
                [&]() { adef::ExtremumRatioFunction().setup(optional, pm); },
                "Invalid optional child " + child) ||
            !require_throws<std::invalid_argument>(
                [&]() { adef::RealControlRandomSelectionFunction().setup(controlled, pm); },
                "Invalid controlled object " + child)) {
            return false;
        }
    }

    pm.register_type("SpyRealFunction", std::make_shared<SpyRealFunction>());
    const auto before = SpyRealFunction::global_setup_count();
    auto wrong_type = load_json_config(R"({
        "learning_period": 2,
        "object": { "classname": "SpyRealFunction" }
    })", "test_gf_wrong_prototype.json");
    return require_throws<std::invalid_argument>(
               [&]() { adef::IntegerLearningPeriodFunction().setup(wrong_type, pm); },
               "An integer learning period must reject a real child") &&
           require_throws<std::invalid_argument>(
               [&]() { adef::IntegerControlConstantFunction().setup(wrong_type, pm); },
               "A real prototype cannot supply an integer function") &&
           require(SpyRealFunction::global_setup_count() == before,
                   "An incompatible prototype must never run setup");
}

bool test_boolean_controlled_objects(adef::PrototypeManager pm)
{
    auto yes = load_json_config(R"({"object":true})", "test_gf_bool_true.json");
    auto no = load_json_config(R"({"object":false})", "test_gf_bool_false.json");
    auto choices = load_json_config(R"({"object":[true]})", "test_gf_bool_choices.json");
    auto numeric = load_json_config(R"({"object":1})", "test_gf_bool_number.json");
    adef::ConstantFunction<bool> constant;
    adef::VariableFunction<bool> variable;
    adef::RandomSelectionFunction<bool> selection;
    constant.setup(yes, pm);
    variable.setup(no, pm);
    selection.setup(choices, pm);
    auto repos = std::make_shared<TestRepository>();
    repos->set_random(std::make_shared<adef::Random>(42u));
    selection.init(repos);

    // UniformDisFunction instantiation over bool and narrow integral types (int8_t / uint8_t / char)
    pm.register_type("BoolConstantFunction", std::make_shared<adef::ConstantFunction<bool>>());
    auto bool_uni_cfg = load_json_config(R"({
        "lower_bound": { "classname": "BoolConstantFunction", "object": false },
        "upper_bound": { "classname": "BoolConstantFunction", "object": true }
    })", "test_gf_bool_uni.json");
    adef::UniformDisFunction<bool> bool_uni;
    bool_uni.setup(bool_uni_cfg, pm);
    bool_uni.init(repos);
    bool_uni.prepare();
    bool saw_false = false;
    bool saw_true = false;
    for (int i = 0; i < 32; ++i) {
        const bool drawn = bool_uni.generate();
        saw_false = saw_false || !drawn;
        saw_true = saw_true || drawn;
    }

    adef::UniformDisFunction<std::int8_t> i8_uni;
    adef::UniformDisFunction<std::uint8_t> u8_uni;
    adef::UniformDisFunction<char> char_uni;
    i8_uni.init(repos);
    u8_uni.init(repos);
    char_uni.init(repos);
    const std::int8_t i8_val = i8_uni.generate();
    const std::uint8_t u8_val = u8_uni.generate();
    const char c_val = char_uni.generate();

    return require_throws<std::invalid_argument>(
               [&]() { constant.setup(numeric, pm); }, "Boolean objects must reject integers") &&
           require(constant.generate() && !variable.generate() && selection.generate(),
                   "Boolean templates must preserve JSON true and false") &&
           require(saw_false && saw_true,
                   "UniformDisFunction<bool> over [false, true] must sample both false and true") &&
           require(i8_val >= 0 && i8_val <= 1 && u8_val <= 1u && c_val >= 0 && c_val <= 1,
                   "UniformDisFunction over narrow integral types must sample within [0, 1]");
}

bool test_legacy_function_setup_hardening(const adef::PrototypeManager& pm)
{
    auto repos = std::make_shared<TestRepository>();
    repos->set_random(std::make_shared<adef::Random>(555u));

    // 5a. NormalDisFunction: repeated setup() replaces children; invalid child preserves state
    {
        auto cfg1 = load_json_config(R"({
            "classname": "RealNormalDisFunction",
            "mean": { "classname": "RealConstantFunction", "object": 1.0 },
            "stddev": { "classname": "RealConstantFunction", "object": 0.0 }
        })", "test_gf_norm_1.json");
        auto cfg2 = load_json_config(R"({
            "classname": "RealNormalDisFunction",
            "mean": { "classname": "RealConstantFunction", "object": 5.0 },
            "stddev": { "classname": "RealConstantFunction", "object": 0.0 }
        })", "test_gf_norm_2.json");
        auto bad_cfg = load_json_config(R"({
            "classname": "RealNormalDisFunction",
            "mean": { "classname": "IntegerConstantFunction", "object": 2 },
            "stddev": { "classname": "RealConstantFunction", "object": 0.1 }
        })", "test_gf_norm_bad.json");

        auto fn = adef::make_and_setup_type<adef::RealNormalDisFunction>(cfg1, pm);
        fn->init(repos);
        fn->prepare();
        if (!require(approx_equal(fn->generate(), 1.0),
                     "NormalDisFunction initial setup expected 1.0")) {
            return false;
        }
        if (!require_throws<std::invalid_argument>(
                [&]() { fn->setup(bad_cfg, pm); },
                "NormalDisFunction incompatible child type must throw std::invalid_argument")) {
            return false;
        }
        fn->prepare();
        if (!require(approx_equal(fn->generate(), 1.0),
                     "Failed NormalDisFunction::setup must preserve prior state")) {
            return false;
        }
        fn->setup(cfg2, pm);
        fn->init(repos);
        fn->prepare();
        if (!require(approx_equal(fn->generate(), 5.0) && fn->get_all_functions().size() == 2u,
                     "Repeated NormalDisFunction::setup must replace prior children")) {
            return false;
        }

        // NormalDisFunction invalid parameters (negative stddev, NaN/Inf mean or stddev)
        auto norm_var_cfg = load_json_config(R"({
            "classname": "RealNormalDisFunction",
            "mean": { "classname": "RealVariableFunction", "object": 0.0 },
            "stddev": { "classname": "RealVariableFunction", "object": 0.0 }
        })", "test_gf_norm_var.json");
        auto norm_var = adef::make_and_setup_type<adef::RealNormalDisFunction>(norm_var_cfg, pm);
        norm_var->init(repos);
        const std::vector<std::pair<double, double>> bad_norm = {
            { 0.0, -0.1 },
            { std::numeric_limits<double>::quiet_NaN(), 1.0 },
            { 0.0, std::numeric_limits<double>::quiet_NaN() },
            { std::numeric_limits<double>::infinity(), 1.0 },
            { 0.0, std::numeric_limits<double>::infinity() }
        };
        for (const auto& np : bad_norm) {
            norm_var->record({ np.first }, "mean");
            norm_var->record({ np.second }, "stddev");
            norm_var->prepare();
            if (!require_throws<std::invalid_argument>(
                    [&]() { (void)norm_var->generate(); },
                    "NormalDisFunction invalid mean/stddev must throw std::invalid_argument")) {
                return false;
            }
        }
    }

    // 5b. CauchyDisFunction: repeated setup(), invalid child type, invalid distribution params
    {
        auto cfg1 = load_json_config(R"({
            "classname": "RealCauchyDisFunction",
            "location": { "classname": "RealConstantFunction", "object": 0.0 },
            "scale": { "classname": "RealConstantFunction", "object": 1.0 }
        })", "test_gf_cauchy_1.json");
        auto cfg2 = load_json_config(R"({
            "classname": "RealCauchyDisFunction",
            "location": { "classname": "RealConstantFunction", "object": 100.0 },
            "scale": { "classname": "RealConstantFunction", "object": 0.001 }
        })", "test_gf_cauchy_2.json");
        auto bad_cfg = load_json_config(R"({
            "classname": "RealCauchyDisFunction",
            "location": { "classname": "RealConstantFunction", "object": 0.0 },
            "scale": { "classname": "IntegerConstantFunction", "object": 1 }
        })", "test_gf_cauchy_bad.json");

        auto fn = adef::make_and_setup_type<adef::RealCauchyDisFunction>(cfg1, pm);
        fn->init(repos);
        if (!require_throws<std::invalid_argument>(
                [&]() { fn->setup(bad_cfg, pm); },
                "CauchyDisFunction incompatible scale type must throw std::invalid_argument")) {
            return false;
        }
        fn->setup(cfg2, pm);
        fn->init(repos);
        fn->prepare();
        if (!require(fn->get_all_functions().size() == 2u &&
                         approx_equal(fn->get_function("location")->generate(), 100.0),
                     "Repeated CauchyDisFunction::setup must replace prior children")) {
            return false;
        }

        // CauchyDisFunction invalid parameters (scale <= 0, NaN/Inf)
        auto cauchy_var_cfg = load_json_config(R"({
            "classname": "RealCauchyDisFunction",
            "location": { "classname": "RealVariableFunction", "object": 0.0 },
            "scale": { "classname": "RealVariableFunction", "object": 1.0 }
        })", "test_gf_cauchy_var.json");
        auto cauchy_var = adef::make_and_setup_type<adef::RealCauchyDisFunction>(cauchy_var_cfg, pm);
        cauchy_var->init(repos);
        const std::vector<std::pair<double, double>> bad_cauchy = {
            { 0.0, 0.0 },
            { 0.0, -1.0 },
            { std::numeric_limits<double>::quiet_NaN(), 1.0 },
            { 0.0, std::numeric_limits<double>::quiet_NaN() },
            { std::numeric_limits<double>::infinity(), 1.0 },
            { 0.0, std::numeric_limits<double>::infinity() }
        };
        for (const auto& cp : bad_cauchy) {
            cauchy_var->record({ cp.first }, "location");
            cauchy_var->record({ cp.second }, "scale");
            cauchy_var->prepare();
            if (!require_throws<std::invalid_argument>(
                    [&]() { (void)cauchy_var->generate(); },
                    "CauchyDisFunction invalid location/scale must throw std::invalid_argument")) {
                return false;
            }
        }
    }

    // 5c. UniformDisFunction (Real & Integer): repeated setup(), invalid child, generate() interval guards
    {
        auto u_cfg1 = load_json_config(R"({
            "classname": "RealUniformDisFunction",
            "lower_bound": { "classname": "RealVariableFunction", "object": 0.0 },
            "upper_bound": { "classname": "RealVariableFunction", "object": 1.0 }
        })", "test_gf_uni_1.json");
        auto u_cfg2 = load_json_config(R"({
            "classname": "RealUniformDisFunction",
            "lower_bound": { "classname": "RealVariableFunction", "object": 10.0 },
            "upper_bound": { "classname": "RealVariableFunction", "object": 11.0 }
        })", "test_gf_uni_2.json");
        auto u_bad = load_json_config(R"({
            "classname": "RealUniformDisFunction",
            "lower_bound": { "classname": "IntegerConstantFunction", "object": 0 },
            "upper_bound": { "classname": "RealConstantFunction", "object": 1.0 }
        })", "test_gf_uni_bad.json");

        auto ufn = adef::make_and_setup_type<adef::RealUniformDisFunction>(u_cfg1, pm);
        ufn->init(repos);
        if (!require_throws<std::invalid_argument>(
                [&]() { ufn->setup(u_bad, pm); },
                "RealUniformDisFunction incompatible child must throw std::invalid_argument")) {
            return false;
        }
        ufn->setup(u_cfg2, pm);
        ufn->init(repos);
        ufn->prepare();
        const double v = ufn->generate();
        if (!require(ufn->get_all_functions().size() == 2u && v >= 10.0 && v < 11.0,
                     "Repeated RealUniformDisFunction::setup must replace prior children")) {
            return false;
        }

        // Equal bounds returns lower_bound
        ufn->record({ 4.5 }, "lower_bound");
        ufn->record({ 4.5 }, "upper_bound");
        ufn->prepare();
        if (!require(ufn->generate() == 4.5,
                     "RealUniformDisFunction equal bounds must return lower_bound")) {
            return false;
        }

        // Inverted, NaN, Inf, overflowing span must throw std::invalid_argument
        const std::vector<std::pair<double, double>> bad_intervals = {
            { 5.0, 2.0 },
            { std::numeric_limits<double>::quiet_NaN(), 1.0 },
            { 0.0, std::numeric_limits<double>::infinity() },
            { -1e308, 1e308 }
        };
        for (const auto& iv : bad_intervals) {
            ufn->record({ iv.first }, "lower_bound");
            ufn->record({ iv.second }, "upper_bound");
            ufn->prepare();
            if (!require_throws<std::invalid_argument>(
                    [&]() { (void)ufn->generate(); },
                    "RealUniformDisFunction invalid interval must throw std::invalid_argument")) {
                return false;
            }
        }

        // IntegerUniformDisFunction inverted bounds guard
        auto iu_cfg = load_json_config(R"({
            "classname": "IntegerUniformDisFunction",
            "lower_bound": { "classname": "IntegerVariableFunction", "object": 5 },
            "upper_bound": { "classname": "IntegerVariableFunction", "object": 2 }
        })", "test_gf_iuni.json");
        auto iufn = adef::make_and_setup_type<adef::IntegerUniformDisFunction>(iu_cfg, pm);
        iufn->init(repos);
        iufn->prepare();
        if (!require_throws<std::invalid_argument>(
                [&]() { (void)iufn->generate(); },
                "IntegerUniformDisFunction inverted bounds must throw std::invalid_argument")) {
            return false;
        }
    }

    // 5d. RandomSelectionFunction: repeated setup() replaces objects_; Control variant rejects incompatible type
    {
        auto rs_cfg1 = load_json_config(R"({
            "classname": "RealRandomSelectionFunction",
            "object": [ 1.0 ]
        })", "test_gf_rs_1.json");
        auto rs_cfg2 = load_json_config(R"({
            "classname": "RealRandomSelectionFunction",
            "object": [ 9.0 ]
        })", "test_gf_rs_2.json");
        auto rs = adef::make_and_setup_type<adef::RealRandomSelectionFunction>(rs_cfg1, pm);
        rs->init(repos);
        rs->setup(rs_cfg2, pm);
        rs->init(repos);
        for (int i = 0; i < 20; ++i) {
            if (!require(rs->generate() == 9.0,
                         "Repeated RandomSelectionFunction::setup must replace (not append) objects")) {
                return false;
            }
        }

        auto empty = load_json_config(R"({ "object": [] })", "test_gf_rs_empty.json");
        if (!require_throws<std::invalid_argument>(
                [&]() { rs->setup(empty, pm); }, "Random selection must reject empty arrays") ||
            !require(rs->generate() == 9.0, "Empty array must preserve the previous selection")) {
            return false;
        }

        auto rs_ctrl_ok = load_json_config(R"({
            "classname": "RealControlRandomSelectionFunction",
            "object": [ { "classname": "RealConstantFunction", "object": 3.0 } ]
        })", "test_gf_rs_ctrl_ok.json");
        auto rs_ctrl_bad = load_json_config(R"({
            "classname": "RealControlRandomSelectionFunction",
            "object": [ { "classname": "IntegerConstantFunction", "object": 3 } ]
        })", "test_gf_rs_ctrl_bad.json");
        auto rs_ctrl = adef::make_and_setup_type<adef::RealControlRandomSelectionFunction>(
            rs_ctrl_ok, pm);
        rs_ctrl->init(repos);
        if (!require_throws<std::invalid_argument>(
                [&]() { rs_ctrl->setup(rs_ctrl_bad, pm); },
                "RealControlRandomSelectionFunction incompatible element must throw std::invalid_argument")) {
            return false;
        }
        if (!require(approx_equal(rs_ctrl->generate()->generate(), 3.0),
                     "Failed RandomSelectionFunction::setup must preserve prior objects")) {
            return false;
        }
    }

    // 5e. LearningPeriodFunction & MedianFunction: fail-fast on incompatible object type
    //     or invalid integer period/capacity formats while preserving prior state and explicit 0
    {
        auto lp_ok = load_json_config(R"({
            "classname": "RealLearningPeriodFunction",
            "learning_period": 5,
            "object": { "classname": "RealConstantFunction", "object": 0.6 }
        })", "test_gf_lp_ok.json");
        auto lp_bad = load_json_config(R"({
            "classname": "RealLearningPeriodFunction",
            "learning_period": 5,
            "object": { "classname": "IntegerConstantFunction", "object": 6 }
        })", "test_gf_lp_bad.json");
        auto lp = adef::make_and_setup_type<adef::RealLearningPeriodFunction>(lp_ok, pm);
        if (!require_throws<std::invalid_argument>(
                [&]() { lp->setup(lp_bad, pm); },
                "RealLearningPeriodFunction incompatible object must throw std::invalid_argument")) {
            return false;
        }
        if (!require(approx_equal(lp->generate(), 0.6),
                     "Failed LearningPeriodFunction::setup must preserve prior state")) {
            return false;
        }

        for (const std::string& bad_lp : { "0.5", "0.0", "-1", "4294967296", "\"5\"", "true", "null" }) {
            auto bad_lp_cfg = load_json_config(
                R"({
                    "classname": "RealLearningPeriodFunction",
                    "learning_period": )" + bad_lp + R"(,
                    "object": { "classname": "RealConstantFunction", "object": 0.9 }
                })",
                "test_gf_lp_bad_num.json");
            if (!require_throws<std::invalid_argument>(
                    [&]() { lp->setup(bad_lp_cfg, pm); },
                    "RealLearningPeriodFunction invalid learning_period " + bad_lp +
                        " must throw std::invalid_argument") ||
                !require(lp->learning_period() == 5u && approx_equal(lp->generate(), 0.6),
                         "Failed LearningPeriodFunction::setup must preserve prior period and object")) {
                return false;
            }
        }

        auto lp_zero_cfg = load_json_config(R"({
            "classname": "RealLearningPeriodFunction",
            "learning_period": 0,
            "object": { "classname": "RealConstantFunction", "object": 0.25 }
        })", "test_gf_lp_zero.json");
        lp->setup(lp_zero_cfg, pm);
        if (!require(lp->learning_period() == 0u && approx_equal(lp->generate(), 0.25),
                     "Explicit integer learning_period=0 must remain permitted")) {
            return false;
        }

        auto med_ok = load_json_config(R"({
            "classname": "IntegerMedianFunction",
            "storage_size": 4,
            "initial_value": 12
        })", "test_gf_med_ok.json");
        auto med = adef::make_and_setup_type<adef::IntegerMedianFunction>(med_ok, pm);
        for (const std::string& bad_sz : { "0.5", "-1", "4294967296", "\"4\"", "true", "null" }) {
            auto bad_med_sz = load_json_config(
                R"({
                    "classname": "IntegerMedianFunction",
                    "storage_size": )" + bad_sz + R"(,
                    "initial_value": 99
                })",
                "test_gf_med_bad_sz.json");
            if (!require_throws<std::invalid_argument>(
                    [&]() { med->setup(bad_med_sz, pm); },
                    "IntegerMedianFunction invalid storage_size " + bad_sz +
                        " must throw std::invalid_argument") ||
                !require(med->number_of_parameters() == 4u && med->generate() == 12,
                         "Failed MedianFunction::setup must preserve prior storage_size and value")) {
                return false;
            }
        }
        for (const std::string& bad_init : { "1.5", "2147483648", "\"12\"", "true", "null" }) {
            auto bad_med_init = load_json_config(
                R"({
                    "classname": "IntegerMedianFunction",
                    "storage_size": 2,
                    "initial_value": )" + bad_init + R"(
                })",
                "test_gf_med_bad_init.json");
            if (!require_throws<std::invalid_argument>(
                    [&]() { med->setup(bad_med_init, pm); },
                    "IntegerMedianFunction invalid initial_value " + bad_init +
                        " must throw std::invalid_argument") ||
                !require(med->number_of_parameters() == 4u && med->generate() == 12,
                         "Failed MedianFunction::setup must preserve prior state on bad initial_value")) {
                return false;
            }
        }
        auto med_zero = load_json_config(R"({
            "classname": "IntegerMedianFunction",
            "storage_size": 0,
            "initial_value": 7
        })", "test_gf_med_zero.json");
        med->setup(med_zero, pm);
        med->record({ 99 });
        med->consolidate();
        if (!require(med->number_of_parameters() == 0u && med->generate() == 7,
                     "Explicit integer storage_size=0 must remain a safe no-op")) {
            return false;
        }
    }

    // 5f. ConstantFunction & VariableFunction Control-valued validation + null VariableFunction safety
    {
        auto c_ok = load_json_config(R"({
            "classname": "RealControlConstantFunction",
            "object": { "classname": "RealConstantFunction", "object": 2.5 }
        })", "test_gf_const_ok.json");
        auto c_bad = load_json_config(R"({
            "classname": "RealControlConstantFunction",
            "object": { "classname": "IntegerConstantFunction", "object": 2 }
        })", "test_gf_const_bad.json");
        auto cf = adef::make_and_setup_type<adef::RealControlConstantFunction>(c_ok, pm);
        if (!require_throws<std::invalid_argument>(
                [&]() { cf->setup(c_bad, pm); },
                "RealControlConstantFunction incompatible object must throw std::invalid_argument")) {
            return false;
        }
        if (!require(cf->generate() && approx_equal(cf->generate()->generate(), 2.5),
                     "Failed ConstantFunction::setup must preserve prior state")) {
            return false;
        }

        // VariableFunction omitted/null object on Control-valued variant must not crash
        auto v_null = load_json_config(R"({
            "classname": "RealControlVariableFunction"
        })", "test_gf_var_null.json");
        auto vf = adef::make_and_setup_type<adef::RealControlVariableFunction>(v_null, pm);
        if (!require(vf && vf->generate() == nullptr,
                     "RealControlVariableFunction with omitted object must safely yield nullptr")) {
            return false;
        }
        auto v_ok = load_json_config(R"({
            "classname": "RealControlVariableFunction",
            "object": { "classname": "RealConstantFunction", "object": 7.5 }
        })", "test_gf_var_ok.json");
        auto v_bad = load_json_config(R"({
            "classname": "RealControlVariableFunction",
            "object": { "classname": "IntegerConstantFunction", "object": 7 }
        })", "test_gf_var_bad.json");
        vf->setup(v_ok, pm);
        if (!require_throws<std::invalid_argument>(
                [&]() { vf->setup(v_bad, pm); },
                "RealControlVariableFunction incompatible object must throw std::invalid_argument")) {
            return false;
        }
        if (!require(vf->generate() && approx_equal(vf->generate()->generate(), 7.5),
                     "Failed VariableFunction::setup must preserve prior state")) {
            return false;
        }

        // Arithmetic validation for Integer/Real ConstantFunction, VariableFunction, RandomSelectionFunction
        auto ic_ok = load_json_config(R"({ "classname": "IntegerConstantFunction", "object": 11 })",
                                      "test_gf_ic_ok.json");
        auto ic = adef::make_and_setup_type<adef::IntegerConstantFunction>(ic_ok, pm);
        for (const std::string& bad_val : { "1.5", "2147483648", "-2147483649", "\"11\"", "true", "null" }) {
            auto bad_ic = load_json_config(
                R"({ "classname": "IntegerConstantFunction", "object": )" + bad_val + R"( })",
                "test_gf_ic_bad.json");
            if (!require_throws<std::invalid_argument>(
                    [&]() { ic->setup(bad_ic, pm); },
                    "IntegerConstantFunction invalid value " + bad_val + " must throw std::invalid_argument") ||
                !require(ic->generate() == 11,
                         "Failed IntegerConstantFunction::setup must preserve prior state")) {
                return false;
            }
        }

        auto rc_ok = load_json_config(R"({ "classname": "RealConstantFunction", "object": 2.25 })",
                                      "test_gf_rc_ok.json");
        auto rc = adef::make_and_setup_type<adef::RealConstantFunction>(rc_ok, pm);
        for (const std::string& bad_val : { "\"2.25\"", "false", "null", "[]" }) {
            auto bad_rc = load_json_config(
                R"({ "classname": "RealConstantFunction", "object": )" + bad_val + R"( })",
                "test_gf_rc_bad.json");
            if (!require_throws<std::invalid_argument>(
                    [&]() { rc->setup(bad_rc, pm); },
                    "RealConstantFunction invalid value " + bad_val + " must throw std::invalid_argument") ||
                !require(approx_equal(rc->generate(), 2.25),
                         "Failed RealConstantFunction::setup must preserve prior state")) {
                return false;
            }
        }

        auto iv_ok = load_json_config(R"({ "classname": "IntegerVariableFunction", "object": 42 })",
                                      "test_gf_iv_ok.json");
        auto iv = adef::make_and_setup_type<adef::IntegerVariableFunction>(iv_ok, pm);
        auto iv_bad = load_json_config(R"({ "classname": "IntegerVariableFunction", "object": 3.7 })",
                                       "test_gf_iv_bad.json");
        if (!require_throws<std::invalid_argument>(
                [&]() { iv->setup(iv_bad, pm); },
                "IntegerVariableFunction float value must throw std::invalid_argument") ||
            !require(iv->generate() == 42,
                     "Failed IntegerVariableFunction::setup must preserve prior state")) {
            return false;
        }

        auto irs_ok = load_json_config(R"({ "classname": "IntegerRandomSelectionFunction", "object": [ 7 ] })",
                                       "test_gf_irs_ok.json");
        auto irs = adef::make_and_setup_type<adef::IntegerRandomSelectionFunction>(irs_ok, pm);
        irs->init(repos);
        auto irs_bad = load_json_config(R"({ "classname": "IntegerRandomSelectionFunction", "object": [ 1, 2.5 ] })",
                                        "test_gf_irs_bad.json");
        if (!require_throws<std::invalid_argument>(
                [&]() { irs->setup(irs_bad, pm); },
                "IntegerRandomSelectionFunction float element must throw std::invalid_argument") ||
            !require(irs->generate() == 7,
                     "Failed IntegerRandomSelectionFunction::setup must preserve prior state")) {
            return false;
        }

        // ControlledObject<shared_ptr<T>> must be nothrow move-constructible and move-assignable
        static_assert(
            std::is_nothrow_move_constructible_v<
                adef::ControlledObject<std::shared_ptr<adef::RealFunction>>>,
            "ControlledObject<shared_ptr<T>> must be nothrow move-constructible");
        static_assert(
            std::is_nothrow_move_assignable_v<
                adef::ControlledObject<std::shared_ptr<adef::RealFunction>>>,
            "ControlledObject<shared_ptr<T>> must be nothrow move-assignable");
    }

    // 5g. BaseFunction::get_function() safely skips nullptr child entries
    {
        auto root = std::make_shared<adef::RealConstantFunction>();
        auto child = std::make_shared<adef::RealConstantFunction>();
        child->set_function_name("target");
        root->add_function(adef::BaseFunction::BaseFunctionPtr{});
        root->add_function(adef::BaseFunction::BaseFunctionPtr(child));
        if (!require(root->get_function("target") == child &&
                         root->get_function("missing") == nullptr,
                     "BaseFunction::get_function must safely ignore nullptr entries")) {
            return false;
        }
    }

    return true;
}

} // namespace

int main()
{
    adef::PrototypeManager pm;
    adef::register_type(pm);

    bool ok = true;
    ok = test_fitness_guided_function(pm) && ok;
    ok = test_probabilistic_switch_function(pm) && ok;
    ok = test_switch_stochastic_parameters(pm) && ok;
    ok = test_switch_generation_window(pm) && ok;
    ok = test_composite_generation_window_and_nested_lp(pm) && ok;
    ok = test_extremum_ratio_function(pm) && ok;
    ok = test_differential_combination_function(pm) && ok;
    ok = test_legacy_function_setup_hardening(pm) && ok;
    ok = test_child_prototype_validation(pm) && ok;
    ok = test_boolean_controlled_objects(pm) && ok;

    if (!ok) {
        return 1;
    }

    std::cout << "All generalized Function and setup hardening tests passed." << std::endl;
    return 0;
}
