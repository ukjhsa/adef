#include <any>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "adef.h"
#include "Configuration.h"
#include "DECrossover.h"
#include "DEEnvironmentalSelection.h"
#include "DEMutation.h"
#include "DEReproduction.h"
#include "Evaluator.h"
#include "Evolution.h"
#include "Individual.h"
#include "Initializer.h"
#include "Parameters.h"
#include "Population.h"
#include "Problem.h"
#include "PrototypeManager.h"
#include "Random.h"
#include "ReflectiveRepair.h"
#include "Repository.h"
#include "Statistics.h"
#include "cm/BaseControlMechanism.h"
#include "cm/ControlMechanism.h"
#include "cm/IndirectControlMechanism.h"
#include "cm/SadeCrControlMechanism.h"
#include "cm/SdeFControlMechanism.h"
#include "cm/cf/func/Function.h"
#include "cm/cf/func/LearningPeriodFunction.h"
#include "cm/cf/func/MedianFunction.h"
#include "cm/cf/func/NormalDisFunction.h"
#include "cm/cf/func/RouletteWheelSelectionFunction.h"
#include "cm/cf/func/WeightedAverageFunction.h"
#include "cm/cu/ControlUpdate.h"

namespace {

bool require(bool condition, const std::string& message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << std::endl;
        return false;
    }
    return true;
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

    void set_evolution(std::shared_ptr<adef::Evolution> evo) { evolution_ = std::move(evo); }
    void set_problem(std::shared_ptr<adef::Problem> prob) { problem_ = std::move(prob); }
    void set_statistics(std::shared_ptr<adef::Statistics> stats) { statistics_ = std::move(stats); }
    void set_initializer(std::shared_ptr<adef::Initializer> init) { initializer_ = std::move(init); }
    void set_evaluator(std::shared_ptr<adef::Evaluator> eval) { evaluator_ = std::move(eval); }
    void set_population(std::shared_ptr<adef::Population> pop) { population_ = std::move(pop); }
    void set_offspring(std::shared_ptr<adef::Population> off) { offspring_ = std::move(off); }
    void set_reproduction(std::shared_ptr<adef::Reproduction> repro) { reproduction_ = std::move(repro); }
    void set_environmental_selection(std::shared_ptr<adef::EnvironmentalSelection> env_sel)
    {
        environmental_selection_ = std::move(env_sel);
    }
    void set_mutation(std::shared_ptr<adef::Mutation> mut) { mutation_ = std::move(mut); }
    void set_crossover(std::shared_ptr<adef::Crossover> cr) { crossover_ = std::move(cr); }
    void set_repair(std::shared_ptr<adef::Repair> rep) { repair_ = std::move(rep); }
    void set_random(std::shared_ptr<adef::Random> rng) { random_ = std::move(rng); }
};

std::shared_ptr<adef::Individual> make_individual(double fitness)
{
    auto ind = std::make_shared<adef::Individual>();
    ind->set_fitness_value(fitness);
    return ind;
}

std::shared_ptr<adef::Population> make_population_with_fitness(
    const std::vector<double>& fitnesses,
    const adef::PrototypeManager& pm,
    const std::string& tag)
{
    auto cfg = load_json_config(
        "{\"classname\":\"Population\",\"population_size\":" +
            std::to_string(fitnesses.size()) +
            ",\"Individual\":{\"classname\":\"Individual\"}}",
        "test_i36_pop_" + tag + ".json");
    auto pop = adef::make_and_setup_type<adef::Population>(cfg, pm);
    for (std::size_t idx = 0; idx < fitnesses.size(); ++idx) {
        pop->at(idx)->set_fitness_value(fitnesses[idx]);
    }
    return pop;
}

class CountingRandom : public adef::Random
{
public:
    explicit CountingRandom(SeedType seed_value) :
        adef::Random(seed_value),
        draw_count_(0)
    {
    }

    result_type next() override
    {
        ++draw_count_;
        return adef::Random::next();
    }

    std::size_t draw_count() const noexcept { return draw_count_; }

private:
    std::size_t draw_count_;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<CountingRandom>(*this);
    }
};

class SilentStatistics : public adef::Statistics
{
public:
    void output_statistics(const std::string&) const override {}

    void take_statistics(std::shared_ptr<const adef::Repository> repos) override
    {
        if (!repos || !repos->population() || repos->population()->population_size() == 0) {
            return;
        }
        adef::Statistics::take_statistics(repos);
    }

private:
    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<SilentStatistics>(*this);
    }
};

class TerminatingEvolution : public adef::Evolution
{
public:
    explicit TerminatingEvolution(unsigned int terminate_after_gen = 0) :
        terminate_after_gen_(terminate_after_gen)
    {
    }

protected:
    bool is_evolve_terminated(std::shared_ptr<const adef::Repository> repos) const override
    {
        if (terminate_after_gen_ == 0) {
            return false;
        }
        // terminate_after_gen_ == 1 means terminate immediately on initial population (before gen 1).
        if (terminate_after_gen_ == 1) {
            return true;
        }
        // Otherwise terminate once generation >= (terminate_after_gen_ - 1) has completed.
        unsigned int current_gen = 0;
        if (repos && repos->parameters()->contains("generation")) {
            current_gen = repos->parameters()->take_out<unsigned int>("generation");
        }
        return current_gen >= (terminate_after_gen_ - 1);
    }

private:
    unsigned int terminate_after_gen_;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<TerminatingEvolution>(*this);
    }
};

struct LifecycleTrace {
    std::vector<std::string> events;
    int prepare_gen_calls = 0;
    int prepare_ind_calls = 0;
    int generate_calls = 0;
    int select_calls = 0;
    int consolidate_calls = 0;
    std::vector<bool> scope_active_during_consolidate;
};

class TracingControlMechanism : public adef::ControlMechanism<double>
{
public:
    TracingControlMechanism(std::string label,
                            std::shared_ptr<LifecycleTrace> trace,
                            double value = 0.5) :
        label_(std::move(label)),
        trace_(std::move(trace)),
        value_(value)
    {
    }

    void setup(const adef::Configuration&, const adef::PrototypeManager&) override {}
    void init(std::shared_ptr<adef::Repository>) override {}

    double generate(std::shared_ptr<adef::Repository> repos) override
    {
        if (trace_) {
            ++trace_->generate_calls;
            const auto gen = repos->parameters()->take_out<unsigned int>("generation");
            const auto idx = repos->parameters()->take_out<std::size_t>("target_index");
            trace_->events.push_back(label_ + ":gen" + std::to_string(gen) +
                                     ":generate:" + std::to_string(idx));
        }
        return value_;
    }

    void select(std::shared_ptr<adef::Repository> repos) override
    {
        if (trace_) {
            ++trace_->select_calls;
            const auto gen = repos->parameters()->take_out<unsigned int>("generation");
            const auto idx = repos->parameters()->take_out<std::size_t>("target_index");
            trace_->events.push_back(label_ + ":gen" + std::to_string(gen) +
                                     ":select:" + std::to_string(idx));
        }
    }

    void prepare(std::shared_ptr<adef::Repository> repos) override
    {
        prepare_individual(repos);
    }

    void prepare_generation(std::shared_ptr<adef::Repository> repos) override
    {
        if (trace_) {
            ++trace_->prepare_gen_calls;
            const auto gen = repos->parameters()->take_out<unsigned int>("generation");
            trace_->events.push_back(label_ + ":gen" + std::to_string(gen) + ":prepare_gen");
        }
    }

    void prepare_individual(std::shared_ptr<adef::Repository> repos) override
    {
        if (trace_) {
            ++trace_->prepare_ind_calls;
            const auto gen = repos->parameters()->take_out<unsigned int>("generation");
            const auto idx = repos->parameters()->take_out<std::size_t>("target_index");
            trace_->events.push_back(label_ + ":gen" + std::to_string(gen) +
                                     ":prepare_ind:" + std::to_string(idx));
        }
    }

    void consolidate(std::shared_ptr<adef::Repository> repos) override
    {
        if (trace_) {
            ++trace_->consolidate_calls;
            trace_->scope_active_during_consolidate.push_back(
                repos->has_read_only_population_scope());
            const auto gen = repos->parameters()->take_out<unsigned int>("generation");
            trace_->events.push_back(label_ + ":gen" + std::to_string(gen) + ":consolidate");
        }
    }

private:
    std::string label_;
    std::shared_ptr<LifecycleTrace> trace_;
    double value_;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<TracingControlMechanism>(*this);
    }
};

// Stateful schedule/decay function that advances strictly on consolidate(), never on prepare().
class StepDecayRealFunction : public adef::RealFunction
{
public:
    StepDecayRealFunction(double initial_val = 0.9,
                          double step_delta = 0.1,
                          std::shared_ptr<int> prepare_counter = nullptr,
                          std::shared_ptr<int> consolidate_counter = nullptr) :
        initial_val_(initial_val),
        step_delta_(step_delta),
        step_(0),
        prepare_counter_(std::move(prepare_counter)),
        consolidate_counter_(std::move(consolidate_counter))
    {
    }

    void setup(const adef::Configuration&, const adef::PrototypeManager&) override {}

    double generate() override
    {
        return initial_val_ - static_cast<double>(step_) * step_delta_;
    }

    bool record(const std::vector<std::any>&,
                const std::string& = "") override
    {
        return true;
    }

    bool record(const std::vector<std::any>&,
                std::shared_ptr<const adef::Individual>,
                std::shared_ptr<const adef::Individual>,
                const std::string& = "") override
    {
        return true;
    }

    void prepare() override
    {
        if (prepare_counter_) {
            ++(*prepare_counter_);
        }
    }

    void consolidate() override
    {
        ++step_;
        if (consolidate_counter_) {
            ++(*consolidate_counter_);
        }
    }

    unsigned int number_of_parameters() const override { return 0; }
    int step() const noexcept { return step_; }

private:
    double initial_val_;
    double step_delta_;
    int step_;
    std::shared_ptr<int> prepare_counter_;
    std::shared_ptr<int> consolidate_counter_;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<StepDecayRealFunction>(*this);
    }
};

// Post-selection ControlUpdate that reads parameter snapshot and checks population summary scope.
class PostSelectionInspectorUpdate : public adef::ControlUpdate
{
public:
    struct Observations {
        int calls = 0;
        std::vector<double> observed_param0;
        std::vector<bool> observed_scope_active;
        std::vector<double> observed_avg_fitness;
    };

    explicit PostSelectionInspectorUpdate(std::shared_ptr<Observations> obs) :
        obs_(std::move(obs))
    {
    }

    void setup(const adef::Configuration&, const adef::PrototypeManager&) override {}

    adef::UpdateScope update_scope() const override
    {
        return adef::UpdateScope::Generation;
    }

    adef::UpdatePhase update_phase() const override
    {
        return adef::UpdatePhase::PostSelection;
    }

    void update(std::shared_ptr<adef::Repository> repos,
                std::shared_ptr<adef::BaseControlParameter> base_parameter,
                std::shared_ptr<adef::BaseFunction>) const override
    {
        if (!obs_) {
            return;
        }
        ++obs_->calls;
        obs_->observed_scope_active.push_back(repos->has_read_only_population_scope());
        if (repos->population() && repos->population()->population_size() > 0) {
            obs_->observed_avg_fitness.push_back(repos->population_fitness_summary().average);
        }
        auto param = std::dynamic_pointer_cast<adef::ControlParameter<double>>(base_parameter);
        if (param && param->number_of_objects() > 0) {
            obs_->observed_param0.push_back(param->load(0));
        }
    }

private:
    std::shared_ptr<Observations> obs_;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<PostSelectionInspectorUpdate>(*this);
    }
};

// Custom ControlFunction that returns a leaf dynamically without declaring it in
// for_each_controlled_function(), exercising IndirectControlMechanism::consolidate()'s
// fallback discovery via cm_->for_each_generated_object().
class DynamicLeafControlFunction : public adef::RealControlFunction
{
public:
    explicit DynamicLeafControlFunction(std::shared_ptr<adef::RealFunction> leaf) :
        leaf_(std::move(leaf))
    {
    }

    void setup(const adef::Configuration&, const adef::PrototypeManager&) override {}

    std::shared_ptr<adef::RealFunction> generate() override
    {
        return leaf_;
    }

    unsigned int number_of_parameters() const override { return 0; }

private:
    std::shared_ptr<adef::RealFunction> leaf_;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<DynamicLeafControlFunction>(*this);
    }
};

// Helper to build a minimal end-to-end Repository wired with TracingControlMechanism for F.
std::shared_ptr<TestRepository> build_traced_evolution_repos(
    unsigned int max_generation,
    std::size_t pop_size,
    unsigned int terminate_after_gen,
    std::shared_ptr<LifecycleTrace> trace,
    const std::string& tag)
{
    adef::PrototypeManager pm;
    adef::register_type(pm);
    pm.register_type("TracingCM", std::make_shared<TracingControlMechanism>("F", trace, 0.5));
    pm.register_type("SilentStats", std::make_shared<SilentStatistics>());
    pm.register_type("TerminatingEvo", std::make_shared<TerminatingEvolution>(terminate_after_gen));

    auto evo_cfg = load_json_config(
        "{\"classname\":\"TerminatingEvo\",\"max_generation\":" + std::to_string(max_generation) + "}",
        "test_i36_evo_" + tag + ".json");
    auto evo = adef::make_and_setup_type<adef::Evolution>(evo_cfg, pm);

    auto prob_cfg = load_json_config(
        R"({"classname":"Sphere","dimension_of_decision_space":3})",
        "test_i36_prob_" + tag + ".json");
    auto prob = adef::make_and_setup_type<adef::Problem>(prob_cfg, pm);

    auto stats_cfg = load_json_config(
        R"({"classname":"SilentStats","item":[]})",
        "test_i36_stats_" + tag + ".json");
    auto stats = adef::make_and_setup_type<SilentStatistics>(stats_cfg, pm);

    auto init_cfg = load_json_config(
        R"({"classname":"Initializer"})",
        "test_i36_init_" + tag + ".json");
    auto initializer = adef::make_and_setup_type<adef::Initializer>(init_cfg, pm);

    auto eval_cfg = load_json_config(
        R"({"classname":"Evaluator"})",
        "test_i36_eval_" + tag + ".json");
    auto evaluator = adef::make_and_setup_type<adef::Evaluator>(eval_cfg, pm);

    auto pop_cfg = load_json_config(
        "{\"classname\":\"Population\",\"population_size\":" + std::to_string(pop_size) +
            ",\"Individual\":{\"classname\":\"Individual\"}}",
        "test_i36_pop_" + tag + ".json");
    auto pop = adef::make_and_setup_type<adef::Population>(pop_cfg, pm);

    auto mut_cfg = load_json_config(R"({
        "classname": "DEMutation",
        "DEVariantX": { "classname": "DERand" },
        "DEVariantY": { "classname": "DEVariantY", "number_of_difference_vector": 1 },
        "F": { "classname": "TracingCM" }
    })", "test_i36_mut_" + tag + ".json");
    auto mutation = adef::make_and_setup_type<adef::DEMutation>(mut_cfg, pm);

    auto cr_cfg = load_json_config(R"({
        "classname": "DECrossover",
        "DEVariantZ": { "classname": "DEBinomial" },
        "CR": {
            "classname": "RealControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
            "ControlParameter": { "classname": "RealSingleControlParameter" },
            "ControlFunction": {
                "classname": "SingleControlFunction",
                "Function": { "classname": "RealConstantFunction", "object": 0.5 }
            },
            "ControlSelection": { "classname": "NonInfoControlSelection" },
            "ControlUpdate": []
        }
    })", "test_i36_cr_" + tag + ".json");
    auto crossover = adef::make_and_setup_type<adef::DECrossover>(cr_cfg, pm);

    auto repos = std::make_shared<TestRepository>();
    repos->set_evolution(evo);
    repos->set_problem(prob);
    repos->set_statistics(stats);
    repos->set_initializer(initializer);
    repos->set_evaluator(evaluator);
    repos->set_population(pop);
    repos->set_reproduction(std::make_shared<adef::DEReproduction>());
    repos->set_environmental_selection(std::make_shared<adef::DEEnvironmentalSelection>());
    repos->set_mutation(mutation);
    repos->set_crossover(crossover);
    repos->set_repair(std::make_shared<adef::ReflectiveRepair>());

    repos->init(std::make_shared<adef::Random>(12345u));
    return repos;
}

// ============================================================================
// 1. Evolution::evolve() phase ordering, no G=0 bootstrap, and termination boundaries
// ============================================================================
bool test_evolution_phase_ordering_and_termination_boundaries()
{
    // 1a. max_generation == 0 -> zero prepare and zero consolidate calls
    {
        auto trace = std::make_shared<LifecycleTrace>();
        auto repos = build_traced_evolution_repos(0, 4, 0, trace, "max0");
        repos->evolution()->evolve(repos);
        if (!require(trace->prepare_gen_calls == 0 &&
                         trace->prepare_ind_calls == 0 &&
                         trace->generate_calls == 0 &&
                         trace->select_calls == 0 &&
                         trace->consolidate_calls == 0,
                     "max_generation=0 must execute zero prepare, select, and consolidate calls")) {
            return false;
        }
    }

    // 1b. Initial population already meets termination criterion -> zero prepare and zero consolidate calls
    {
        auto trace = std::make_shared<LifecycleTrace>();
        auto repos = build_traced_evolution_repos(5, 4, 1, trace, "term_init");
        repos->evolution()->evolve(repos);
        if (!require(trace->prepare_gen_calls == 0 &&
                         trace->prepare_ind_calls == 0 &&
                         trace->select_calls == 0 &&
                         trace->consolidate_calls == 0,
                     "Immediate termination before gen 1 must execute zero prepare and consolidate calls")) {
            return false;
        }
    }

    // 1c. Normal evolution for K = 3 generations (pop_size = 4):
    //     Strict ordering per generation: prepare_gen -> (prepare_ind, generate)*4 -> select*4 -> consolidate
    //     No G=0 consolidation, no post-termination prepare for G=4.
    {
        auto trace = std::make_shared<LifecycleTrace>();
        auto repos = build_traced_evolution_repos(3, 4, 0, trace, "normal3");
        repos->evolution()->evolve(repos);

        if (!require(trace->prepare_gen_calls == 3 &&
                         trace->prepare_ind_calls == 12 &&
                         trace->generate_calls == 12 &&
                         trace->select_calls == 12 &&
                         trace->consolidate_calls == 3,
                     "3-generation run must execute 3 prepare_gen, 12 prepare_ind/select, and 3 consolidate calls")) {
            return false;
        }

        std::vector<std::string> expected;
        for (unsigned int g = 1; g <= 3; ++g) {
            const std::string pfx = "F:gen" + std::to_string(g) + ":";
            expected.push_back(pfx + "prepare_gen");
            for (std::size_t i = 0; i < 4; ++i) {
                expected.push_back(pfx + "prepare_ind:" + std::to_string(i));
                expected.push_back(pfx + "generate:" + std::to_string(i));
            }
            for (std::size_t i = 0; i < 4; ++i) {
                expected.push_back(pfx + "select:" + std::to_string(i));
            }
            expected.push_back(pfx + "consolidate");
        }
        if (!require(trace->events == expected,
                     "Exact per-generation event sequence mismatch across 3 generations")) {
            return false;
        }
        for (bool scope_active : trace->scope_active_during_consolidate) {
            if (!require(scope_active,
                         "consolidate() must run inside an active ReadOnlyPopulationScope")) {
                return false;
            }
        }
    }

    // 1d. Early termination after generation 2 (max_generation = 10, terminate_after_gen = 3 => stops after gen 2):
    //     Gen 2 completes consolidate(); gen 3 NEVER runs prepare_generation() / prepare_individual().
    {
        auto trace = std::make_shared<LifecycleTrace>();
        auto repos = build_traced_evolution_repos(10, 4, 3, trace, "early2");
        repos->evolution()->evolve(repos);

        if (!require(trace->prepare_gen_calls == 2 &&
                         trace->prepare_ind_calls == 8 &&
                         trace->select_calls == 8 &&
                         trace->consolidate_calls == 2 &&
                         !trace->events.empty() &&
                         trace->events.back() == "F:gen2:consolidate",
                     "Early termination after gen 2 must finish gen 2 consolidate and never prepare gen 3")) {
            return false;
        }
    }

    // 1e. Empty population (pop_size = 0) safely skips both prepare and consolidate without throwing
    {
        auto trace = std::make_shared<LifecycleTrace>();
        auto repos = build_traced_evolution_repos(2, 0, 0, trace, "empty_pop");
        repos->evolution()->evolve(repos);
        if (!require(trace->prepare_gen_calls == 0 &&
                         trace->prepare_ind_calls == 0 &&
                         trace->consolidate_calls == 0,
                     "Empty population evolution must safely skip prepare and consolidate")) {
            return false;
        }
    }

    // 1f. SDE early termination: after stopping at gen 2, zero extra RNG draws happen for a non-existent gen 3
    {
        adef::PrototypeManager pm;
        adef::register_type(pm);
        pm.register_type("SilentStats", std::make_shared<SilentStatistics>());
        pm.register_type("TerminatingEvo2", std::make_shared<TerminatingEvolution>(3));

        auto evo_cfg = load_json_config(R"({"classname":"TerminatingEvo2","max_generation":10})",
                                        "test_i36_sde_evo.json");
        auto evo_cap = load_json_config(R"({"classname":"Evolution","max_generation":2})",
                                        "test_i36_sde_evo2.json");
        auto prob_cfg = load_json_config(R"({"classname":"Sphere","dimension_of_decision_space":3})",
                                         "test_i36_sde_prob.json");
        auto pop_cfg = load_json_config(
            R"({"classname":"Population","population_size":6,"Individual":{"classname":"Individual"}})",
            "test_i36_sde_pop.json");
        auto mut_cfg = load_json_config(R"({
            "classname": "DEMutation",
            "DEVariantX": { "classname": "DERand" },
            "DEVariantY": { "classname": "DEVariantY", "number_of_difference_vector": 1 },
            "F": {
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
                    "classname": "MultipleControlFunction",
                    "number_of_functions": 6,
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
                "ControlUpdate": [ { "classname": "SdeFControlUpdate" } ]
            }
        })", "test_i36_sde_mut.json");
        auto cr_cfg = load_json_config(R"({
            "classname": "DECrossover",
            "DEVariantZ": { "classname": "DEBinomial" },
            "CR": {
                "classname": "RealControlMechanism",
                "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
                "ControlParameter": { "classname": "RealSingleControlParameter" },
                "ControlFunction": {
                    "classname": "SingleControlFunction",
                    "Function": { "classname": "RealConstantFunction", "object": 0.5 }
                },
                "ControlSelection": { "classname": "NonInfoControlSelection" },
                "ControlUpdate": []
            }
        })", "test_i36_sde_cr.json");

        auto run_sde = [&](const adef::Configuration& ec) {
            auto r = std::make_shared<TestRepository>();
            r->set_evolution(adef::make_and_setup_type<adef::Evolution>(ec, pm));
            r->set_problem(adef::make_and_setup_type<adef::Problem>(prob_cfg, pm));
            r->set_statistics(std::make_shared<SilentStatistics>());
            r->set_initializer(std::make_shared<adef::Initializer>());
            r->set_evaluator(std::make_shared<adef::Evaluator>());
            r->set_population(adef::make_and_setup_type<adef::Population>(pop_cfg, pm));
            r->set_reproduction(std::make_shared<adef::DEReproduction>());
            r->set_environmental_selection(std::make_shared<adef::DEEnvironmentalSelection>());
            r->set_mutation(adef::make_and_setup_type<adef::DEMutation>(mut_cfg, pm));
            r->set_crossover(adef::make_and_setup_type<adef::DECrossover>(cr_cfg, pm));
            r->set_repair(std::make_shared<adef::ReflectiveRepair>());
            auto rng = std::make_shared<CountingRandom>(777u);
            r->init(rng);
            r->evolution()->evolve(r);
            return rng->draw_count();
        };

        const std::size_t draws_early = run_sde(evo_cfg);
        const std::size_t draws_exact = run_sde(evo_cap);
        if (!require(draws_early == draws_exact && draws_exact > 0,
                     "SDE early termination after gen 2 must consume the exact same RNG draws as max_generation=2")) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// 2. Stateful per-generation schedule/decay Function (standalone & in composite tree)
// ============================================================================
bool test_stateful_schedule_function_in_composite_tree()
{
    adef::PrototypeManager pm;
    adef::register_type(pm);

    auto prep_count = std::make_shared<int>(0);
    auto cons_count = std::make_shared<int>(0);
    pm.register_type("StepDecayFn",
                     std::make_shared<StepDecayRealFunction>(0.9, 0.1, prep_count, cons_count));

    // Wrap StepDecayFn as the mean of a zero-stddev NormalDisFunction inside a ControlMechanism
    auto cfg = load_json_config(R"({
        "classname": "RealControlMechanism",
        "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
        "ControlParameter": { "classname": "RealMultipleControlParameter", "number_of_objects": 4 },
        "ControlFunction": {
            "classname": "SingleControlFunction",
            "Function": {
                "classname": "RealNormalDisFunction",
                "mean": { "classname": "StepDecayFn" },
                "stddev": { "classname": "RealConstantFunction", "object": 0.0 }
            }
        },
        "ControlSelection": { "classname": "NonInfoControlSelection" },
        "ControlUpdate": []
    })", "test_i36_step_decay_cm.json");

    auto cm = adef::make_and_setup_type<adef::RealControlMechanism>(cfg, pm);
    auto repos = std::make_shared<TestRepository>();
    repos->set_random(std::make_shared<adef::Random>(55u));
    cm->init(repos);

    // Gen 1..3: each generation G must observe 0.9 - (G-1)*0.1 for ALL 4 individuals before
    // consolidate() advances the step for G+1.
    const std::vector<double> expected_by_gen = { 0.9, 0.8, 0.7 };
    for (unsigned int gen = 1; gen <= 3; ++gen) {
        repos->parameters()->store("generation", gen);
        cm->prepare_generation(repos);
        for (std::size_t idx = 0; idx < 4; ++idx) {
            repos->parameters()->store("target_index", idx);
            cm->prepare_individual(repos);
            const double val = cm->generate(repos);
            if (!require(approx_equal(val, expected_by_gen[gen - 1]),
                         "StepDecayFn in composite tree gen " + std::to_string(gen) +
                             " expected " + std::to_string(expected_by_gen[gen - 1]) +
                             ", got " + std::to_string(val))) {
                return false;
            }
        }
        if (!require(*cons_count == static_cast<int>(gen - 1),
                     "StepDecayFn must not consolidate before end of generation " + std::to_string(gen))) {
            return false;
        }
        cm->consolidate(repos);
        if (!require(*cons_count == static_cast<int>(gen),
                     "StepDecayFn must consolidate exactly once at end of generation " + std::to_string(gen))) {
            return false;
        }
    }

    if (!require(*prep_count == 3 && *cons_count == 3,
                 "Expected 3 prepare() and 3 consolidate() calls across 3 generations")) {
        return false;
    }

    return true;
}

// ============================================================================
// 3. Composite tree consistency (both nesting orders) & empty completed periods
// ============================================================================
bool test_composite_tree_consistency_and_empty_period_safety()
{
    adef::PrototypeManager pm;
    adef::register_type(pm);

    // 3a. NormalDisFunction(mean = LearningPeriodFunction(MedianFunction)) + empty completed period
    {
        auto cfg = load_json_config(R"({
            "classname": "RealNormalDisFunction",
            "mean": {
                "classname": "RealLearningPeriodFunction",
                "learning_period": 2,
                "object": {
                    "classname": "RealMedianFunction",
                    "storage_size": 10,
                    "initial_value": 0.4
                }
            },
            "stddev": { "classname": "RealConstantFunction", "object": 0.0 }
        })", "test_i36_comp_norm_lp_med.json");
        auto fn = adef::make_and_setup_type<adef::RealNormalDisFunction>(cfg, pm);
        auto repos = std::make_shared<TestRepository>();
        repos->set_random(std::make_shared<adef::Random>(101u));
        fn->init(repos);

        // Gen 1: prepare() syncs initial_value 0.4 without triggering consolidation
        fn->prepare();
        if (!require(approx_equal(fn->generate(), 0.4),
                     "Normal(LP(Median)) gen 1 must use initial_value 0.4")) {
            return false;
        }
        fn->get_function("mean")->record({ 0.8 }, "object");
        fn->get_function("mean")->record({ 1 }, "generation");
        fn->consolidate();

        // Gen 2: still 0.4 until gen 2 completes
        fn->prepare();
        if (!require(approx_equal(fn->generate(), 0.4),
                     "Normal(LP(Median)) gen 2 must still use 0.4 before LP completes")) {
            return false;
        }
        fn->get_function("mean")->record({ 0.8 }, "object");
        fn->get_function("mean")->record({ 2 }, "generation");
        fn->consolidate(); // G=2, 2%2==0 -> updates median to 0.8!

        // Gen 3: prepare() pulls consolidated 0.8 into NormalDisFunction!
        fn->prepare();
        if (!require(approx_equal(fn->generate(), 0.8),
                     "Normal(LP(Median)) gen 3 must observe consolidated median 0.8")) {
            return false;
        }

        // Empty completed period (gens 3 & 4 record nothing) -> end of gen 4 consolidates empty period safely
        fn->get_function("mean")->record({ 3 }, "generation");
        fn->consolidate();
        fn->get_function("mean")->record({ 4 }, "generation");
        fn->consolidate();
        fn->prepare();
        if (!require(approx_equal(fn->generate(), 0.8),
                     "Normal(LP(Median)) empty completed period must safely preserve prior median 0.8")) {
            return false;
        }
    }

    // 3b. Reverse nesting: LearningPeriodFunction(NormalDisFunction(mean = MedianFunction))
    {
        auto cfg = load_json_config(R"({
            "classname": "RealLearningPeriodFunction",
            "learning_period": 2,
            "object": {
                "classname": "RealNormalDisFunction",
                "mean": {
                    "classname": "RealMedianFunction",
                    "storage_size": 10,
                    "initial_value": 0.3
                },
                "stddev": { "classname": "RealConstantFunction", "object": 0.0 }
            }
        })", "test_i36_comp_lp_norm_med.json");
        auto lpf = adef::make_and_setup_type<adef::RealLearningPeriodFunction>(cfg, pm);
        auto repos = std::make_shared<TestRepository>();
        repos->set_random(std::make_shared<adef::Random>(102u));
        lpf->init(repos);

        // Gen 1: prepare() propagates through LearningPeriodFunction -> NormalDisFunction (syncing 0.3)
        // WITHOUT calling MedianFunction::consolidate().
        lpf->prepare();
        if (!require(approx_equal(lpf->generate(), 0.3),
                     "LP(Normal(Median)) gen 1 must use initial_value 0.3")) {
            return false;
        }
        auto inner_norm = lpf->get_function("object");
        inner_norm->get_function("mean")->record({ 0.75 });
        lpf->record({ 1 }, "generation");
        lpf->consolidate();

        // Gen 2: still 0.3 before LP=2 completes
        lpf->prepare();
        if (!require(approx_equal(lpf->generate(), 0.3),
                     "LP(Normal(Median)) gen 2 must stay 0.3 before LP completes")) {
            return false;
        }
        inner_norm->get_function("mean")->record({ 0.75 });
        lpf->record({ 2 }, "generation");
        lpf->consolidate(); // G=2 triggers Normal::consolidate() -> Median::consolidate() -> 0.75!

        // Gen 3: prepare() pulls 0.75 into NormalDisFunction!
        lpf->prepare();
        if (!require(approx_equal(lpf->generate(), 0.75),
                     "LP(Normal(Median)) gen 3 must observe consolidated 0.75")) {
            return false;
        }
    }

    // 3c. Standalone RouletteWheelSelectionFunction (NOT wrapped in LearningPeriodFunction):
    //     G=1 prepare() never wipes scores; consolidate() after G=1 select() applies weights;
    //     empty completed generation safely handles 0 records without NaN.
    {
        auto cfg = load_json_config(R"({
            "classname": "RealControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 10.0 },
            "ControlParameter": { "classname": "RealMultipleControlParameter", "number_of_objects": 4 },
            "ControlFunction": {
                "classname": "SingleControlFunction",
                "Function": {
                    "classname": "RealRouletteWheelSelectionFunction",
                    "scoring_function": { "classname": "SuccessScoringFunction" },
                    "score_size": 20,
                    "object": [1.0, 2.0]
                }
            },
            "ControlSelection": { "classname": "RealAllOffspringControlSelection" },
            "ControlUpdate": []
        })", "test_i36_standalone_rws.json");

        auto cm = adef::make_and_setup_type<adef::RealControlMechanism>(cfg, pm);
        auto repos = std::make_shared<TestRepository>();
        repos->set_random(std::make_shared<adef::Random>(303u));
        repos->set_population(make_population_with_fitness({ 10.0, 10.0, 10.0, 10.0 }, pm, "rws_p"));
        repos->set_offspring(make_population_with_fitness({ 10.0, 10.0, 10.0, 10.0 }, pm, "rws_o"));
        cm->init(repos);

        // Gen 1: prepare -> generate -> reward ONLY 2.0 -> select
        cm->prepare_generation(repos);
        bool saw_two = false;
        for (std::size_t i = 0; i < 4; ++i) {
            repos->parameters()->store("target_index", i);
            cm->prepare_individual(repos);
            const double val = cm->generate(repos);
            if (approx_equal(val, 2.0)) {
                repos->offspring()->at(i)->set_fitness_value(1.0); // win
                saw_two = true;
            }
            else {
                repos->offspring()->at(i)->set_fitness_value(20.0); // loss
            }
            cm->select(repos);
        }
        if (!require(saw_two, "Standalone RWS gen 1 setup expected at least one draw of 2.0")) {
            return false;
        }
        // Extra prepare_generation() before consolidate() must NOT wipe recorded scores!
        cm->prepare_generation(repos);
        // Now consolidate end of Gen 1: 2.0 has score 1.0, 1.0 has score 0.0
        cm->consolidate(repos);

        // Gen 2: multiple prepare_generation() calls must preserve learned weights (always draws 2.0)
        for (int trial = 0; trial < 20; ++trial) {
            cm->prepare_generation(repos);
            repos->parameters()->store("target_index", std::size_t{ 0 });
            cm->prepare_individual(repos);
            if (!require(approx_equal(cm->generate(repos), 2.0),
                         "Standalone RWS gen 2 must select winning candidate 2.0 across prepares")) {
                return false;
            }
        }

        // Empty completed period (no select() calls) -> consolidate() safely falls back to finite uniform draw
        cm->consolidate(repos);
        cm->prepare_generation(repos);
        repos->parameters()->store("target_index", std::size_t{ 0 });
        const double after_empty = cm->generate(repos);
        if (!require(std::isfinite(after_empty) &&
                         (approx_equal(after_empty, 1.0) || approx_equal(after_empty, 2.0)),
                     "Standalone RWS after empty completed period must remain finite and valid")) {
            return false;
        }
    }

    // 3d. WeightedAverageFunction empty completed period preserves prior value safely
    {
        auto cfg = load_json_config(R"({
            "classname": "WeightedAverageFunction",
            "scoring_function": { "classname": "ImprovedPercentageScoringFunction" },
            "object_size": 10,
            "initial_value": 0.65
        })", "test_i36_waf_empty.json");
        auto waf = adef::make_and_setup_type<adef::WeightedAverageFunction>(cfg, pm);
        waf->prepare();
        waf->consolidate();
        if (!require(approx_equal(waf->generate(), 0.65),
                     "WeightedAverageFunction empty completed period must preserve initial_value 0.65")) {
            return false;
        }
        waf->record({ 0.25 }, make_individual(10.0), make_individual(5.0));
        waf->prepare();
        if (!require(approx_equal(waf->generate(), 0.65),
                     "WeightedAverageFunction::prepare() must not consolidate buffered records")) {
            return false;
        }
        waf->consolidate();
        if (!require(approx_equal(waf->generate(), 0.25),
                     "WeightedAverageFunction::consolidate() must update to 0.25")) {
            return false;
        }
        waf->consolidate(); // empty period again
        if (!require(approx_equal(waf->generate(), 0.25),
                     "WeightedAverageFunction empty completed period must preserve prior 0.25")) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// 4. IndirectControlMechanism::consolidate() across selected & unselected leaves
//    and SdeFControlMechanism::consolidate() parameter resolution / zero RNG
// ============================================================================
bool test_indirect_consolidate_and_sde_f_consolidate()
{
    // 4a. IndirectControlMechanism consolidates BOTH selected and unselected candidate leaves
    //     strictly once per generation, applying outer PostSelection ControlUpdates (including
    //     GenerationControlUpdate so an unselected sliding-window leaf still advances its window!).
    {
        adef::PrototypeManager pm;
        adef::register_type(pm);

        auto leaf_a_prep = std::make_shared<int>(0);
        auto leaf_a_cons = std::make_shared<int>(0);
        auto leaf_b_prep = std::make_shared<int>(0);
        auto leaf_b_cons = std::make_shared<int>(0);

        pm.register_type("LeafA",
                         std::make_shared<StepDecayRealFunction>(0.8, 0.1, leaf_a_prep, leaf_a_cons));
        pm.register_type("LeafB",
                         std::make_shared<StepDecayRealFunction>(0.9, 0.1, leaf_b_prep, leaf_b_cons));

        // Inner RouletteWheelSelectionFunction starts with [LeafA, LeafB] and records losses for LeafB
        // or we use a deterministic inner ControlFunction that ONLY ever returns LeafA (never LeafB),
        // while both LeafA and LeafB live inside RealControlRandomSelectionFunction or a 2-leaf selector.
        // Here we use RealControlRouletteWheelSelectionFunction wrapped in LearningPeriodFunction(LP=1),
        // seeded and steered so LeafB is never selected in gen 2, AND also verify a sliding-window leaf!
        auto cfg = load_json_config(R"({
            "classname": "RealIndirectControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
            "ControlParameter": { "classname": "RealMultipleControlParameter", "number_of_objects": 4 },
            "ControlSelection": { "classname": "RealBetterOffspringControlSelection" },
            "ControlUpdate": [ { "classname": "GenerationControlUpdate" } ],
            "ControlMechanism": {
                "classname": "RealControlControlMechanism",
                "ControlRange": { "classname": "RealControlControlRange" },
                "ControlParameter": { "classname": "RealControlMultipleControlParameter", "number_of_objects": 4 },
                "ControlFunction": {
                    "classname": "SingleControlFunction",
                    "Function": {
                        "classname": "RealControlLearningPeriodFunction",
                        "learning_period": 1,
                        "object": {
                            "classname": "RealControlRouletteWheelSelectionFunction",
                            "scoring_function": { "classname": "SuccessScoringFunction" },
                            "score_size": 20,
                            "object": [
                                { "classname": "LeafA" },
                                {
                                    "classname": "RealLearningPeriodFunction",
                                    "learning_period": 2,
                                    "mode": "sliding_window",
                                    "object": { "classname": "LeafB" }
                                }
                            ]
                        }
                    }
                },
                "ControlSelection": { "classname": "RealControlAllOffspringControlSelection" },
                "ControlUpdate": [ { "classname": "GenerationControlUpdate" } ]
            }
        })", "test_i36_indirect_unselected_leaf.json");

        auto cm = adef::make_and_setup_type<adef::RealIndirectControlMechanism>(cfg, pm);
        auto repos = std::make_shared<TestRepository>();
        repos->set_random(std::make_shared<adef::Random>(42u));
        repos->set_population(make_population_with_fitness({ 10.0, 10.0, 10.0, 10.0 }, pm, "ind_p"));
        repos->set_offspring(make_population_with_fitness({ 10.0, 10.0, 10.0, 10.0 }, pm, "ind_o"));
        cm->init(repos);

        // Gen 1: reward ONLY LeafA (val == 0.8), penalize LeafB (val == 0.9) so from gen 2 onward
        // RWS selects ONLY LeafA (0 draws of LeafB!).
        repos->parameters()->store("generation", 1u);
        cm->prepare_generation(repos);
        bool saw_a = false;
        bool saw_b = false;
        for (std::size_t idx = 0; idx < 4; ++idx) {
            repos->parameters()->store("target_index", idx);
            cm->prepare_individual(repos);
            const double val = cm->generate(repos);
            if (approx_equal(val, 0.8)) {
                repos->offspring()->at(idx)->set_fitness_value(1.0);
                saw_a = true;
            }
            else {
                repos->offspring()->at(idx)->set_fitness_value(20.0);
                saw_b = true;
            }
            cm->select(repos);
        }
        if (!require(saw_a && saw_b, "Indirect test gen 1 expected both LeafA and LeafB to be sampled")) {
            return false;
        }
        cm->consolidate(repos);
        // End of Gen 1: LeafA consolidated once (step 1); LeafB is inside LP(2) so G=1 < 2 -> 0 consolidates.
        if (!require(*leaf_a_cons == 1 && *leaf_b_cons == 0,
                     "Indirect gen 1 consolidate counts mismatch: A=" + std::to_string(*leaf_a_cons) +
                         ", B=" + std::to_string(*leaf_b_cons))) {
            return false;
        }

        // Gen 2: ONLY LeafA is selected by RWS (0 draws of LeafB, LeafB prepare count unchanged!).
        const int leaf_b_prep_before_gen2 = *leaf_b_prep;
        repos->parameters()->store("generation", 2u);
        cm->prepare_generation(repos);
        for (std::size_t idx = 0; idx < 4; ++idx) {
            repos->parameters()->store("target_index", idx);
            cm->prepare_individual(repos);
            const double val = cm->generate(repos);
            if (!require(approx_equal(val, 0.7),
                         "Indirect gen 2 must select ONLY LeafA with decayed value 0.7, got " +
                             std::to_string(val))) {
                return false;
            }
            repos->offspring()->at(idx)->set_fitness_value(1.0);
            cm->select(repos);
        }
        if (!require(*leaf_b_prep == leaf_b_prep_before_gen2,
                     "LeafB must not be selected/prepared in gen 2")) {
            return false;
        }

        // Consolidate end of Gen 2 (G = 2 == LP for LeafB's sliding_window!):
        // Even though LeafB was NEVER selected in gen 2, IndirectControlMechanism::consolidate()
        // MUST pass generation=2 via outer GenerationControlUpdate and consolidate LeafB ONCE!
        cm->consolidate(repos);
        if (!require(*leaf_a_cons == 2 && *leaf_b_cons == 1,
                     "Indirect gen 2 consolidate must update both selected LeafA (2) and unselected LeafB (1), got A=" +
                         std::to_string(*leaf_a_cons) + ", B=" + std::to_string(*leaf_b_cons))) {
            return false;
        }

        // Gen 3: still only LeafA selected; sliding_window LP=2 triggers LeafB again at G=3 -> count 2!
        repos->parameters()->store("generation", 3u);
        cm->prepare_generation(repos);
        for (std::size_t idx = 0; idx < 4; ++idx) {
            repos->parameters()->store("target_index", idx);
            cm->prepare_individual(repos);
            (void)cm->generate(repos);
            cm->select(repos);
        }
        cm->consolidate(repos);
        if (!require(*leaf_a_cons == 3 && *leaf_b_cons == 2,
                     "Indirect gen 3 consolidate expected LeafA=3 and unselected sliding-window LeafB=2, got A=" +
                         std::to_string(*leaf_a_cons) + ", B=" + std::to_string(*leaf_b_cons))) {
            return false;
        }
    }

    // 4b. IndirectControlMechanism consolidates dynamically generated leaf discovered via
    //     cm_->for_each_generated_object() (even if not exposed by for_each_controlled_function())
    {
        adef::PrototypeManager pm;
        adef::register_type(pm);

        auto dyn_cons = std::make_shared<int>(0);
        auto dyn_leaf = std::make_shared<StepDecayRealFunction>(0.5, 0.05, nullptr, dyn_cons);
        pm.register_type("DynCtrlFn", std::make_shared<DynamicLeafControlFunction>(dyn_leaf));

        auto cfg = load_json_config(R"({
            "classname": "RealIndirectControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
            "ControlParameter": { "classname": "RealMultipleControlParameter", "number_of_objects": 3 },
            "ControlSelection": { "classname": "NonInfoControlSelection" },
            "ControlUpdate": [],
            "ControlMechanism": {
                "classname": "RealControlControlMechanism",
                "ControlRange": { "classname": "RealControlControlRange" },
                "ControlParameter": { "classname": "RealControlMultipleControlParameter", "number_of_objects": 3 },
                "ControlFunction": {
                    "classname": "SingleControlFunction",
                    "Function": { "classname": "DynCtrlFn" }
                },
                "ControlSelection": { "classname": "NonInfoControlSelection" },
                "ControlUpdate": []
            }
        })", "test_i36_indirect_dyn_leaf.json");

        auto cm = adef::make_and_setup_type<adef::RealIndirectControlMechanism>(cfg, pm);
        auto repos = std::make_shared<TestRepository>();
        cm->init(repos);

        cm->prepare_generation(repos);
        for (std::size_t idx = 0; idx < 3; ++idx) {
            repos->parameters()->store("target_index", idx);
            cm->prepare_individual(repos);
            (void)cm->generate(repos);
        }
        // All 3 inner parameter slots cached the same dyn_leaf pointer -> must deduplicate to 1 consolidate!
        cm->consolidate(repos);
        if (!require(*dyn_cons == 1,
                     "IndirectControlMechanism must deduplicate dynamically generated leaves across parameter slots, got " +
                         std::to_string(*dyn_cons))) {
            return false;
        }
    }

    // 4c. SdeFControlMechanism::consolidate() exposes latest parameter_ (not stale pre-gen snapshot)
    //     and consumes zero RNG draws.
    {
        adef::PrototypeManager pm;
        adef::register_type(pm);

        auto obs = std::make_shared<PostSelectionInspectorUpdate::Observations>();
        pm.register_type("PostInspectCU", std::make_shared<PostSelectionInspectorUpdate>(obs));

        auto cfg = load_json_config(R"({
            "classname": "SdeFControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
            "ControlParameter": {
                "classname": "RealMultipleControlParameter",
                "number_of_objects": 4,
                "initial_value": {
                    "classname": "RealNormalDisFunction",
                    "mean": { "classname": "RealConstantFunction", "object": 0.5 },
                    "stddev": { "classname": "RealConstantFunction", "object": 0.15 }
                }
            },
            "ControlFunction": {
                "classname": "MultipleControlFunction",
                "number_of_functions": 4,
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
            "ControlUpdate": [
                { "classname": "SdeFControlUpdate" },
                { "classname": "PostInspectCU" }
            ]
        })", "test_i36_sde_consolidate.json");

        auto cm = adef::make_and_setup_type<adef::SdeFControlMechanism>(cfg, pm);
        auto repos = std::make_shared<TestRepository>();
        auto rng = std::make_shared<CountingRandom>(88u);
        repos->set_random(rng);
        repos->set_population(make_population_with_fitness({ 1.0, 2.0, 3.0, 4.0 }, pm, "sde_cons"));
        cm->init(repos);

        // Capture initial F[0] via a pre-gen consolidate inspection (before gen 1 overwrites it)
        double init_f0 = 0.0;
        {
            auto scope = repos->enter_read_only_population_scope();
            cm->consolidate(repos);
            init_f0 = obs->observed_param0.at(0);
            obs->calls = 0;
            obs->observed_param0.clear();
            obs->observed_scope_active.clear();
            obs->observed_avg_fitness.clear();
        }

        // Gen 1 pre-reproduction generates new F values (overwriting initial F[0])
        cm->prepare_generation(repos);
        double gen1_f0 = 0.0;
        for (std::size_t idx = 0; idx < 4; ++idx) {
            repos->parameters()->store("target_index", idx);
            cm->prepare_individual(repos);
            const double val = cm->generate(repos);
            if (idx == 0) {
                gen1_f0 = val;
            }
        }
        if (!require(!approx_equal(gen1_f0, init_f0),
                     "SdeFControlMechanism gen 1 expected F[0] to differ from initial F[0]")) {
            return false;
        }

        const std::size_t draws_before_consolidate = rng->draw_count();
        {
            auto scope = repos->enter_read_only_population_scope();
            cm->consolidate(repos);
        }
        const std::size_t draws_after_consolidate = rng->draw_count();

        if (!require(draws_after_consolidate == draws_before_consolidate,
                     "SdeFControlMechanism::consolidate() must not consume RNG draws")) {
            return false;
        }
        if (!require(obs->calls == 4 &&
                         obs->observed_param0.size() == 4 &&
                         approx_equal(obs->observed_param0[0], gen1_f0),
                     "SdeFControlMechanism::consolidate() must pass latest parameter_ (not stale pre-gen snapshot)")) {
            return false;
        }
    }

    // 4d. IndirectControlMechanism::consolidate() with > 16 unique leaves (MultipleControlFunction)
    //     exercises the hash-set deduplication path across both candidate and generated leaves.
    {
        adef::PrototypeManager pm;
        adef::register_type(pm);

        auto total_cons = std::make_shared<int>(0);
        pm.register_type("CountLeaf",
                         std::make_shared<StepDecayRealFunction>(0.5, 0.01, nullptr, total_cons));

        auto cfg = load_json_config(R"({
            "classname": "RealIndirectControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
            "ControlParameter": { "classname": "RealMultipleControlParameter", "number_of_objects": 12 },
            "ControlSelection": { "classname": "NonInfoControlSelection" },
            "ControlUpdate": [],
            "ControlMechanism": {
                "classname": "RealControlControlMechanism",
                "ControlRange": { "classname": "RealControlControlRange" },
                "ControlParameter": { "classname": "RealControlMultipleControlParameter", "number_of_objects": 12 },
                "ControlFunction": {
                    "classname": "MultipleControlFunction",
                    "number_of_functions": 12,
                    "Function": {
                        "classname": "RealControlRandomSelectionFunction",
                        "object": [
                            { "classname": "CountLeaf" },
                            { "classname": "CountLeaf" }
                        ]
                    }
                },
                "ControlSelection": { "classname": "NonInfoControlSelection" },
                "ControlUpdate": []
            }
        })", "test_i36_indirect_many_leaves.json");

        auto cm = adef::make_and_setup_type<adef::RealIndirectControlMechanism>(cfg, pm);
        auto repos = std::make_shared<TestRepository>();
        repos->set_random(std::make_shared<adef::Random>(999u));
        cm->init(repos);

        cm->prepare_generation(repos);
        for (std::size_t idx = 0; idx < 12; ++idx) {
            repos->parameters()->store("target_index", idx);
            cm->prepare_individual(repos);
            (void)cm->generate(repos);
        }
        // 12 independent MultipleControlFunction instances * 2 candidate leaves = 24 unique leaves;
        // the 12 generated parameter slots duplicate 12 of those 24 leaves -> must consolidate strictly 24 times.
        cm->consolidate(repos);
        if (!require(*total_cons == 24,
                     "IndirectControlMechanism with 24 unique leaves must consolidate each strictly once, got " +
                         std::to_string(*total_cons))) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// 5. Repository central ControlMechanism registry & ReadOnlyPopulationScope
// ============================================================================
bool test_repository_central_registry_and_read_only_scope()
{
    adef::PrototypeManager pm;
    adef::register_type(pm);

    auto obs = std::make_shared<PostSelectionInspectorUpdate::Observations>();
    pm.register_type("PostInspectCU", std::make_shared<PostSelectionInspectorUpdate>(obs));

    auto trace = std::make_shared<LifecycleTrace>();
    auto cm1 = std::make_shared<TracingControlMechanism>("M1", trace);
    auto cm2 = std::make_shared<TracingControlMechanism>("M2", trace);

    // Build a real ControlMechanism with a PostSelection ControlUpdate as 3rd registered mechanism
    auto cm3_cfg = load_json_config(R"({
        "classname": "RealControlMechanism",
        "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
        "ControlParameter": { "classname": "RealSingleControlParameter", "initial_value": 0.5 },
        "ControlFunction": {
            "classname": "SingleControlFunction",
            "Function": { "classname": "RealConstantFunction", "object": 0.5 }
        },
        "ControlSelection": { "classname": "NonInfoControlSelection" },
        "ControlUpdate": [ { "classname": "PostInspectCU" } ]
    })", "test_i36_reg_cm3.json");
    auto cm3 = adef::make_and_setup_type<adef::RealControlMechanism>(cm3_cfg, pm);

    auto repos = std::make_shared<TestRepository>();
    repos->set_population(make_population_with_fitness({ 2.0, 4.0, 6.0 }, pm, "reg_pop"));
    repos->parameters()->store("generation", 1u);
    cm3->init(repos);

    // Null ignored, duplicates deduplicated, registration order preserved
    repos->register_control_mechanism(nullptr);
    repos->register_control_mechanism(cm1);
    repos->register_control_mechanism(cm2);
    repos->register_control_mechanism(cm1); // duplicate
    repos->register_control_mechanism(cm3);
    repos->register_control_mechanism(cm2); // duplicate

    if (!require(repos->control_mechanisms().size() == 3 &&
                     repos->control_mechanisms()[0] == cm1 &&
                     repos->control_mechanisms()[1] == cm2 &&
                     repos->control_mechanisms()[2] == cm3,
                 "Repository registry must ignore null, deduplicate, and preserve registration order")) {
        return false;
    }

    // consolidate_control_mechanisms() activates ReadOnlyPopulationScope and invokes all 3 in order
    if (!require(!repos->has_read_only_population_scope(),
                 "ReadOnlyPopulationScope must be inactive before consolidate_control_mechanisms()")) {
        return false;
    }
    repos->consolidate_control_mechanisms();
    if (!require(!repos->has_read_only_population_scope(),
                 "ReadOnlyPopulationScope must exit cleanly after consolidate_control_mechanisms()")) {
        return false;
    }

    const std::vector<std::string> expected_order = {
        "M1:gen1:consolidate",
        "M2:gen1:consolidate"
    };
    if (!require(trace->events == expected_order &&
                     trace->scope_active_during_consolidate.size() == 2 &&
                     trace->scope_active_during_consolidate[0] &&
                     trace->scope_active_during_consolidate[1] &&
                     obs->calls == 1 &&
                     obs->observed_scope_active.size() == 1 &&
                     obs->observed_scope_active[0] &&
                     obs->observed_avg_fitness.size() == 1 &&
                     approx_equal(obs->observed_avg_fitness[0], 4.0),
                 "consolidate_control_mechanisms() ordering or ReadOnlyPopulationScope behavior mismatch")) {
        return false;
    }

    // Repository::clone() does NOT copy stale registered mechanism pointers
    auto cloned_repos = repos->clone();
    if (!require(cloned_repos->control_mechanisms().empty(),
                 "Repository::clone() must start with an empty ControlMechanism registry")) {
        return false;
    }

    // DEMutation::init() and DECrossover::init() register their mechanisms, and Repository::init() clears stale entries
    {
        auto evo_repos = build_traced_evolution_repos(1, 4, 0, trace, "reg_init");
        if (!require(evo_repos->control_mechanisms().size() == 2,
                     "Standard DEMutation + DECrossover init must register 2 control mechanisms in Repository")) {
            return false;
        }
        // Re-running init() clears the registry and re-registers cleanly without accumulating duplicates
        evo_repos->register_control_mechanism(cm1);
        if (!require(evo_repos->control_mechanisms().size() == 3,
                     "Extra registered mechanism should bring registry size to 3 before re-init")) {
            return false;
        }
        evo_repos->init(std::make_shared<adef::Random>(99u));
        if (!require(evo_repos->control_mechanisms().size() == 2,
                     "Repository::init() must clear stale ControlMechanism entries before re-initializing")) {
            return false;
        }
    }

    // Stack-allocated Repository (not owned by std::shared_ptr) throws std::logic_error
    {
        TestRepository stack_repos;
        stack_repos.register_control_mechanism(cm1);
        bool threw = false;
        try {
            stack_repos.consolidate_control_mechanisms();
        }
        catch (const std::logic_error&) {
            threw = true;
        }
        if (!require(threw,
                     "consolidate_control_mechanisms() on non-shared_ptr Repository must throw std::logic_error")) {
            return false;
        }
    }

    return true;
}

} // namespace

int main()
{
    if (!test_evolution_phase_ordering_and_termination_boundaries()) {
        return 1;
    }
    if (!test_stateful_schedule_function_in_composite_tree()) {
        return 1;
    }
    if (!test_composite_tree_consistency_and_empty_period_safety()) {
        return 1;
    }
    if (!test_indirect_consolidate_and_sde_f_consolidate()) {
        return 1;
    }
    if (!test_repository_central_registry_and_read_only_scope()) {
        return 1;
    }

    std::cout << "All Issue #36 two-phase parameter-control update lifecycle tests passed."
              << std::endl;
    return 0;
}
