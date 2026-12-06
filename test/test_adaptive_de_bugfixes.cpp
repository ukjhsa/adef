#include <any>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "adef.h"
#include "Configuration.h"
#include "DECrossover.h"
#include "DEEnvironmentalSelection.h"
#include "DEMutation.h"
#include "Individual.h"
#include "Parameters.h"
#include "Population.h"
#include "Problem.h"
#include "PrototypeManager.h"
#include "Random.h"
#include "Repository.h"
#include "Statistics.h"
#include "cm/ControlMechanism.h"
#include "cm/IndirectControlMechanism.h"
#include "cm/SadeCrControlMechanism.h"
#include "cm/SdeFControlMechanism.h"
#include "cm/cf/func/DepdFFunction.h"
#include "cm/cf/func/Function.h"
#include "cm/cf/func/IsadeCrFunction.h"
#include "cm/cf/func/IsadeFFunction.h"
#include "cm/cf/func/LearningPeriodFunction.h"
#include "cm/cf/func/MedianFunction.h"
#include "cm/cf/func/RouletteWheelSelectionFunction.h"
#include "cm/cf/func/WeightedAverageFunction.h"
#include "cm/cf/func/sf/ImprovedPercentageScoringFunction.h"
#include "cm/cf/func/sf/SuccessScoringFunction.h"
#include "cm/cp/MultipleControlParameter.h"
#include "cm/cp/SingleControlParameter.h"
#include "cm/cr/ControlRange.h"
#include "cm/cs/BetterOffspringControlSelection.h"
#include "cm/cu/SdeFControlUpdate.h"
#include "util/math_tool.h"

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

    void set_population(std::shared_ptr<adef::Population> pop)
    {
        population_ = std::move(pop);
    }

    void set_offspring(std::shared_ptr<adef::Population> offspring)
    {
        offspring_ = std::move(offspring);
    }

    void set_random(std::shared_ptr<adef::Random> rng)
    {
        random_ = std::move(rng);
    }

    void set_problem(std::shared_ptr<adef::Problem> prob)
    {
        problem_ = std::move(prob);
    }

    void set_statistics(std::shared_ptr<adef::Statistics> stats)
    {
        statistics_ = std::move(stats);
    }
};

class CapturingStatistics : public adef::Statistics
{
public:
    void output_statistics(const std::string&) const override
    {
    }

    const GenerationList<AllIndividualsValueList>& recorded(Item item) const
    {
        return statistics_all_individuals_.at(item);
    }

private:
    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<CapturingStatistics>(*this);
    }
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
        "test_bugfix_pop_" + tag + ".json");
    auto pop = adef::make_and_setup_type<adef::Population>(cfg, pm);
    for (std::size_t idx = 0; idx < fitnesses.size(); ++idx) {
        pop->at(idx)->set_fitness_value(fitnesses[idx]);
    }
    return pop;
}

class SequenceRealFunction : public adef::RealFunction
{
public:
    explicit SequenceRealFunction(std::vector<double> values,
                                  unsigned int num_params = 0) :
        values_(std::move(values)),
        cursor_(0),
        num_params_(num_params)
    {
    }

    void setup(const adef::Configuration&, const adef::PrototypeManager&) override
    {
    }

    double generate() override
    {
        const double val = values_.at(cursor_ % values_.size());
        ++cursor_;
        return val;
    }

    bool record(const std::vector<std::any>& params,
                const std::string& = "") override
    {
        recorded_.clear();
        for (const auto& p : params) {
            recorded_.push_back(std::any_cast<double>(p));
        }
        return true;
    }

    bool record(const std::vector<std::any>& params,
                std::shared_ptr<const adef::Individual>,
                std::shared_ptr<const adef::Individual>,
                const std::string& name = "") override
    {
        return record(params, name);
    }

    unsigned int number_of_parameters() const override
    {
        return num_params_;
    }

private:
    std::vector<double> values_;
    std::size_t cursor_;
    unsigned int num_params_;
    std::vector<double> recorded_;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<SequenceRealFunction>(*this);
    }
};

class SequenceIntFunction : public adef::IntegerFunction
{
public:
    explicit SequenceIntFunction(std::vector<int> values) :
        values_(std::move(values)),
        cursor_(0)
    {
    }

    void setup(const adef::Configuration&, const adef::PrototypeManager&) override
    {
    }

    int generate() override
    {
        const int val = values_.at(cursor_ % values_.size());
        ++cursor_;
        return val;
    }

    unsigned int number_of_parameters() const override
    {
        return 0;
    }

private:
    std::vector<int> values_;
    std::size_t cursor_;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<SequenceIntFunction>(*this);
    }
};

class SnapshotInspectingSdeFControlUpdate : public adef::SdeFControlUpdate
{
public:
    explicit SnapshotInspectingSdeFControlUpdate(
        std::shared_ptr<std::vector<std::vector<double>>> observed_snapshots) :
        observed_snapshots_(std::move(observed_snapshots))
    {
    }

    void update(std::shared_ptr<adef::Repository> repos,
                std::shared_ptr<adef::BaseControlParameter> parameter,
                std::shared_ptr<adef::BaseFunction> function) const override
    {
        auto param = std::dynamic_pointer_cast<adef::ControlParameter<double>>(parameter);
        if (observed_snapshots_ && param) {
            std::vector<double> snap;
            const auto n = param->number_of_objects();
            snap.reserve(n);
            for (std::size_t idx = 0; idx < n; ++idx) {
                snap.push_back(param->load(idx));
            }
            observed_snapshots_->push_back(std::move(snap));
        }
        adef::SdeFControlUpdate::update(repos, parameter, function);
    }

private:
    std::shared_ptr<std::vector<std::vector<double>>> observed_snapshots_;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<SnapshotInspectingSdeFControlUpdate>(*this);
    }
};

// ============================================================================
// Bug 1: MedianFunction zero-padding bias, wrap-around corruption, clearing,
//        empty preservation, integer overflow safety, and clone isolation
// ============================================================================
bool test_bug1_median_function(const adef::PrototypeManager& pm)
{
    // 1a. No zero-padding bias: 10 records of 0.8 with storage_size=50 => 0.8 (not 0.0)
    {
        auto cfg = load_json_config(R"({
            "classname": "RealMedianFunction",
            "storage_size": 50,
            "initial_value": 0.5
        })", "test_bug1_median_pad.json");
        auto fn = adef::make_and_setup_type<adef::RealMedianFunction>(cfg, pm);

        // Empty consolidation preserves initial_value (0.5)
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.5),
                     "MedianFunction: empty consolidate must preserve initial_value 0.5")) {
            return false;
        }

        for (int i = 0; i < 10; ++i) {
            fn->record({ 0.8 });
        }
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.8),
                     "MedianFunction: 10 records of 0.8 with storage_size=50 must yield 0.8")) {
            return false;
        }

        // Subsequent empty period preserves previous median (0.8) and proves storage was cleared
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.8),
                     "MedianFunction: subsequent empty period must preserve prior median 0.8")) {
            return false;
        }
    }

    // 1b. Wrap-around does NOT zero slot 0: 2 records of 0.8 with storage_size=2 => 0.8 (not 0.4)
    {
        auto cfg = load_json_config(R"({
            "classname": "RealMedianFunction",
            "storage_size": 2,
            "initial_value": 0.5
        })", "test_bug1_median_wrap.json");
        auto fn = adef::make_and_setup_type<adef::RealMedianFunction>(cfg, pm);

        fn->record({ 0.8 });
        fn->record({ 0.8 });
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.8),
                     "MedianFunction: wrap-around at storage_size=2 must yield 0.8, not 0.4")) {
            return false;
        }

        // Overwrite oldest slot on 3rd record: [0.2, 0.8] -> record 0.6 overwrites slot 0 -> [0.6, 0.8] -> 0.7
        fn->record({ 0.2 });
        fn->record({ 0.8 });
        fn->record({ 0.6 });
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.7),
                     "MedianFunction: ring overwrite on 3rd record with storage_size=2 must yield 0.7")) {
            return false;
        }
    }

    // 1c. Memory cleared per completed learning period: period 1 (50 x 0.9) -> period 2 (10 x 0.1) => 0.1
    {
        auto cfg = load_json_config(R"({
            "classname": "RealMedianFunction",
            "storage_size": 50,
            "initial_value": 0.5
        })", "test_bug1_median_clear.json");
        auto fn = adef::make_and_setup_type<adef::RealMedianFunction>(cfg, pm);

        for (int i = 0; i < 50; ++i) {
            fn->record({ 0.9 });
        }
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.9),
                     "MedianFunction: period 1 median expected 0.9")) {
            return false;
        }

        // Odd count in period 2 without stale carry-over from period 1
        for (int i = 0; i < 10; ++i) {
            fn->record({ 0.1 });
        }
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.1),
                     "MedianFunction: period 2 median expected 0.1 (no stale carry-over)")) {
            return false;
        }

        // Exact odd median check: {0.9, 0.1, 0.3} => 0.3
        fn->record({ 0.9 });
        fn->record({ 0.1 });
        fn->record({ 0.3 });
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.3),
                     "MedianFunction: odd-count median expected 0.3")) {
            return false;
        }
    }

    // 1d. storage_size == 0 safety, extreme floating/integer even-median overflow safety, and clone isolation
    {
        auto cfg_zero = load_json_config(R"({
            "classname": "RealMedianFunction",
            "storage_size": 0,
            "initial_value": 0.5
        })", "test_bug1_median_zero.json");
        auto fn_zero = adef::make_and_setup_type<adef::RealMedianFunction>(cfg_zero, pm);
        fn_zero->record({ 0.9 });
        fn_zero->consolidate();
        if (!require(approx_equal(fn_zero->generate(), 0.5),
                     "MedianFunction: storage_size=0 must safely preserve initial_value")) {
            return false;
        }

        auto cfg_int = load_json_config(R"({
            "classname": "IntegerMedianFunction",
            "storage_size": 4,
            "initial_value": 10
        })", "test_bug1_median_int.json");
        auto fn_int = adef::make_and_setup_type<adef::IntegerMedianFunction>(cfg_int, pm);
        const int max_int = std::numeric_limits<int>::max();
        const int min_int = std::numeric_limits<int>::min();
        fn_int->record({ max_int });
        fn_int->record({ max_int });
        fn_int->consolidate();
        if (!require(fn_int->generate() == max_int,
                     "IntegerMedianFunction: even median of INT_MAX must not overflow")) {
            return false;
        }
        // Opposite-sign odd sums must truncate toward zero identically to (lo + hi) / 2
        const std::vector<std::tuple<int, int, int>> signed_cases = {
            { -1, 2, 0 },
            { -2, 1, 0 },
            { -1, 4, 1 },
            { -3, -2, -2 },
            { min_int, max_int, 0 },
            { min_int, min_int, min_int }
        };
        for (const auto& sc : signed_cases) {
            fn_int->record({ std::get<0>(sc) });
            fn_int->record({ std::get<1>(sc) });
            fn_int->consolidate();
            if (!require(fn_int->generate() == std::get<2>(sc),
                         "IntegerMedianFunction: signed median mismatch for (" +
                             std::to_string(std::get<0>(sc)) + ", " +
                             std::to_string(std::get<1>(sc)) + "), got " +
                             std::to_string(fn_int->generate()))) {
                return false;
            }
        }

        auto fn_clone_src = adef::make_and_setup_type<adef::RealMedianFunction>(
            load_json_config(R"({"classname":"RealMedianFunction","storage_size":10,"initial_value":0.5})",
                             "test_bug1_median_clone.json"),
            pm);
        fn_clone_src->record({ 0.2 });
        auto fn_clone_copy = fn_clone_src->clone();
        fn_clone_src->record({ 0.9 });
        fn_clone_src->record({ 0.9 });
        fn_clone_src->consolidate(); // 0.9
        fn_clone_copy->consolidate(); // 0.2
        if (!require(approx_equal(fn_clone_src->generate(), 0.9) &&
                         approx_equal(fn_clone_copy->generate(), 0.2),
                     "MedianFunction: clone() must isolate storage and median state")) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// Bug 2: WeightedAverageFunction stale-memory dominance, empty/zero preservation,
//        tiny positive delta-f below epsilon, huge scale, and clone isolation
// ============================================================================
bool test_bug2_weighted_average_function(const adef::PrototypeManager& pm)
{
    auto make_waf = [&](unsigned int object_size, double init_val, const std::string& tag) {
        auto cfg = load_json_config(
            R"({
                "classname": "WeightedAverageFunction",
                "scoring_function": { "classname": "ImprovedPercentageScoringFunction" },
                "object_size": )" + std::to_string(object_size) + R"(,
                "initial_value": )" + std::to_string(init_val) + R"(
            })",
            "test_bug2_waf_" + tag + ".json");
        return adef::make_and_setup_type<adef::WeightedAverageFunction>(cfg, pm);
    };

    // 2a. Memory cleared per period: period 1 (50 x CR=0.2, df=100) -> period 2 (20 x CR=0.9, df=0.01) => 0.9
    {
        auto fn = make_waf(50u, 0.5, "clear");
        for (int i = 0; i < 50; ++i) {
            fn->record({ 0.2 }, make_individual(100.0), make_individual(0.0));
        }
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.2),
                     "WeightedAverageFunction: period 1 expected 0.2")) {
            return false;
        }

        for (int i = 0; i < 20; ++i) {
            fn->record({ 0.9 }, make_individual(0.01), make_individual(0.0));
        }
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.9),
                     "WeightedAverageFunction: period 2 expected 0.9 (stale period 1 delta-f must not dominate)")) {
            return false;
        }
    }

    // 2b. Empty memory & all-zero scores (ties) preserve prior weighted average (never collapse to 0.0)
    {
        auto fn = make_waf(50u, 0.5, "preserve");
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.5),
                     "WeightedAverageFunction: empty consolidate must preserve initial_value 0.5")) {
            return false;
        }

        for (int i = 0; i < 10; ++i) {
            fn->record({ 0.9 }, make_individual(10.0), make_individual(10.0)); // df = 0.0
        }
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.5),
                     "WeightedAverageFunction: all-zero scores (ties) must preserve prior value 0.5")) {
            return false;
        }

        // Update to 0.75, then verify empty and tie periods both preserve 0.75
        fn->record({ 0.75 }, make_individual(2.0), make_individual(1.0));
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.75),
                     "WeightedAverageFunction: expected updated value 0.75")) {
            return false;
        }
        fn->consolidate();
        fn->record({ 0.1 }, make_individual(5.0), make_individual(5.0));
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.75),
                     "WeightedAverageFunction: empty/tie consolidations after learning must preserve 0.75")) {
            return false;
        }
    }

    // 2c. Tiny positive delta-f sums below double::epsilon() (5e-18 and 1e-300) compute exact weights
    {
        auto fn = make_waf(50u, 0.5, "tiny");
        for (int i = 0; i < 10; ++i) {
            fn->record({ 0.9 }, make_individual(5e-18), make_individual(0.0));
        }
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.9),
                     "WeightedAverageFunction: 10 records of CR=0.9 with df=5e-18 must yield 0.9")) {
            return false;
        }

        // Unequal ultra-tiny scales: (CR=0.2, df=1e-300) and (CR=0.8, df=3e-300) => 0.65
        fn->record({ 0.2 }, make_individual(1e-300), make_individual(0.0));
        fn->record({ 0.8 }, make_individual(3e-300), make_individual(0.0));
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.65),
                     "WeightedAverageFunction: unequal 1e-300 / 3e-300 weights must yield 0.65")) {
            return false;
        }
    }

    // 2d. Huge scales (1e308), +inf scores, object_size == 0 safety, and clone isolation
    {
        auto fn = make_waf(10u, 0.5, "huge");
        fn->record({ 0.2 }, make_individual(1e308), make_individual(0.0));
        fn->record({ 0.8 }, make_individual(1e308), make_individual(0.0));
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.5),
                     "WeightedAverageFunction: huge 1e308 scores must yield 0.5 without overflow")) {
            return false;
        }

        const double inf = std::numeric_limits<double>::infinity();
        fn->record({ 0.1 }, make_individual(1.0), make_individual(0.0));
        fn->record({ 0.6 }, make_individual(inf), make_individual(0.0));
        fn->record({ 0.8 }, make_individual(inf), make_individual(0.0));
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.7),
                     "WeightedAverageFunction: +inf scores must average +inf entries cleanly (0.7)")) {
            return false;
        }

        auto fn_zero = make_waf(0u, 0.42, "zero_size");
        fn_zero->record({ 0.9 }, make_individual(10.0), make_individual(0.0));
        fn_zero->consolidate();
        if (!require(approx_equal(fn_zero->generate(), 0.42),
                     "WeightedAverageFunction: object_size=0 must safely preserve initial_value")) {
            return false;
        }

        auto fn_src = make_waf(10u, 0.5, "clone");
        fn_src->record({ 0.2 }, make_individual(10.0), make_individual(0.0));
        auto fn_copy = fn_src->clone();
        fn_src->record({ 0.8 }, make_individual(30.0), make_individual(0.0));
        fn_src->consolidate();  // (10*0.2 + 30*0.8)/40 = 0.65
        fn_copy->consolidate(); // 0.2
        if (!require(approx_equal(fn_src->generate(), 0.65) &&
                         approx_equal(fn_copy->generate(), 0.2),
                     "WeightedAverageFunction: clone() must isolate recorded entries and weighted_average")) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// Bug 3: LearningPeriodFunction first-period off-by-one in SaDE/SaNSDE CR
//        (LP = 5 updates at gen = 6, 11; LP = 1 never fires at gen = 1)
// ============================================================================
bool test_bug3_learning_period_timing(const adef::PrototypeManager& pm)
{
    // 3a. LP = 1 with SaNSDE WeightedAverageFunction:
    //     gen 1 must NOT fire before selection (preserving initial CRm = 0.5 even when non-0.5 was pre-recorded or empty),
    //     and gen 2 MUST fire after gen 1's selection to update CRm to the recorded trial value (0.85).
    {
        auto cr_cfg = load_json_config(R"({
            "classname": "SadeCrControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
            "ControlParameter": { "classname": "RealMultipleControlParameter", "number_of_objects": 2 },
            "ControlFunction": {
                "classname": "SingleControlFunction",
                "Function": {
                    "classname": "RealNormalDisFunction",
                    "mean": {
                        "classname": "RealLearningPeriodFunction",
                        "learning_period": 1,
                        "object": {
                            "classname": "WeightedAverageFunction",
                            "scoring_function": { "classname": "ImprovedPercentageScoringFunction" },
                            "object_size": 10,
                            "initial_value": 0.5
                        }
                    },
                    "stddev": { "classname": "RealConstantFunction", "object": 0.1 }
                }
            },
            "ControlSelection": { "classname": "RealBetterOffspringControlSelection" },
            "ControlUpdate": [ { "classname": "GenerationControlUpdate" } ]
        })", "test_bug3_lp1.json");
        auto cm = adef::make_and_setup_type<adef::SadeCrControlMechanism>(cr_cfg, pm);

        auto repos = std::make_shared<TestRepository>();
        repos->set_random(std::make_shared<adef::Random>(42u));
        repos->set_population(make_population_with_fitness({ 10.0, 10.0 }, pm, "bug3_lp1_p"));
        repos->set_offspring(make_population_with_fitness({ 5.0, 5.0 }, pm, "bug3_lp1_o"));
        cm->init(repos);

        // Direct LP = 1 check with WeightedAverageFunction:
        // Pre-record 0.85 before gen 1 prepare() -> prepare() must NOT trigger consolidation (stays 0.5),
        // and post-selection consolidate() after gen 1 MUST trigger and reflect the recorded 0.85.
        auto lpf_cfg = load_json_config(R"({
            "classname": "RealLearningPeriodFunction",
            "learning_period": 1,
            "object": {
                "classname": "WeightedAverageFunction",
                "scoring_function": { "classname": "ImprovedPercentageScoringFunction" },
                "object_size": 10,
                "initial_value": 0.5
            }
        })", "test_bug3_lp1_direct.json");
        auto lpf1 = adef::make_and_setup_type<adef::RealLearningPeriodFunction>(lpf_cfg, pm);
        lpf1->record({ 0.85 }, make_individual(10.0), make_individual(5.0), "object");
        lpf1->record({ 1 }, "generation");
        lpf1->prepare();
        if (!require(approx_equal(lpf1->generate(), 0.5),
                     "LearningPeriodFunction(LP=1): pre-reproduction prepare() must NOT trigger consolidation (expected 0.5, got " +
                         std::to_string(lpf1->generate()) + ")")) {
            return false;
        }
        // Post-selection consolidation after completed gen 1 MUST trigger update to 0.85
        lpf1->consolidate();
        if (!require(approx_equal(lpf1->generate(), 0.85),
                     "LearningPeriodFunction(LP=1): post-selection consolidate() after gen 1 must update to 0.85, got " +
                         std::to_string(lpf1->generate()))) {
            return false;
        }

        // Also exercise full SadeCrControlMechanism with LP=1 across gen 1 and gen 2
        repos->parameters()->store("generation", 1u);
        cm->prepare_generation(repos);
        repos->parameters()->store("target_index", std::size_t{ 0 });
        const double cr_gen1 = cm->generate(repos);
        cm->select(repos);
        cm->consolidate(repos);
        repos->parameters()->store("generation", 2u);
        cm->prepare_generation(repos);
        repos->parameters()->store("target_index", std::size_t{ 0 });
        const double cr_gen2 = cm->generate(repos);
        if (!require(std::isfinite(cr_gen1) && std::isfinite(cr_gen2) &&
                         cr_gen1 >= 0.0 && cr_gen1 <= 1.0 &&
                         cr_gen2 >= 0.0 && cr_gen2 <= 1.0,
                     "SadeCrControlMechanism(LP=1) produced invalid CR across gens 1..2")) {
            return false;
        }
    }

    // 3b. LP = 5 with RealMedianFunction: gens 1..5 stay at initial 0.5 during reproduction;
    //     post-selection consolidation after gen 5 updates to 0.8 (used by gens 6..10);
    //     post-selection consolidation after gen 10 updates to 0.2 (used by gen 11).
    {
        auto cfg = load_json_config(R"({
            "classname": "RealLearningPeriodFunction",
            "learning_period": 5,
            "object": {
                "classname": "RealMedianFunction",
                "storage_size": 50,
                "initial_value": 0.5
            }
        })", "test_bug3_lp5.json");
        auto lpf = adef::make_and_setup_type<adef::RealLearningPeriodFunction>(cfg, pm);

        for (unsigned int gen = 1; gen <= 11; ++gen) {
            lpf->prepare();

            double expected = 0.5;
            if (gen >= 6 && gen <= 10) {
                expected = 0.8;
            }
            else if (gen == 11) {
                expected = 0.2;
            }
            if (!require(approx_equal(lpf->generate(), expected),
                         "LearningPeriodFunction(LP=5) at gen " + std::to_string(gen) +
                             " expected " + std::to_string(expected) +
                             ", got " + std::to_string(lpf->generate()))) {
                return false;
            }

            // Record outcomes during generation gen's selection, then consolidate after gen completes
            if (gen <= 5) {
                lpf->record({ 0.8 }, "object");
            }
            else if (gen <= 10) {
                lpf->record({ 0.2 }, "object");
            }
            lpf->record({ static_cast<int>(gen) }, "generation");
            lpf->consolidate();
        }
    }

    return true;
}

// ============================================================================
// Bug 4: SaNSDE RouletteWheelSelectionFunction full-period score_size=2500
//        avoids truncation bias when >50 trials occur per candidate
// ============================================================================
bool test_bug4_sansde_score_size_retention(const adef::PrototypeManager& pm)
{
    auto cfg = load_json_config(R"({
        "classname": "IntegerRouletteWheelSelectionFunction",
        "scoring_function": { "classname": "SuccessScoringFunction" },
        "score_size": 2500,
        "object": [0, 1]
    })", "test_bug4_rws_2500.json");
    auto fn = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(cfg, pm);

    auto repos = std::make_shared<TestRepository>();
    repos->set_random(std::make_shared<adef::Random>(2026u));
    fn->init(repos);

    auto parent = make_individual(10.0);
    auto win = make_individual(5.0);
    auto loss = make_individual(15.0);

    // Candidate 0: 100 losses then 50 wins => true period success rate 50/150 = 1/3
    // (With undersized score_size=50, all 100 losses would be evicted => fake 100% rate -> 66.7% share!)
    for (int i = 0; i < 100; ++i) {
        fn->record({ 0 }, parent, loss);
    }
    for (int i = 0; i < 50; ++i) {
        fn->record({ 0 }, parent, win);
    }
    // Candidate 1: 50 wins and 50 losses => true period success rate 50/100 = 1/2
    for (int i = 0; i < 50; ++i) {
        fn->record({ 1 }, parent, win);
        fn->record({ 1 }, parent, loss);
    }
    fn->consolidate();

    // True selection probability for candidate 0: (1/3) / (1/3 + 1/2) = 0.40 (1200/3000)
    // stddev = sqrt(3000 * 0.4 * 0.6) ~= 26.83; [1020, 1380] is +/-6.7 sigma (far from buggy 2000).
    constexpr int kDraws = 3000;
    int cand0_count = 0;
    for (int i = 0; i < kDraws; ++i) {
        if (fn->generate() == 0) {
            ++cand0_count;
        }
    }
    if (!require(cand0_count >= 1020 && cand0_count <= 1380,
                 "score_size=2500 expected ~40% share for candidate 0 (1200/3000), got " +
                     std::to_string(cand0_count) + "/" + std::to_string(kDraws))) {
        return false;
    }

    return true;
}

// ============================================================================
// Bug 5: DepdFFunction exact handling of min_ == max_ == 0 and |min_| < epsilon
// ============================================================================
bool test_bug5_depd_f_function(const adef::PrototypeManager& pm)
{
    auto cfg = load_json_config(R"({
        "classname": "DepdFFunction",
        "min": { "classname": "RealVariableFunction" },
        "max": { "classname": "RealVariableFunction" },
        "lower_bound": { "classname": "RealConstantFunction", "object": 0.4 }
    })", "test_bug5_depd.json");
    auto fn = adef::make_and_setup_type<adef::DepdFFunction>(cfg, pm);

    struct Case {
        std::string label;
        double min_val;
        double max_val;
        double expected;
    };
    const std::vector<Case> cases = {
        { "zero_converged", 0.0, 0.0, 0.4 },
        { "tiny_equal", 1e-17, 1e-17, 0.4 },
        { "tiny_ratio_pos", 1e-17, 1e-16, 0.9 },
        { "tiny_ratio_neg", -1e-16, -1e-17, 0.9 },
        { "neg_min_zero_max", -5.0, 0.0, 1.0 },
        { "zero_min_pos_max", 0.0, 5.0, 1.0 },
        { "symmetric_signs", -5.0, 5.0, 0.4 },
        { "normal_below_lmin", 8.0, 10.0, 0.4 },
        { "normal_above_lmin", 2.0, 10.0, 0.8 },
        { "ultra_small_ratio", 1e-300, 1e-299, 0.9 },
        { "subnormal_equal", 1e-320, 1e-320, 0.4 },
        { "subnormal_ratio",
          std::numeric_limits<double>::denorm_min() * 4.0,
          std::numeric_limits<double>::denorm_min() * 40.0,
          0.9 }
    };

    for (const auto& tc : cases) {
        fn->record({ tc.min_val }, "min");
        fn->record({ tc.max_val }, "max");
        fn->prepare();

        const double v1 = fn->generate();
        const double v2 = fn->generate(); // must be side-effect free
        if (!require(std::isfinite(v1) && approx_equal(v1, tc.expected) && approx_equal(v1, v2),
                     "DepdFFunction failed case \"" + tc.label + "\": expected " +
                         std::to_string(tc.expected) + ", got " + std::to_string(v1) +
                         " / " + std::to_string(v2))) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// Bug 6: IsadeFFunction & IsadeCrFunction ultra-small denominator accuracy
//        and no side-effect mutation on average_
// ============================================================================
bool test_bug6_isade_functions(const adef::PrototypeManager& pm)
{
    auto f_cfg = load_json_config(R"({
        "classname": "IsadeFFunction",
        "object": { "classname": "RealVariableFunction", "object": 0.9 },
        "min": { "classname": "RealVariableFunction" },
        "average": { "classname": "RealVariableFunction" },
        "current": { "classname": "RealVariableFunction" },
        "tau": { "classname": "RealConstantFunction", "object": 1.0 }
    })", "test_bug6_isade_f.json");
    auto f_fn = adef::make_and_setup_type<adef::IsadeFFunction>(f_cfg, pm);

    auto cr_cfg = load_json_config(R"({
        "classname": "IsadeCrFunction",
        "object": { "classname": "RealVariableFunction", "object": 0.9 },
        "min": { "classname": "RealVariableFunction" },
        "average": { "classname": "RealVariableFunction" },
        "current": { "classname": "RealVariableFunction" },
        "tau": { "classname": "RealConstantFunction", "object": 1.0 }
    })", "test_bug6_isade_cr.json");
    auto cr_fn = adef::make_and_setup_type<adef::IsadeCrFunction>(cr_cfg, pm);

    auto repos = std::make_shared<TestRepository>();
    repos->set_random(std::make_shared<adef::Random>(1234u));
    f_fn->init(repos);
    cr_fn->init(repos);

    // 6a. Ultra-small positive denominator below epsilon: min=1e-18, current=2e-18, average=3e-18
    //     Exact ratio = 0.5 => F = 0.1 + (0.9 - 0.1)*0.5 = 0.5, CR = 0.9*0.5 = 0.45
    for (auto& fn : std::vector<std::shared_ptr<adef::BaseFunction>>{ f_fn, cr_fn }) {
        fn->record({ 1e-18 }, "min");
        fn->record({ 2e-18 }, "current");
        fn->record({ 3e-18 }, "average");
        fn->prepare();
    }

    const double f1 = f_fn->generate();
    const double f2 = f_fn->generate();
    const double cr1 = cr_fn->generate();
    const double cr2 = cr_fn->generate();
    if (!require(approx_equal(f1, 0.5) && approx_equal(f2, 0.5),
                 "IsadeFFunction ultra-small denominator expected 0.5 repeatedly, got " +
                     std::to_string(f1) + " / " + std::to_string(f2))) {
        return false;
    }
    if (!require(approx_equal(cr1, 0.45) && approx_equal(cr2, 0.45),
                 "IsadeCrFunction ultra-small denominator expected 0.45 repeatedly, got " +
                     std::to_string(cr1) + " / " + std::to_string(cr2))) {
        return false;
    }

    // 6b. Huge opposite-sign finite values where (average_ - min_) overflows double
    for (auto& fn : std::vector<std::shared_ptr<adef::BaseFunction>>{ f_fn, cr_fn }) {
        fn->record({ -1e308 }, "min");
        fn->record({ 0.0 }, "current");
        fn->record({ 1e308 }, "average");
        fn->prepare();
    }
    if (!require(approx_equal(f_fn->generate(), 0.5) && approx_equal(cr_fn->generate(), 0.45),
                 "IsadeF/CrFunction huge opposite-sign values expected exact ratio 0.5")) {
        return false;
    }

    // 6c. Degenerate inconsistent / non-finite inputs must remain finite (no NaN / +/-inf)
    const double inf = std::numeric_limits<double>::infinity();
    const std::vector<std::tuple<double, double, double>> degenerate_cases = {
        { 5.0, 4.0, 5.0 },
        { -inf, 0.0, inf },
        { -inf, 0.0, 1.0 },
        { -inf, -inf, 0.0 },
        { 0.0, -inf, 1.0 }
    };
    for (const auto& dc : degenerate_cases) {
        for (auto& fn : std::vector<std::shared_ptr<adef::BaseFunction>>{ f_fn, cr_fn }) {
            fn->record({ std::get<0>(dc) }, "min");
            fn->record({ std::get<1>(dc) }, "current");
            fn->record({ std::get<2>(dc) }, "average");
            fn->prepare();
        }
        if (!require(std::isfinite(f_fn->generate()) && std::isfinite(cr_fn->generate()),
                     "IsadeF/CrFunction degenerate/infinite inputs must remain finite")) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// Bug 7: Tie-handling consistency (<=) across DEEnvironmentalSelection,
//        BetterOffspringControlSelection, SuccessScoringFunction, and
//        Step-like plateau WeightedAverageFunction preservation
// ============================================================================
bool test_bug7_tie_handling_consistency(const adef::PrototypeManager& pm)
{
    // 7a. Direct unit checks: SuccessScoringFunction returns 1 on tie, 0 on strictly worse
    {
        adef::SuccessScoringFunction ssf;
        auto parent = make_individual(10.0);
        auto better = make_individual(5.0);
        auto tied = make_individual(10.0);
        auto worse = make_individual(15.0);

        if (!require(approx_equal(ssf.calculate_score(parent, better), 1.0) &&
                         approx_equal(ssf.calculate_score(parent, tied), 1.0) &&
                         approx_equal(ssf.calculate_score(parent, worse), 0.0),
                     "SuccessScoringFunction must score <= as 1.0 and > as 0.0")) {
            return false;
        }
    }

    // 7b. DEEnvironmentalSelection + BetterOffspringControlSelection + Step-like plateau:
    //     Verify that on exact ties (parent == offspring == 10.0):
    //     1) DEEnvironmentalSelection replaces parent with offspring (var = 2.0),
    //     2) BetterOffspringControlSelection actively records the tied trial parameter (F via JdeFFunction),
    //     3) ImprovedPercentageScoringFunction yields 0.0 and WeightedAverageFunction preserves prior CRm (0.5).
    {
        auto f_cfg = load_json_config(R"({
            "classname": "RealControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.1, "upper_bound": 1.0 },
            "ControlParameter": { "classname": "RealMultipleControlParameter", "number_of_objects": 2 },
            "ControlFunction": {
                "classname": "MultipleControlFunction",
                "number_of_functions": 2,
                "Function": {
                    "classname": "JdeFFunction",
                    "object": { "classname": "RealVariableFunction", "object": 0.5 },
                    "lower_bound": { "classname": "RealConstantFunction", "object": 0.1 },
                    "upper_bound": { "classname": "RealConstantFunction", "object": 0.9 },
                    "tau": { "classname": "RealConstantFunction", "object": 1.0 }
                }
            },
            "ControlSelection": { "classname": "RealBetterOffspringControlSelection" },
            "ControlUpdate": []
        })", "test_bug7_f.json");
        auto f_cm = adef::make_and_setup_type<adef::RealControlMechanism>(f_cfg, pm);

        auto cr_cfg = load_json_config(R"({
            "classname": "SadeCrControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
            "ControlParameter": { "classname": "RealMultipleControlParameter", "number_of_objects": 2 },
            "ControlFunction": {
                "classname": "SingleControlFunction",
                "Function": {
                    "classname": "RealNormalDisFunction",
                    "mean": {
                        "classname": "RealLearningPeriodFunction",
                        "learning_period": 2,
                        "object": {
                            "classname": "WeightedAverageFunction",
                            "scoring_function": { "classname": "ImprovedPercentageScoringFunction" },
                            "object_size": 20,
                            "initial_value": 0.5
                        }
                    },
                    "stddev": { "classname": "RealConstantFunction", "object": 0.15 }
                }
            },
            "ControlSelection": { "classname": "RealBetterOffspringControlSelection" },
            "ControlUpdate": [ { "classname": "GenerationControlUpdate" } ]
        })", "test_bug7_cr.json");
        auto cr_cm = adef::make_and_setup_type<adef::SadeCrControlMechanism>(cr_cfg, pm);

        auto prob_cfg = load_json_config(
            R"({"classname":"Sphere","dimension_of_decision_space":1})",
            "test_bug7_prob.json");
        auto prob = adef::make_and_setup_type<adef::Problem>(prob_cfg, pm);

        auto repos = std::make_shared<TestRepository>();
        repos->set_random(std::make_shared<adef::Random>(77u));
        repos->set_problem(prob);
        auto pop = make_population_with_fitness({ 10.0, 10.0 }, pm, "bug7_p");
        prob->init(repos);
        pop->init(repos);
        auto offspring = pop->empty_clone();
        repos->set_population(pop);
        repos->set_offspring(offspring);
        repos->parameters()->store("f", std::static_pointer_cast<adef::BaseControlMechanism>(f_cm));
        repos->parameters()->store("cr", std::static_pointer_cast<adef::BaseControlMechanism>(cr_cm));
        f_cm->init(repos);
        cr_cm->init(repos);

        // Separate MedianFunction mechanism directly verifying tie recording changes median from 0.5 -> 0.85
        auto med_wrapper = std::make_shared<adef::RealLearningPeriodFunction>();
        auto med_wrap_cfg = load_json_config(R"({
            "classname": "RealLearningPeriodFunction",
            "learning_period": 1,
            "object": {
                "classname": "RealMedianFunction",
                "storage_size": 10,
                "initial_value": 0.5
            }
        })", "test_bug7_med_wrap.json");
        med_wrapper->setup(med_wrap_cfg, pm);
        auto tie_param = std::make_shared<adef::RealSingleControlParameter>();
        tie_param->save(0.85, 0);
        adef::RealBetterOffspringControlSelection better_sel;

        adef::DEEnvironmentalSelection env_sel;
        // Run gens 1..2 on an exact Step-like plateau (parent == offspring == 10.0)
        for (unsigned int gen = 1; gen <= 2; ++gen) {
            repos->parameters()->store("generation", gen);
            f_cm->prepare_generation(repos);
            cr_cm->prepare_generation(repos);
            for (std::size_t idx = 0; idx < 2; ++idx) {
                repos->parameters()->store("target_index", idx);
                (void)f_cm->generate(repos);
                (void)cr_cm->generate(repos);
                repos->population()->at(idx)->variables(0) = 1.0;
                repos->population()->at(idx)->set_fitness_value(10.0);
                repos->offspring()->at(idx)->variables(0) = 2.0;
                repos->offspring()->at(idx)->set_fitness_value(10.0);
                if (gen == 1 && idx == 0) {
                    better_sel.select(repos, tie_param, med_wrapper);
                }
            }
            env_sel.select(repos);
            f_cm->consolidate(repos);
            cr_cm->consolidate(repos);

            // Offspring must replace parent on exact tie
            for (std::size_t idx = 0; idx < 2; ++idx) {
                if (!require(approx_equal(repos->population()->at(idx)->variables(0), 2.0),
                             "DEEnvironmentalSelection must accept tied offspring")) {
                    return false;
                }
            }
        }

        // Verify BetterOffspringControlSelection actually recorded 0.85 on the tie
        med_wrapper->record({ 1 }, "generation");
        med_wrapper->consolidate();
        if (!require(approx_equal(med_wrapper->generate(), 0.85),
                     "BetterOffspringControlSelection must record tied trial value 0.85 into MedianFunction")) {
            return false;
        }

        // Verify WeightedAverageFunction after completed gen 2 (LP = 2) preserves prior CRm = 0.5 after all-tie period
        // (verified deterministically by inspecting mean directly with stddev = 0.0 on a parallel SadeCr mechanism
        //  where non-0.5 values were recorded with 0.0 score)
        auto waf_cfg = load_json_config(R"({
            "classname": "RealLearningPeriodFunction",
            "learning_period": 2,
            "object": {
                "classname": "WeightedAverageFunction",
                "scoring_function": { "classname": "ImprovedPercentageScoringFunction" },
                "object_size": 20,
                "initial_value": 0.5
            }
        })", "test_bug7_waf_tie.json");
        auto waf_lpf = adef::make_and_setup_type<adef::RealLearningPeriodFunction>(waf_cfg, pm);
        repos->parameters()->store("target_index", std::size_t{ 0 });
        repos->population()->at(0)->set_fitness_value(10.0);
        repos->offspring()->at(0)->set_fitness_value(10.0);
        for (int i = 0; i < 4; ++i) {
            better_sel.select(repos, tie_param, waf_lpf); // records 0.85 with score 10.0 - 10.0 = 0.0
        }
        waf_lpf->record({ 2 }, "generation");
        waf_lpf->consolidate();
        if (!require(approx_equal(waf_lpf->generate(), 0.5),
                     "Step-like plateau ties (score=0.0) must preserve prior CRm=0.5 in WeightedAverageFunction, got " +
                         std::to_string(waf_lpf->generate()))) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// Bug 8: ControlParameter range-validated initialization
//        (Single & Multiple; constant fail-fast; Function rejection sampling)
// ============================================================================
bool test_bug8_control_parameter_initial_value_range(const adef::PrototypeManager& pm)
{
    // 8a. Out-of-range constant initial_value fails fast in setup() for both Single and Multiple
    //     (both Real and Integer, both ControlMechanism and IndirectControlMechanism)
    const std::vector<std::pair<std::string, std::string>> invalid_constant_configs = {
        { "single_real_high", R"({
            "classname": "RealControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
            "ControlParameter": { "classname": "RealSingleControlParameter", "initial_value": 1.5 },
            "ControlFunction": { "classname": "SingleControlFunction", "Function": { "classname": "RealConstantFunction", "object": 0.5 } },
            "ControlSelection": { "classname": "NonInfoControlSelection" },
            "ControlUpdate": []
        })" },
        { "single_real_low", R"({
            "classname": "RealControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.4, "upper_bound": 1.0 },
            "ControlParameter": { "classname": "RealSingleControlParameter", "initial_value": 0.3 },
            "ControlFunction": { "classname": "SingleControlFunction", "Function": { "classname": "RealConstantFunction", "object": 0.5 } },
            "ControlSelection": { "classname": "NonInfoControlSelection" },
            "ControlUpdate": []
        })" },
        { "multiple_real_high", R"({
            "classname": "RealControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
            "ControlParameter": { "classname": "RealMultipleControlParameter", "number_of_objects": 5, "initial_value": -0.1 },
            "ControlFunction": { "classname": "SingleControlFunction", "Function": { "classname": "RealConstantFunction", "object": 0.5 } },
            "ControlSelection": { "classname": "NonInfoControlSelection" },
            "ControlUpdate": []
        })" },
        { "multiple_int_oob", R"({
            "classname": "IntegerControlMechanism",
            "ControlRange": { "classname": "IntegerControlRange", "lower_bound": 1, "upper_bound": 5 },
            "ControlParameter": { "classname": "IntegerMultipleControlParameter", "number_of_objects": 3, "initial_value": 6 },
            "ControlFunction": { "classname": "SingleControlFunction", "Function": { "classname": "IntegerConstantFunction", "object": 2 } },
            "ControlSelection": { "classname": "NonInfoControlSelection" },
            "ControlUpdate": []
        })" },
        { "indirect_real_oob", R"({
            "classname": "RealIndirectControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
            "ControlParameter": { "classname": "RealSingleControlParameter", "initial_value": 2.0 },
            "ControlSelection": { "classname": "NonInfoControlSelection" },
            "ControlUpdate": [],
            "ControlMechanism": {
                "classname": "RealControlControlMechanism",
                "ControlRange": { "classname": "RealControlControlRange" },
                "ControlParameter": { "classname": "RealControlSingleControlParameter" },
                "ControlFunction": {
                    "classname": "SingleControlFunction",
                    "Function": { "classname": "RealControlConstantFunction", "object": { "classname": "RealConstantFunction", "object": 0.5 } }
                },
                "ControlSelection": { "classname": "NonInfoControlSelection" },
                "ControlUpdate": []
            }
        })" }
    };

    for (const auto& item : invalid_constant_configs) {
        auto cfg = load_json_config(item.second, "test_bug8_invalid_" + item.first + ".json");
        bool threw = false;
        try {
            (void)adef::make_and_setup_type<adef::BaseControlMechanism>(cfg, pm);
        }
        catch (const std::invalid_argument&) {
            threw = true;
        }
        if (!require(threw,
                     "Expected std::invalid_argument on out-of-range constant initial_value (" +
                         item.first + ")")) {
            return false;
        }
    }

    // 8b. Omitted initial_value with lower_bound > 0 (like DEPD [0.4, 1.0] and jDE [0.1, 1.0]) must succeed
    {
        auto cfg_single = load_json_config(R"({
            "classname": "RealControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.4, "upper_bound": 1.0 },
            "ControlParameter": { "classname": "RealSingleControlParameter" },
            "ControlFunction": { "classname": "SingleControlFunction", "Function": { "classname": "RealConstantFunction", "object": 0.5 } },
            "ControlSelection": { "classname": "NonInfoControlSelection" },
            "ControlUpdate": []
        })", "test_bug8_omitted_single.json");
        auto cm_s = adef::make_and_setup_type<adef::RealControlMechanism>(cfg_single, pm);
        auto repos = std::make_shared<TestRepository>();
        cm_s->init(repos);

        auto cfg_multi = load_json_config(R"({
            "classname": "RealControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.1, "upper_bound": 1.0 },
            "ControlParameter": { "classname": "RealMultipleControlParameter", "number_of_objects": 4 },
            "ControlFunction": { "classname": "SingleControlFunction", "Function": { "classname": "RealConstantFunction", "object": 0.5 } },
            "ControlSelection": { "classname": "NonInfoControlSelection" },
            "ControlUpdate": []
        })", "test_bug8_omitted_multi.json");
        auto cm_m = adef::make_and_setup_type<adef::RealControlMechanism>(cfg_multi, pm);
        cm_m->init(repos);
    }

    // 8c. Deterministic rejection sampling for Function-based initial_value through ControlMechanism
    //     (Single & Multiple, Real & Int)
    {
        auto real_captured = std::make_shared<std::vector<double>>();
        auto int_captured = std::make_shared<std::vector<int>>();

        class RealParamCaptureCU : public adef::ControlUpdate
        {
        public:
            explicit RealParamCaptureCU(std::shared_ptr<std::vector<double>> out) : out_(std::move(out)) {}
            void setup(const adef::Configuration&, const adef::PrototypeManager&) override {}
            void update(std::shared_ptr<adef::Repository>,
                        std::shared_ptr<adef::BaseControlParameter> parameter,
                        std::shared_ptr<adef::BaseFunction>) const override
            {
                auto typed = std::dynamic_pointer_cast<adef::ControlParameter<double>>(parameter);
                if (typed && out_) {
                    out_->clear();
                    for (std::size_t i = 0; i < typed->number_of_objects(); ++i) {
                        out_->push_back(typed->load(i));
                    }
                }
            }
        private:
            std::shared_ptr<std::vector<double>> out_;
            std::shared_ptr<adef::Prototype> clone_impl() const override
            {
                return std::make_shared<RealParamCaptureCU>(*this);
            }
        };

        class IntParamCaptureCU : public adef::ControlUpdate
        {
        public:
            explicit IntParamCaptureCU(std::shared_ptr<std::vector<int>> out) : out_(std::move(out)) {}
            void setup(const adef::Configuration&, const adef::PrototypeManager&) override {}
            void update(std::shared_ptr<adef::Repository>,
                        std::shared_ptr<adef::BaseControlParameter> parameter,
                        std::shared_ptr<adef::BaseFunction>) const override
            {
                auto typed = std::dynamic_pointer_cast<adef::ControlParameter<int>>(parameter);
                if (typed && out_) {
                    out_->clear();
                    for (std::size_t i = 0; i < typed->number_of_objects(); ++i) {
                        out_->push_back(typed->load(i));
                    }
                }
            }
        private:
            std::shared_ptr<std::vector<int>> out_;
            std::shared_ptr<adef::Prototype> clone_impl() const override
            {
                return std::make_shared<IntParamCaptureCU>(*this);
            }
        };

        adef::PrototypeManager local_pm;
        adef::register_type(local_pm);
        local_pm.register_type("RealCaptureCU", std::make_shared<RealParamCaptureCU>(real_captured));
        local_pm.register_type("IntCaptureCU", std::make_shared<IntParamCaptureCU>(int_captured));
        local_pm.register_type("SeqRealInit", std::make_shared<SequenceRealFunction>(
            std::vector<double>{ -0.5, 1.5, 0.25, 2.0, -1.0, 0.75, 0.0, 1.0 }));
        local_pm.register_type("SeqIntInit", std::make_shared<SequenceIntFunction>(
            std::vector<int>{ -1, 10, 3 }));

        auto repos = std::make_shared<TestRepository>();
        repos->parameters()->store("target_index", std::size_t{ 0 });

        // SingleControlParameter<double> via RealControlMechanism
        auto single_cfg = load_json_config(R"({
            "classname": "RealControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
            "ControlParameter": {
                "classname": "RealSingleControlParameter",
                "initial_value": { "classname": "SeqRealInit" }
            },
            "ControlFunction": {
                "classname": "SingleControlFunction",
                "Function": { "classname": "RealConstantFunction", "object": 0.5 }
            },
            "ControlSelection": { "classname": "NonInfoControlSelection" },
            "ControlUpdate": [ { "classname": "RealCaptureCU" } ]
        })", "test_bug8_fn_single_real.json");
        auto single_cm = adef::make_and_setup_type<adef::RealControlMechanism>(single_cfg, local_pm);
        single_cm->init(repos);
        single_cm->prepare(repos);
        if (!require(real_captured->size() == 1 && approx_equal((*real_captured)[0], 0.25),
                     "RealControlMechanism + SingleControlParameter<double> must reject -0.5, 1.5 and accept 0.25")) {
            return false;
        }

        // SingleControlParameter<int> via IntegerControlMechanism
        auto single_int_cfg = load_json_config(R"({
            "classname": "IntegerControlMechanism",
            "ControlRange": { "classname": "IntegerControlRange", "lower_bound": 1, "upper_bound": 5 },
            "ControlParameter": {
                "classname": "IntegerSingleControlParameter",
                "initial_value": { "classname": "SeqIntInit" }
            },
            "ControlFunction": {
                "classname": "SingleControlFunction",
                "Function": { "classname": "IntegerConstantFunction", "object": 2 }
            },
            "ControlSelection": { "classname": "NonInfoControlSelection" },
            "ControlUpdate": [ { "classname": "IntCaptureCU" } ]
        })", "test_bug8_fn_single_int.json");
        auto single_icm = adef::make_and_setup_type<adef::IntegerControlMechanism>(single_int_cfg, local_pm);
        single_icm->init(repos);
        single_icm->prepare(repos);
        if (!require(int_captured->size() == 1 && (*int_captured)[0] == 3,
                     "IntegerControlMechanism + SingleControlParameter<int> must reject -1, 10 and accept 3")) {
            return false;
        }

        // MultipleControlParameter<double> via RealControlMechanism
        auto multi_cfg = load_json_config(R"({
            "classname": "RealControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
            "ControlParameter": {
                "classname": "RealMultipleControlParameter",
                "number_of_objects": 4,
                "initial_value": { "classname": "SeqRealInit" }
            },
            "ControlFunction": {
                "classname": "SingleControlFunction",
                "Function": { "classname": "RealConstantFunction", "object": 0.5 }
            },
            "ControlSelection": { "classname": "NonInfoControlSelection" },
            "ControlUpdate": [ { "classname": "RealCaptureCU" } ]
        })", "test_bug8_fn_multi_real.json");
        auto multi_cm = adef::make_and_setup_type<adef::RealControlMechanism>(multi_cfg, local_pm);
        multi_cm->init(repos);
        multi_cm->prepare(repos);
        const std::vector<double> expected_multi = { 0.25, 0.75, 0.0, 1.0 };
        if (!require(real_captured->size() == expected_multi.size(),
                     "MultipleControlParameter<double> expected 4 initialized values")) {
            return false;
        }
        for (std::size_t idx = 0; idx < expected_multi.size(); ++idx) {
            if (!require(approx_equal((*real_captured)[idx], expected_multi[idx]),
                         "MultipleControlParameter<double> resampled value mismatch at index " +
                             std::to_string(idx))) {
                return false;
            }
        }

        // Always-invalid initial_value Function must fail fast instead of looping infinitely
        auto bad_fn_cfg = load_json_config(R"({
            "classname": "RealControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
            "ControlParameter": {
                "classname": "RealSingleControlParameter",
                "initial_value": { "classname": "RealConstantFunction", "object": 2.0 }
            },
            "ControlFunction": {
                "classname": "SingleControlFunction",
                "Function": { "classname": "RealConstantFunction", "object": 0.5 }
            },
            "ControlSelection": { "classname": "NonInfoControlSelection" },
            "ControlUpdate": []
        })", "test_bug8_fn_always_invalid.json");
        auto bad_cm = adef::make_and_setup_type<adef::RealControlMechanism>(bad_fn_cfg, local_pm);
        bool threw_exhausted = false;
        try {
            bad_cm->init(repos);
        }
        catch (const std::runtime_error&) {
            threw_exhausted = true;
        }
        if (!require(threw_exhausted,
                     "Always-out-of-range Function initial_value must throw std::runtime_error")) {
            return false;
        }

        // 8d. Large-sample SDE N(0.5, 0.15) initialization through SdeFControlMechanism:
        //     10,000 initial F values must ALL lie within [0.0, 1.0] before generation 1 begins!
        auto sde_cfg = load_json_config(R"({
            "classname": "SdeFControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
            "ControlParameter": {
                "classname": "RealMultipleControlParameter",
                "number_of_objects": 10000,
                "initial_value": {
                    "classname": "RealNormalDisFunction",
                    "mean": { "classname": "RealConstantFunction", "object": 0.5 },
                    "stddev": { "classname": "RealConstantFunction", "object": 0.15 }
                }
            },
            "ControlFunction": {
                "classname": "SingleControlFunction",
                "Function": { "classname": "RealConstantFunction", "object": 0.5 }
            },
            "ControlSelection": { "classname": "NonInfoControlSelection" },
            "ControlUpdate": [ { "classname": "RealCaptureCU" } ]
        })", "test_bug8_sde_10000.json");
        auto sde_cm = adef::make_and_setup_type<adef::SdeFControlMechanism>(sde_cfg, local_pm);
        auto sde_repos = std::make_shared<TestRepository>();
        sde_repos->set_random(std::make_shared<adef::Random>(2026u));
        sde_repos->parameters()->store("target_index", std::size_t{ 0 });
        adef::RealControlRange range(0.0, 1.0);
        sde_cm->init(sde_repos);
        sde_cm->prepare(sde_repos);

        if (!require(real_captured->size() == 10000,
                     "Expected 10000 SDE initial F values")) {
            return false;
        }
        for (std::size_t idx = 0; idx < 10000; ++idx) {
            const double v = (*real_captured)[idx];
            if (!require(std::isfinite(v) && range.is_valid(v),
                         "SDE initial F value out of [0.0, 1.0] at index " + std::to_string(idx) +
                             ": " + std::to_string(v))) {
                return false;
            }
        }
    }

    return true;
}

// ============================================================================
// Bug 9: SDE synchronous parent-generation F snapshot across 3 generations
//        through DEMutation, plus determinism and clone isolation
// ============================================================================
bool test_bug9_sde_synchronous_parent_snapshot()
{
    constexpr std::size_t kPop = 5;

    auto run_3_gens = [&](adef::Random::SeedType seed,
                          std::shared_ptr<std::vector<std::vector<double>>> observed_snapshots,
                          const std::string& tag) {
        adef::PrototypeManager local_pm;
        adef::register_type(local_pm);
        local_pm.register_type("CapturingStatistics", std::make_shared<CapturingStatistics>());
        local_pm.register_type("InitSeqFn", std::make_shared<SequenceRealFunction>(
            std::vector<double>{ -0.2, 0.11, 1.3, 0.22, 0.33, 0.44, 0.55 }, 0u));
        local_pm.register_type("SnapshotInspectingSdeFControlUpdate",
                               std::make_shared<SnapshotInspectingSdeFControlUpdate>(observed_snapshots));

        auto prob_cfg = load_json_config(
            R"({"classname":"Sphere","dimension_of_decision_space":3})",
            "test_bug9_prob_" + tag + ".json");
        auto prob = adef::make_and_setup_type<adef::Problem>(prob_cfg, local_pm);

        auto pop_cfg = load_json_config(
            R"({"classname":"Population","population_size":5,"Individual":{"classname":"Individual"}})",
            "test_bug9_pop_" + tag + ".json");
        auto pop = adef::make_and_setup_type<adef::Population>(pop_cfg, local_pm);

        auto stats_cfg = load_json_config(
            R"({"classname":"CapturingStatistics","item":["f"]})",
            "test_bug9_stats_" + tag + ".json");
        auto stats = adef::make_and_setup_type<CapturingStatistics>(stats_cfg, local_pm);

        auto mut_cfg = load_json_config(R"({
            "classname": "DEMutation",
            "DEVariantX": { "classname": "DERand" },
            "DEVariantY": { "classname": "DEVariantY", "number_of_difference_vector": 1 },
            "F": {
                "classname": "SdeFControlMechanism",
                "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
                "ControlParameter": {
                    "classname": "RealMultipleControlParameter",
                    "number_of_objects": 5,
                    "initial_value": { "classname": "InitSeqFn" }
                },
                "ControlFunction": {
                    "classname": "MultipleControlFunction",
                    "number_of_functions": 5,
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
                "ControlUpdate": [ { "classname": "SnapshotInspectingSdeFControlUpdate" } ]
            }
        })", "test_bug9_mut_" + tag + ".json");
        auto proto_mut = adef::make_and_setup_type<adef::DEMutation>(mut_cfg, local_pm);
        auto mutation = proto_mut->clone();

        auto repos = std::make_shared<TestRepository>();
        repos->set_random(std::make_shared<adef::Random>(seed));
        repos->set_problem(prob);
        repos->set_population(pop);
        repos->set_statistics(stats);
        prob->init(repos);
        pop->init(repos);
        repos->set_offspring(pop->empty_clone());

        for (std::size_t i = 0; i < kPop; ++i) {
            for (std::size_t d = 0; d < 3; ++d) {
                pop->at(i)->variables(d) = static_cast<double>(i + 1) + 0.1 * static_cast<double>(d);
            }
        }

        mutation->init(repos);
        for (int gen = 0; gen < 3; ++gen) {
            mutation->mutate(repos);
        }

        return stats->recorded(adef::Statistics::Item::f);
    };

    auto snaps_a = std::make_shared<std::vector<std::vector<double>>>();
    auto snaps_b = std::make_shared<std::vector<std::vector<double>>>();
    const auto f_hist_a = run_3_gens(2026u, snaps_a, "a");
    const auto f_hist_b = run_3_gens(2026u, snaps_b, "b");

    if (!require(f_hist_a.size() == 3 && snaps_a->size() == 3 * kPop,
                 "SDE synchronous test expected 3 generations x 5 snapshot observations")) {
        return false;
    }

    // Initial snapshot (using SdeFControlMechanism's unified default fractional repair policy:
    // -0.2 -> 0.2, 0.11 -> 0.11, 1.3 -> 0.3, 0.22 -> 0.22, 0.33 -> 0.33)
    const std::vector<double> expected_init = { 0.2, 0.11, 0.3, 0.22, 0.33 };

    // Gen 1 (indices 0..4): every individual observes exact initial snapshot
    for (std::size_t i = 0; i < kPop; ++i) {
        bool match = ((*snaps_a)[i].size() == expected_init.size());
        for (std::size_t j = 0; match && j < expected_init.size(); ++j) {
            match = approx_equal((*snaps_a)[i][j], expected_init[j]);
        }
        if (!require(match,
                     "SDE gen 1 individual " + std::to_string(i) +
                         " did not observe exact initial F snapshot")) {
            return false;
        }
    }
    // Gen 2 (indices 5..9): every individual observes exact gen 1 complete F array
    for (std::size_t i = 0; i < kPop; ++i) {
        if (!require((*snaps_a)[kPop + i] == f_hist_a[0],
                     "SDE gen 2 individual " + std::to_string(i) +
                         " did not observe exact gen 1 F snapshot")) {
            return false;
        }
    }
    // Gen 3 (indices 10..14): every individual observes exact gen 2 complete F array
    for (std::size_t i = 0; i < kPop; ++i) {
        if (!require((*snaps_a)[2 * kPop + i] == f_hist_a[1],
                     "SDE gen 3 individual " + std::to_string(i) +
                         " did not observe exact gen 2 F snapshot")) {
            return false;
        }
    }

    // Same-seed determinism
    if (!require(f_hist_a == f_hist_b && *snaps_a == *snaps_b,
                 "SDE synchronous parent snapshot must be deterministic for same seed")) {
        return false;
    }

    // Legacy update() with SingleControlParameter: index 1 in the same generation must NOT see index 0's write,
    // and generation 2 (repeating index 0) MUST refresh the snapshot cleanly.
    {
        adef::PrototypeManager local_pm;
        adef::register_type(local_pm);
        auto single_snaps = std::make_shared<std::vector<std::vector<double>>>();
        local_pm.register_type("SingleInspectCU",
                               std::make_shared<SnapshotInspectingSdeFControlUpdate>(single_snaps));
        local_pm.register_type("SingleSeqFn",
                               std::make_shared<SequenceRealFunction>(std::vector<double>{ 0.9, 0.4 }, 1u));

        auto cm_cfg = load_json_config(R"({
            "classname": "SdeFControlMechanism",
            "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
            "ControlParameter": {
                "classname": "RealSingleControlParameter",
                "initial_value": 0.2
            },
            "ControlFunction": {
                "classname": "SingleControlFunction",
                "Function": { "classname": "SingleSeqFn" }
            },
            "ControlSelection": { "classname": "NonInfoControlSelection" },
            "ControlUpdate": [ { "classname": "SingleInspectCU" } ]
        })", "test_bug9_single_legacy.json");
        auto cm = adef::make_and_setup_type<adef::SdeFControlMechanism>(cm_cfg, local_pm);

        auto repos = std::make_shared<TestRepository>();
        repos->set_random(std::make_shared<adef::Random>(123u));
        repos->set_population(make_population_with_fitness({ 1.0, 2.0 }, local_pm, "bug9_single_p"));
        cm->init(repos);

        // Gen 1, idx 0: observes 0.2, writes 0.9
        repos->parameters()->store("target_index", std::size_t{ 0 });
        cm->prepare(repos);
        (void)cm->generate(repos);

        // Gen 1, idx 1: must STILL observe 0.2 (NOT 0.9!)
        repos->parameters()->store("target_index", std::size_t{ 1 });
        cm->prepare(repos);
        (void)cm->generate(repos);

        // Gen 2, idx 0: repeats idx 0 -> refreshes snapshot to gen 1's written value (0.4)
        repos->parameters()->store("target_index", std::size_t{ 0 });
        cm->prepare(repos);

        if (!require(single_snaps->size() == 3 &&
                         approx_equal((*single_snaps)[0][0], 0.2) &&
                         approx_equal((*single_snaps)[1][0], 0.2) &&
                         approx_equal((*single_snaps)[2][0], 0.4),
                     "SdeFControlMechanism legacy update() with SingleControlParameter must preserve same-gen snapshot")) {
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

    if (!test_bug1_median_function(pm)) {
        return 1;
    }
    if (!test_bug2_weighted_average_function(pm)) {
        return 1;
    }
    if (!test_bug3_learning_period_timing(pm)) {
        return 1;
    }
    if (!test_bug4_sansde_score_size_retention(pm)) {
        return 1;
    }
    if (!test_bug5_depd_f_function(pm)) {
        return 1;
    }
    if (!test_bug6_isade_functions(pm)) {
        return 1;
    }
    if (!test_bug7_tie_handling_consistency(pm)) {
        return 1;
    }
    if (!test_bug8_control_parameter_initial_value_range(pm)) {
        return 1;
    }
    if (!test_bug9_sde_synchronous_parent_snapshot()) {
        return 1;
    }

    std::cout << "All adaptive DE behavioral bugfix regression tests (Issue #33) passed."
              << std::endl;
    return 0;
}
