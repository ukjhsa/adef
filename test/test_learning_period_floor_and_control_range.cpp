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
#include <utility>
#include <vector>

#include "adef.h"
#include "Configuration.h"
#include "Individual.h"
#include "Parameters.h"
#include "Population.h"
#include "PrototypeManager.h"
#include "Random.h"
#include "Repository.h"
#include "cm/ControlMechanism.h"
#include "cm/SadeCrControlMechanism.h"
#include "cm/cf/func/Function.h"
#include "cm/cf/func/LearningPeriodFunction.h"
#include "cm/cf/func/MedianFunction.h"
#include "cm/cf/func/RouletteWheelSelectionFunction.h"
#include "cm/cf/func/WeightedAverageFunction.h"
#include "cm/cr/ControlRange.h"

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

    void set_random(std::shared_ptr<adef::Random> rng)
    {
        random_ = std::move(rng);
    }

    void set_population(std::shared_ptr<adef::Population> pop)
    {
        population_ = std::move(pop);
    }

    void set_offspring(std::shared_ptr<adef::Population> offspring)
    {
        offspring_ = std::move(offspring);
    }
};

std::shared_ptr<TestRepository> make_repos(adef::Random::SeedType seed)
{
    auto repos = std::make_shared<TestRepository>();
    repos->set_random(std::make_shared<adef::Random>(seed));
    return repos;
}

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
        "test_i34_pop_" + tag + ".json");
    auto pop = adef::make_and_setup_type<adef::Population>(cfg, pm);
    for (std::size_t idx = 0; idx < fitnesses.size(); ++idx) {
        pop->at(idx)->set_fitness_value(fitnesses[idx]);
    }
    return pop;
}

class CountingRealFunction : public adef::RealFunction
{
public:
    void setup(const adef::Configuration&, const adef::PrototypeManager&) override
    {
    }

    double generate() override
    {
        return static_cast<double>(update_count_);
    }

    void consolidate() override
    {
        ++update_count_;
    }

    unsigned int number_of_parameters() const override
    {
        return 0;
    }

private:
    int update_count_ = 0;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<CountingRealFunction>(*this);
    }
};

// ============================================================================
// 1. LearningPeriodFunction modes: fixed_period (default & explicit),
//    sliding_window, invalid mode rejection, warm-up, empty-generation age
//    eviction, and clone() isolation across Median, WeightedAverage, and RWS
// ============================================================================
bool test_learning_period_mode_parsing_and_schedule()
{
    adef::PrototypeManager pm;
    adef::register_type(pm);
    pm.register_type("CountingRealFunction", std::make_shared<CountingRealFunction>());

    // 1a. Omitted mode defaults to fixed_period; explicit fixed_period and sliding_window parse cleanly
    {
        auto cfg_default = load_json_config(R"({
            "classname": "RealLearningPeriodFunction",
            "learning_period": 3,
            "object": { "classname": "CountingRealFunction" }
        })", "test_i34_lp_default.json");
        auto lpf_default = adef::make_and_setup_type<adef::RealLearningPeriodFunction>(cfg_default, pm);
        if (!require(lpf_default->mode() == adef::LearningPeriodMode::FixedPeriod &&
                         lpf_default->learning_period() == 3u,
                     "Omitted LearningPeriodFunction mode must default to FixedPeriod")) {
            return false;
        }

        auto cfg_fixed = load_json_config(R"({
            "classname": "RealLearningPeriodFunction",
            "learning_period": 3,
            "mode": "fixed_period",
            "object": { "classname": "CountingRealFunction" }
        })", "test_i34_lp_fixed.json");
        auto lpf_fixed = adef::make_and_setup_type<adef::RealLearningPeriodFunction>(cfg_fixed, pm);
        if (!require(lpf_fixed->mode() == adef::LearningPeriodMode::FixedPeriod,
                     "Explicit fixed_period mode did not parse to FixedPeriod")) {
            return false;
        }

        auto cfg_sliding = load_json_config(R"({
            "classname": "RealLearningPeriodFunction",
            "learning_period": 3,
            "mode": "sliding_window",
            "object": { "classname": "CountingRealFunction" }
        })", "test_i34_lp_sliding.json");
        auto lpf_sliding = adef::make_and_setup_type<adef::RealLearningPeriodFunction>(cfg_sliding, pm);
        if (!require(lpf_sliding->mode() == adef::LearningPeriodMode::SlidingWindow,
                     "Explicit sliding_window mode did not parse to SlidingWindow")) {
            return false;
        }

        // Schedule check for LP = 3 across completed gens 1..8 (natural G without G-1 offset):
        // prepare() never triggers consolidation.
        // fixed_period consolidates at gens 3, 6 => counts [0, 0, 1, 1, 1, 2, 2, 2]
        // sliding_window consolidates at gens 3, 4, 5, 6, 7, 8 => counts [0, 0, 1, 2, 3, 4, 5, 6]
        for (int gen = 1; gen <= 8; ++gen) {
            lpf_default->prepare();
            lpf_fixed->prepare();
            lpf_sliding->prepare();

            lpf_default->record({ gen }, "generation");
            lpf_default->consolidate();
            lpf_fixed->record({ gen }, "generation");
            lpf_fixed->consolidate();
            lpf_sliding->record({ gen }, "generation");
            lpf_sliding->consolidate();

            const double expected_fixed = static_cast<double>(gen / 3);
            const double expected_sliding = (gen >= 3) ? static_cast<double>(gen - 2) : 0.0;
            if (!require(approx_equal(lpf_default->generate(), expected_fixed) &&
                             approx_equal(lpf_fixed->generate(), expected_fixed) &&
                             approx_equal(lpf_sliding->generate(), expected_sliding),
                         "Schedule mismatch at gen " + std::to_string(gen))) {
                return false;
            }
        }

        // Same-generation deduplication in sliding_window mode
        for (int repeat = 0; repeat < 4; ++repeat) {
            lpf_sliding->record({ 8 }, "generation");
            lpf_sliding->consolidate();
        }
        if (!require(approx_equal(lpf_sliding->generate(), 6.0),
                     "Repeated sliding_window consolidate() at same generation must deduplicate")) {
            return false;
        }

        // LP = 0 and gen <= 0 safely do nothing in sliding_window mode
        auto cfg_zero = load_json_config(R"({
            "classname": "RealLearningPeriodFunction",
            "learning_period": 0,
            "mode": "sliding_window",
            "object": { "classname": "CountingRealFunction" }
        })", "test_i34_lp_zero.json");
        auto lpf_zero = adef::make_and_setup_type<adef::RealLearningPeriodFunction>(cfg_zero, pm);
        lpf_zero->record({ 5 }, "generation");
        lpf_zero->consolidate();
        if (!require(approx_equal(lpf_zero->generate(), 0.0),
                     "sliding_window with learning_period=0 must never trigger consolidate")) {
            return false;
        }

        auto lpf_nonpos = adef::make_and_setup_type<adef::RealLearningPeriodFunction>(cfg_sliding, pm);
        lpf_nonpos->record({ 0 }, "generation");
        lpf_nonpos->consolidate();
        lpf_nonpos->record({ -2 }, "generation");
        lpf_nonpos->consolidate();
        if (!require(approx_equal(lpf_nonpos->generate(), 0.0),
                     "sliding_window with gen <= 0 must never trigger consolidate")) {
            return false;
        }
    }

    // 1b. Invalid mode strings and non-string mode values fail fast with std::invalid_argument
    const std::vector<std::string> invalid_modes = {
        R"("unknown")",
        R"("")",
        R"("FIXED_PERIOD")",
        R"(123)",
        R"(true)",
        R"([])"
    };
    for (std::size_t idx = 0; idx < invalid_modes.size(); ++idx) {
        auto cfg = load_json_config(
            R"({"classname":"RealLearningPeriodFunction","learning_period":3,"mode":)" +
                invalid_modes[idx] +
                R"(,"object":{"classname":"CountingRealFunction"}})",
            "test_i34_lp_bad_mode_" + std::to_string(idx) + ".json");
        bool threw = false;
        try {
            (void)adef::make_and_setup_type<adef::RealLearningPeriodFunction>(cfg, pm);
        }
        catch (const std::invalid_argument&) {
            threw = true;
        }
        if (!require(threw, "Invalid LearningPeriodFunction mode " + invalid_modes[idx] + " must throw std::invalid_argument")) {
            return false;
        }
    }

    return true;
}

bool test_sliding_window_median_function(const adef::PrototypeManager& pm)
{
    // 1a. Warm-up, trailing-LP window, and strict generation-age eviction across empty generations
    {
        auto cfg = load_json_config(R"({
            "classname": "RealLearningPeriodFunction",
            "learning_period": 3,
            "mode": "sliding_window",
            "object": {
                "classname": "RealMedianFunction",
                "storage_size": 2,
                "initial_value": 0.5
            }
        })", "test_i34_sw_median.json");
        auto lpf = adef::make_and_setup_type<adef::RealLearningPeriodFunction>(cfg, pm);
        lpf->init(make_repos(101u));

        // Gen 1: warm-up (stays 0.5). Record 3 entries {0.1, 0.1, 0.1} (> storage_size=2 to prove
        // eviction is by generation age, not scalar entry count), then consolidate end of gen 1.
        lpf->prepare();
        if (!require(approx_equal(lpf->generate(), 0.5), "Median SW gen 1 must stay at initial_value 0.5")) {
            return false;
        }
        lpf->record({ 0.1 }, "object");
        lpf->record({ 0.1 }, "object");
        lpf->record({ 0.1 }, "object");
        lpf->record({ 1 }, "generation");
        lpf->consolidate();

        // Gen 2: warm-up (stays 0.5). Empty generation (0 records).
        lpf->prepare();
        if (!require(approx_equal(lpf->generate(), 0.5), "Median SW gen 2 must stay at initial_value 0.5")) {
            return false;
        }
        lpf->record({ 2 }, "generation");
        lpf->consolidate();

        // Gen 3: warm-up (stays 0.5). Record 2 entries {0.9, 0.9}, then consolidate end of gen 3 (G = LP = 3).
        lpf->prepare();
        if (!require(approx_equal(lpf->generate(), 0.5), "Median SW gen 3 must stay at initial_value 0.5")) {
            return false;
        }
        lpf->record({ 0.9 }, "object");
        lpf->record({ 0.9 }, "object");
        lpf->record({ 3 }, "generation");
        lpf->consolidate();

        // Gen 4 (uses consolidated trailing window [1, 3] = {0.1, 0.1, 0.1, 0.9, 0.9} -> median 0.1).
        lpf->prepare();
        if (!require(approx_equal(lpf->generate(), 0.1),
                     "Median SW gen 4 window [1,3] expected 0.1, got " + std::to_string(lpf->generate()))) {
            return false;
        }

        // Clone mid-run at gen 4 (active_generation = 4) to verify deep-copy isolation of generation-tagged buckets.
        auto lpf_clone = lpf->clone();
        // Original records {0.3, 0.3} in gen 4; clone leaves gen 4 empty.
        lpf->record({ 0.3 }, "object");
        lpf->record({ 0.3 }, "object");

        // End of Gen 4 consolidation (window [2, 4]):
        // - Clone has gen 1 evicted across empty gens 2 & 4 -> {0.9, 0.9} -> median 0.9!
        // - Original has {0.9, 0.9, 0.3, 0.3} -> median 0.6!
        lpf->record({ 4 }, "generation");
        lpf->consolidate();
        lpf_clone->record({ 4 }, "generation");
        lpf_clone->consolidate();

        // Gen 5 pre-reproduction sees consolidated window [2, 4]
        lpf->prepare();
        lpf_clone->prepare();
        if (!require(approx_equal(lpf->generate(), 0.6) &&
                         approx_equal(lpf_clone->generate(), 0.9),
                     "Median SW gen 5 clone isolation or empty-gen eviction failed: orig=" +
                         std::to_string(lpf->generate()) + ", clone=" +
                         std::to_string(lpf_clone->generate()))) {
            return false;
        }

        // Empty gen 5 on clone -> end of gen 5 consolidation (window [3, 5]): gen 3 still alive -> 0.9
        lpf_clone->record({ 5 }, "generation");
        lpf_clone->consolidate();
        lpf_clone->prepare();
        if (!require(approx_equal(lpf_clone->generate(), 0.9),
                     "Median SW gen 6 clone window [3,5] expected 0.9")) {
            return false;
        }

        // Empty gen 6 on clone -> end of gen 6 consolidation (window [4, 6]): gen 3 evicted -> empty window preserves 0.9
        lpf_clone->record({ 6 }, "generation");
        lpf_clone->consolidate();
        lpf_clone->prepare();
        if (!require(approx_equal(lpf_clone->generate(), 0.9),
                     "Median SW gen 7 empty window [4,6] must preserve prior median 0.9")) {
            return false;
        }

        // Record 0.25 in gen 7 -> end of gen 7 consolidation (window [5, 7]): only 0.25 present (proves gen 1 & gen 3 truly evicted)
        lpf_clone->record({ 0.25 }, "object");
        lpf_clone->record({ 7 }, "generation");
        lpf_clone->consolidate();
        lpf_clone->prepare();
        if (!require(approx_equal(lpf_clone->generate(), 0.25),
                     "Median SW gen 8 window [5,7] expected 0.25 after full prior eviction")) {
            return false;
        }
    }

    // 1b. IntegerMedianFunction with LP = 1 in sliding_window mode + storage_size = 0 no-op
    {
        auto cfg_int = load_json_config(R"({
            "classname": "IntegerLearningPeriodFunction",
            "learning_period": 1,
            "mode": "sliding_window",
            "object": {
                "classname": "IntegerMedianFunction",
                "storage_size": 10,
                "initial_value": 5
            }
        })", "test_i34_sw_int_median.json");
        auto lpf = adef::make_and_setup_type<adef::IntegerLearningPeriodFunction>(cfg_int, pm);
        lpf->prepare();
        if (!require(lpf->generate() == 5, "IntegerMedian SW LP=1 gen 1 must stay 5")) {
            return false;
        }
        lpf->record({ 20 }, "object");
        lpf->record({ 1 }, "generation");
        lpf->consolidate();
        lpf->prepare();
        if (!require(lpf->generate() == 20, "IntegerMedian SW LP=1 gen 2 expected 20")) {
            return false;
        }
        // Empty gen 2 -> end of gen 2 evicts gen 1, preserves 20 for gen 3
        lpf->record({ 2 }, "generation");
        lpf->consolidate();
        lpf->prepare();
        if (!require(lpf->generate() == 20, "IntegerMedian SW LP=1 empty gen 3 must preserve 20")) {
            return false;
        }
        lpf->record({ 8 }, "object");
        lpf->record({ 3 }, "generation");
        lpf->consolidate();
        lpf->prepare();
        if (!require(lpf->generate() == 8, "IntegerMedian SW LP=1 gen 4 expected 8")) {
            return false;
        }

        auto cfg_zero = load_json_config(R"({
            "classname": "RealLearningPeriodFunction",
            "learning_period": 1,
            "mode": "sliding_window",
            "object": {
                "classname": "RealMedianFunction",
                "storage_size": 0,
                "initial_value": 0.42
            }
        })", "test_i34_sw_median_zero.json");
        auto lpf_zero = adef::make_and_setup_type<adef::RealLearningPeriodFunction>(cfg_zero, pm);
        lpf_zero->prepare();
        lpf_zero->record({ 0.99 }, "object");
        lpf_zero->record({ 1 }, "generation");
        lpf_zero->consolidate();
        lpf_zero->prepare();
        if (!require(approx_equal(lpf_zero->generate(), 0.42),
                     "Median SW storage_size=0 must safely preserve initial_value")) {
            return false;
        }
    }

    return true;
}

bool test_sliding_window_weighted_average_function(const adef::PrototypeManager& pm)
{
    auto cfg = load_json_config(R"({
        "classname": "RealLearningPeriodFunction",
        "learning_period": 3,
        "mode": "sliding_window",
        "object": {
            "classname": "WeightedAverageFunction",
            "scoring_function": { "classname": "ImprovedPercentageScoringFunction" },
            "object_size": 2,
            "initial_value": 0.5
        }
    })", "test_i34_sw_waf.json");
    auto lpf = adef::make_and_setup_type<adef::RealLearningPeriodFunction>(cfg, pm);
    lpf->init(make_repos(202u));

    // Gen 1: warm-up (stays 0.5). Record huge delta-f = 100.0 with CR = 0.1.
    lpf->prepare();
    if (!require(approx_equal(lpf->generate(), 0.5), "WAF SW gen 1 must stay 0.5")) {
        return false;
    }
    lpf->record({ 0.1 }, make_individual(100.0), make_individual(0.0), "object");
    lpf->record({ 1 }, "generation");
    lpf->consolidate();

    // Gen 2: warm-up (stays 0.5). Empty generation.
    lpf->prepare();
    if (!require(approx_equal(lpf->generate(), 0.5), "WAF SW gen 2 must stay 0.5")) {
        return false;
    }
    lpf->record({ 2 }, "generation");
    lpf->consolidate();

    // Gen 3: warm-up (stays 0.5). Record (0.9, df=100) and (0.9, df=300).
    lpf->prepare();
    if (!require(approx_equal(lpf->generate(), 0.5), "WAF SW gen 3 must stay 0.5")) {
        return false;
    }
    lpf->record({ 0.9 }, make_individual(100.0), make_individual(0.0), "object");
    lpf->record({ 0.9 }, make_individual(300.0), make_individual(0.0), "object");
    // End of Gen 3 (G = LP = 3): window [1, 3] has (0.1, df=100), (0.9, df=100), (0.9, df=300) => (10 + 360)/500 = 0.74!
    lpf->record({ 3 }, "generation");
    lpf->consolidate();

    // Gen 4 pre-reproduction observes consolidated window [1, 3] -> 0.74
    lpf->prepare();
    if (!require(approx_equal(lpf->generate(), 0.74),
                 "WAF SW gen 4 window [1,3] expected 0.74, got " + std::to_string(lpf->generate()))) {
        return false;
    }

    // Clone mid-window at gen 4 (active_generation = 4)
    auto lpf_clone = lpf->clone();
    // Original records (0.3, df=400) in gen 4; clone leaves gen 4 empty!
    lpf->record({ 0.3 }, make_individual(400.0), make_individual(0.0), "object");

    // End of Gen 4 consolidation (window [2, 4]): gen 1 (0.1, df=100) is evicted across empty gen 2!
    // - Clone has only gen 3 (0.9, df=400) => 0.9!
    // - Original has gen 3 (0.9, df=400) + gen 4 (0.3, df=400) => 0.6!
    lpf->record({ 4 }, "generation");
    lpf->consolidate();
    lpf_clone->record({ 4 }, "generation");
    lpf_clone->consolidate();
    lpf->prepare();
    lpf_clone->prepare();
    if (!require(approx_equal(lpf->generate(), 0.6) &&
                     approx_equal(lpf_clone->generate(), 0.9),
                 "WAF SW gen 5 eviction / clone isolation failed: orig=" +
                     std::to_string(lpf->generate()) + ", clone=" +
                     std::to_string(lpf_clone->generate()))) {
        return false;
    }

    // Empty gens 5 & 6 on clone -> end of gen 6 window [4, 6] is empty => must preserve 0.9 (never collapse to 0.0)
    lpf_clone->record({ 5 }, "generation");
    lpf_clone->consolidate();
    lpf_clone->record({ 6 }, "generation");
    lpf_clone->consolidate();
    lpf_clone->prepare();
    if (!require(approx_equal(lpf_clone->generate(), 0.9),
                 "WAF SW gen 7 empty window must preserve prior value 0.9")) {
        return false;
    }

    // All-tie records in gen 7 (df = 0.0) -> end of gen 7 window [5, 7] still preserves 0.9
    lpf_clone->record({ 0.1 }, make_individual(5.0), make_individual(5.0), "object");
    lpf_clone->record({ 7 }, "generation");
    lpf_clone->consolidate();
    lpf_clone->prepare();
    if (!require(approx_equal(lpf_clone->generate(), 0.9),
                 "WAF SW gen 8 all-tie window must preserve prior value 0.9")) {
        return false;
    }

    // Positive record (0.2, df=1.0) in gen 8 -> end of gen 8 window [6, 8] updates cleanly to 0.2
    lpf_clone->record({ 0.2 }, make_individual(1.0), make_individual(0.0), "object");
    lpf_clone->record({ 8 }, "generation");
    lpf_clone->consolidate();
    lpf_clone->prepare();
    if (!require(approx_equal(lpf_clone->generate(), 0.2),
                 "WAF SW gen 9 expected 0.2 after full prior eviction")) {
        return false;
    }

    return true;
}

bool test_sliding_window_roulette_wheel_selection(const adef::PrototypeManager& pm)
{
    auto make_sw_rws = [&](double floor_val, const std::string& tag) {
        auto cfg = load_json_config(
            R"({
                "classname": "IntegerLearningPeriodFunction",
                "learning_period": 3,
                "mode": "sliding_window",
                "object": {
                    "classname": "IntegerRouletteWheelSelectionFunction",
                    "scoring_function": { "classname": "SuccessScoringFunction" },
                    "score_size": 2,
                    "probability_floor": )" + std::to_string(floor_val) + R"(,
                    "object": [0, 1]
                }
            })",
            "test_i34_sw_rws_" + tag + ".json");
        return adef::make_and_setup_type<adef::IntegerLearningPeriodFunction>(cfg, pm);
    };

    auto parent = make_individual(10.0);
    auto win = make_individual(5.0);
    auto loss = make_individual(15.0);

    // Test with strict zero floor (0.0) and positive floor (0.1) in sliding_window mode
    auto lpf_strict = make_sw_rws(0.0, "strict");
    auto lpf_floor = make_sw_rws(0.1, "floor");
    lpf_strict->init(make_repos(301u));
    lpf_floor->init(make_repos(302u));

    // Gen 1 (warm-up): cand 0 wins 5/5, cand 1 loses 0/5
    lpf_strict->prepare();
    lpf_floor->prepare();
    for (int i = 0; i < 5; ++i) {
        lpf_strict->record({ 0 }, parent, win, "object");
        lpf_strict->record({ 1 }, parent, loss, "object");
        lpf_floor->record({ 0 }, parent, win, "object");
        lpf_floor->record({ 1 }, parent, loss, "object");
    }
    lpf_strict->record({ 1 }, "generation");
    lpf_strict->consolidate();
    lpf_floor->record({ 1 }, "generation");
    lpf_floor->consolidate();

    // Gen 2 (warm-up): empty generation (0 records) -> still uniform during warm-up!
    lpf_strict->prepare();
    lpf_floor->prepare();
    {
        int c0 = 0;
        for (int i = 0; i < 1000; ++i) {
            if (lpf_strict->generate() == 0) {
                ++c0;
            }
        }
        if (!require(c0 >= 400 && c0 <= 600,
                     "RWS SW gen 2 warm-up must stay uniform, got c0=" + std::to_string(c0))) {
            return false;
        }
    }
    lpf_strict->record({ 2 }, "generation");
    lpf_strict->consolidate();
    lpf_floor->record({ 2 }, "generation");
    lpf_floor->consolidate();

    // Gen 3 (warm-up): cand 0 loses 0/5, cand 1 wins 5/5, then end of gen 3 consolidates window [1, 3]
    lpf_strict->prepare();
    lpf_floor->prepare();
    for (int i = 0; i < 5; ++i) {
        lpf_strict->record({ 0 }, parent, loss, "object");
        lpf_strict->record({ 1 }, parent, win, "object");
        lpf_floor->record({ 0 }, parent, loss, "object");
        lpf_floor->record({ 1 }, parent, win, "object");
    }
    lpf_strict->record({ 3 }, "generation");
    lpf_strict->consolidate();
    lpf_floor->record({ 3 }, "generation");
    lpf_floor->consolidate();

    // Gen 4 (uses consolidated window [1, 3]): both candidates are 5/10 = 0.5 => ~50/50!
    lpf_strict->prepare();
    lpf_floor->prepare();
    {
        int c0 = 0;
        for (int i = 0; i < 2000; ++i) {
            if (lpf_strict->generate() == 0) {
                ++c0;
            }
        }
        if (!require(c0 >= 850 && c0 <= 1150,
                     "RWS SW gen 4 window [1,3] expected ~50/50, got c0=" + std::to_string(c0))) {
            return false;
        }
    }

    // Mid-run clone isolation at gen 4 (active_generation = 4):
    // Clone lpf_strict mid-window, bind independent RNG via init(), record cand 0 wins in gen 4 on clone
    // while leaving gen 4 empty on lpf_strict. At end of gen 4 (window [2, 4]):
    // - lpf_strict has only gen 3 (cand 0: 0/5, cand 1: 5/5) -> always selects 1
    // - lpf_mid_clone has gen 3 + gen 4 (cand 0: 5/10 = 0.5, cand 1: 5/5 = 1.0) -> P(0) = 1/3!
    auto lpf_mid_clone = lpf_strict->clone();
    lpf_mid_clone->init(make_repos(303u));
    for (int i = 0; i < 5; ++i) {
        lpf_mid_clone->record({ 0 }, parent, win, "object");
    }

    // End of Gen 4 consolidation (window [2, 4]): gen 1 evicted across empty gens 2 & 4!
    // Remaining records (only gen 3): cand 0 = 0/5 = 0.0, cand 1 = 5/5 = 1.0.
    // - lpf_strict (eps=0.0): cand 0 must get 0/500 draws.
    // - lpf_floor (eps=0.1): P(0) = 0.1 / (0.1 + 1.1) = 1/12 ~= 8.33% (~333/4000).
    lpf_strict->record({ 4 }, "generation");
    lpf_strict->consolidate();
    lpf_mid_clone->record({ 4 }, "generation");
    lpf_mid_clone->consolidate();
    lpf_floor->record({ 4 }, "generation");
    lpf_floor->consolidate();
    lpf_strict->prepare();
    lpf_mid_clone->prepare();
    lpf_floor->prepare();
    {
        for (int i = 0; i < 500; ++i) {
            if (!require(lpf_strict->generate() == 1,
                         "RWS SW gen 5 strict (eps=0) must never select 0-win candidate 0")) {
                return false;
            }
        }
        // Verify mid-run clone kept gen 3's records AND accepted its own gen 4 wins independently:
        // P(0) = 0.5 / (0.5 + 1.0) = 1/3; N=3000 => mean=1000, stddev~=25.82; [830, 1170] is +/-6.58 sigma
        int clone_c0 = 0;
        for (int i = 0; i < 3000; ++i) {
            if (lpf_mid_clone->generate() == 0) {
                ++clone_c0;
            }
        }
        if (!require(clone_c0 >= 830 && clone_c0 <= 1170,
                     "RWS SW gen 5 mid-run clone isolation expected ~1000/3000 for cand 0, got " +
                         std::to_string(clone_c0))) {
            return false;
        }
        int floor_c0 = 0;
        for (int i = 0; i < 4000; ++i) {
            if (lpf_floor->generate() == 0) {
                ++floor_c0;
            }
        }
        // N=4000, p=1/12 => mean=333.3, stddev~=17.48; [220, 450] is +/-6.5 sigma
        if (!require(floor_c0 >= 220 && floor_c0 <= 450,
                     "RWS SW gen 5 floor (eps=0.1) expected ~333/4000 for cand 0, got " +
                         std::to_string(floor_c0))) {
            return false;
        }
    }

    // Empty gens 5 & 6 -> end of gen 6 window [4, 6]: gen 3 evicted -> both candidates have 0 trials -> uniform ~50/50 (no NaN)
    lpf_strict->record({ 5 }, "generation");
    lpf_strict->consolidate();
    lpf_strict->record({ 6 }, "generation");
    lpf_strict->consolidate();
    lpf_floor->record({ 5 }, "generation");
    lpf_floor->consolidate();
    lpf_floor->record({ 6 }, "generation");
    lpf_floor->consolidate();
    lpf_strict->prepare();
    lpf_floor->prepare();
    {
        int strict_c0 = 0;
        int floor_c0 = 0;
        for (int i = 0; i < 2000; ++i) {
            if (lpf_strict->generate() == 0) {
                ++strict_c0;
            }
            if (lpf_floor->generate() == 0) {
                ++floor_c0;
            }
        }
        if (!require(strict_c0 >= 850 && strict_c0 <= 1150 &&
                         floor_c0 >= 850 && floor_c0 <= 1150,
                     "RWS SW gen 7 empty window must be uniform for both eps=0 and eps>0 (strict=" +
                         std::to_string(strict_c0) + ", floor=" + std::to_string(floor_c0) + ")")) {
            return false;
        }
    }

    // Verify prototype clone isolation for RWS sliding_window (two independent runs cloned from one prototype)
    {
        auto proto = make_sw_rws(0.0, "proto_clone");
        auto run_a = proto->clone();
        auto run_b = proto->clone();
        run_a->init(make_repos(311u));
        run_b->init(make_repos(312u));

        for (int gen = 1; gen <= 3; ++gen) {
            run_a->prepare();
            run_b->prepare();
            run_a->record({ 0 }, parent, win, "object");
            run_a->record({ 1 }, parent, loss, "object");
            run_b->record({ 0 }, parent, loss, "object");
            run_b->record({ 1 }, parent, win, "object");
            run_a->record({ gen }, "generation");
            run_a->consolidate();
            run_b->record({ gen }, "generation");
            run_b->consolidate();
        }
        run_a->prepare();
        run_b->prepare();
        for (int i = 0; i < 200; ++i) {
            if (!require(run_a->generate() == 0 && run_b->generate() == 1,
                         "RWS SW prototype clones must maintain fully isolated sliding-window state")) {
                return false;
            }
        }
    }

    return true;
}

bool test_sade_2005_vs_sade_2009_update_cadence(const adef::PrototypeManager& pm)
{
    auto make_cr_cm = [&](const std::string& mode, const std::string& tag) {
        auto cfg = load_json_config(
            R"({
                "classname": "SadeCrControlMechanism",
                "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
                "ControlParameter": { "classname": "RealMultipleControlParameter", "number_of_objects": 4 },
                "ControlFunction": {
                    "classname": "SingleControlFunction",
                    "Function": {
                        "classname": "RealNormalDisFunction",
                        "mean": {
                            "classname": "RealLearningPeriodFunction",
                            "learning_period": 3,
                            "mode": ")" + mode + R"(",
                            "object": {
                                "classname": "RealMedianFunction",
                                "storage_size": 30,
                                "initial_value": 0.5
                            }
                        },
                        "stddev": { "classname": "RealConstantFunction", "object": 0.1 }
                    }
                },
                "ControlSelection": { "classname": "RealBetterOffspringControlSelection" },
                "ControlUpdate": [ { "classname": "GenerationControlUpdate" } ]
            })",
            "test_i34_sade_cadence_" + tag + ".json");
        return adef::make_and_setup_type<adef::SadeCrControlMechanism>(cfg, pm);
    };

    auto cm_2005 = make_cr_cm("fixed_period", "2005");
    auto cm_2009 = make_cr_cm("sliding_window", "2009");

    auto repos_05 = make_repos(404u);
    auto repos_09 = make_repos(404u);
    auto pop_05 = make_population_with_fitness({ 10.0, 10.0, 10.0, 10.0 }, pm, "cadence_p05");
    auto off_05 = make_population_with_fitness({ 5.0, 5.0, 5.0, 5.0 }, pm, "cadence_o05");
    auto pop_09 = make_population_with_fitness({ 10.0, 10.0, 10.0, 10.0 }, pm, "cadence_p09");
    auto off_09 = make_population_with_fitness({ 5.0, 5.0, 5.0, 5.0 }, pm, "cadence_o09");
    repos_05->set_population(pop_05);
    repos_05->set_offspring(off_05);
    repos_09->set_population(pop_09);
    repos_09->set_offspring(off_09);
    cm_2005->init(repos_05);
    cm_2009->init(repos_09);

    // With identical RNG seed (404u) and LP = 3:
    // - Gens 1..3 (warm-up) and Gen 4 (first consolidation at end of gen 3 over [1, 3]) must match bit-for-bit.
    // - Gen 5: SaDE_2005 keeps gen 4's CRm while SaDE_2009 consolidated [2, 4] at end of gen 4 => must diverge!
    bool diverged_at_gen5 = false;
    for (unsigned int gen = 1; gen <= 5; ++gen) {
        repos_05->parameters()->store("generation", gen);
        repos_09->parameters()->store("generation", gen);
        cm_2005->prepare_generation(repos_05);
        cm_2009->prepare_generation(repos_09);

        for (std::size_t idx = 0; idx < 4; ++idx) {
            repos_05->parameters()->store("target_index", idx);
            repos_09->parameters()->store("target_index", idx);
            cm_2005->prepare_individual(repos_05);
            cm_2009->prepare_individual(repos_09);
            const double cr_05 = cm_2005->generate(repos_05);
            const double cr_09 = cm_2009->generate(repos_09);
            if (gen <= 4) {
                if (!require(approx_equal(cr_05, cr_09),
                             "SaDE_2005 and SaDE_2009 CR must match through gen " + std::to_string(gen))) {
                    return false;
                }
            }
            else if (!approx_equal(cr_05, cr_09)) {
                diverged_at_gen5 = true;
            }
            cm_2005->select(repos_05);
            cm_2009->select(repos_09);
        }

        cm_2005->consolidate(repos_05);
        cm_2009->consolidate(repos_09);
    }

    if (!require(diverged_at_gen5,
                 "SaDE_2009 (sliding_window) must update at gen 5 and diverge from SaDE_2005 (fixed_period)")) {
        return false;
    }

    return true;
}

// ============================================================================
// 2. RouletteWheelSelectionFunction optional probability_floor (epsilon)
// ============================================================================
bool test_roulette_wheel_probability_floor(const adef::PrototypeManager& pm)
{
    auto parent = make_individual(10.0);
    auto win = make_individual(5.0);
    auto loss = make_individual(15.0);

    // 2a. Default omitted and explicit 0.0 preserve strict zero-weight behavior (matching SaNSDE 2008)
    for (const std::string& floor_fragment : std::vector<std::string>{ "", R"("probability_floor": 0.0,)" }) {
        auto cfg = load_json_config(
            R"({
                "classname": "IntegerRouletteWheelSelectionFunction",
                "scoring_function": { "classname": "SuccessScoringFunction" },
                "score_size": 20,
                )" + floor_fragment + R"(
                "object": [0, 1]
            })",
            "test_i34_rws_zero_floor.json");
        auto fn = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(cfg, pm);
        fn->init(make_repos(501u));

        if (!require(approx_equal(fn->probability_floor(), 0.0),
                     "Default/zero probability_floor must be 0.0")) {
            return false;
        }

        for (int i = 0; i < 10; ++i) {
            fn->record({ 0 }, parent, loss);
            fn->record({ 1 }, parent, win);
        }
        fn->consolidate();

        for (int i = 0; i < 1000; ++i) {
            if (!require(fn->generate() == 1,
                         "probability_floor == 0.0 must preserve strict zero-weight exclusion")) {
                return false;
            }
        }
    }

    // 2b. Positive epsilon = 0.01 prevents candidate starvation (SaDE 2009)
    {
        auto cfg = load_json_config(R"({
            "classname": "IntegerRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "SuccessScoringFunction" },
            "score_size": 20,
            "probability_floor": 0.01,
            "object": [0, 1]
        })", "test_i34_rws_eps_001.json");
        auto fn = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(cfg, pm);
        fn->init(make_repos(502u));

        if (!require(approx_equal(fn->probability_floor(), 0.01),
                     "Configured probability_floor must be 0.01")) {
            return false;
        }

        for (int i = 0; i < 10; ++i) {
            fn->record({ 0 }, parent, loss); // 0.0
            fn->record({ 1 }, parent, win);  // 1.0
        }
        fn->consolidate();

        // P(0) = 0.01 / (0.01 + 1.01) = 1/102 ~= 0.009804; N=10000 => mean=98.04, stddev~=9.85; [40, 165] is >5.9 sigma
        constexpr int kDraws = 10000;
        int count0 = 0;
        for (int i = 0; i < kDraws; ++i) {
            if (fn->generate() == 0) {
                ++count0;
            }
        }
        if (!require(count0 >= 40 && count0 <= 165,
                     "probability_floor=0.01 anti-starvation expected ~98/10000, got " +
                         std::to_string(count0))) {
            return false;
        }
    }

    // 2c. Exact proportional weighting with epsilon = 0.25 and zero-trial boundary rule (no NaN)
    {
        auto cfg = load_json_config(R"({
            "classname": "IntegerRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "SuccessScoringFunction" },
            "score_size": 20,
            "probability_floor": 0.25,
            "object": [0, 1]
        })", "test_i34_rws_zero_trial.json");
        auto fn = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(cfg, pm);
        fn->init(make_repos(503u));

        // Candidate 0 has 0 trials (ns = nf = 0) -> raw rate 0.0 -> pre-norm weight 0.25
        // Candidate 1 has 1 win / 1 trial -> raw rate 1.0 -> pre-norm weight 1.25
        // Expected P(0) = 0.25 / 1.50 = 1/6; N=6000 => mean=1000, stddev~=28.87; [810, 1190] is +/-6.58 sigma
        fn->record({ 1 }, parent, win);
        fn->consolidate();

        constexpr int kDraws = 6000;
        int count0 = 0;
        for (int i = 0; i < kDraws; ++i) {
            const int picked = fn->generate();
            if (!require(picked == 0 || picked == 1, "Zero-trial + floor returned invalid candidate")) {
                return false;
            }
            if (picked == 0) {
                ++count0;
            }
        }
        if (!require(count0 >= 810 && count0 <= 1190,
                     "Zero-trial candidate with eps=0.25 expected ~1000/6000, got " +
                         std::to_string(count0))) {
            return false;
        }

        // All candidates have 0 trials after second update() -> both get 0.0 + 0.25 => uniform 50/50
        fn->consolidate();
        int uniform_c0 = 0;
        for (int i = 0; i < 2000; ++i) {
            if (fn->generate() == 0) {
                ++uniform_c0;
            }
        }
        if (!require(uniform_c0 >= 850 && uniform_c0 <= 1150,
                     "All zero-trial candidates with eps>0 must select uniformly, got " +
                         std::to_string(uniform_c0))) {
            return false;
        }
    }

    // 2d. Negative raw score with positive floor still receives +epsilon (no starvation)
    {
        auto cfg = load_json_config(R"({
            "classname": "IntegerRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "ImprovedPercentageScoringFunction" },
            "score_size": 10,
            "probability_floor": 0.5,
            "object": [0, 1]
        })", "test_i34_rws_neg_floor.json");
        auto fn = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(cfg, pm);
        fn->init(make_repos(504u));

        fn->record({ 0 }, make_individual(0.0), make_individual(5.0)); // -5.0 -> clamped to 0.0 + 0.5 = 0.5
        fn->record({ 1 }, make_individual(1.0), make_individual(0.0)); // +1.0 -> 1.0 + 0.5 = 1.5
        fn->consolidate();

        // P(0) = 0.5 / 2.0 = 0.25; N=4000 => mean=1000, stddev~=27.39; [820, 1180] is +/-6.57 sigma
        int count0 = 0;
        for (int i = 0; i < 4000; ++i) {
            if (fn->generate() == 0) {
                ++count0;
            }
        }
        if (!require(count0 >= 820 && count0 <= 1180,
                     "Negative raw score with eps=0.5 expected ~1000/4000, got " + std::to_string(count0))) {
            return false;
        }
    }

    // 2e. Extreme scales (tiny subnormal/1e-300 and huge 1e308) with positive floor
    {
        auto cfg = load_json_config(R"({
            "classname": "IntegerRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "ImprovedPercentageScoringFunction" },
            "score_size": 10,
            "probability_floor": 1e-300,
            "object": [0, 1]
        })", "test_i34_rws_tiny_floor.json");
        auto fn = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(cfg, pm);
        fn->init(make_repos(505u));
        int c0 = 0;
        for (int i = 0; i < 2000; ++i) {
            if (fn->generate() == 0) {
                ++c0;
            }
        }
        if (!require(c0 >= 850 && c0 <= 1150,
                     "Tiny probability_floor=1e-300 with zero scores must remain uniform, got " +
                         std::to_string(c0))) {
            return false;
        }

        fn->set_probability_floor(1e308);
        fn->record({ 0 }, make_individual(1e308), make_individual(0.0));
        fn->record({ 1 }, make_individual(0.0), make_individual(0.0));
        fn->consolidate();
        // weights: (1 + 1) = 2 vs (0 + 1) = 1 => P(0) = 2/3, N=3000 => mean=2000, stddev~=25.8
        int huge_c0 = 0;
        for (int i = 0; i < 3000; ++i) {
            if (fn->generate() == 0) {
                ++huge_c0;
            }
        }
        if (!require(huge_c0 >= 1820 && huge_c0 <= 2180,
                     "Huge scale + huge floor expected ~2000/3000 without overflow, got " +
                         std::to_string(huge_c0))) {
            return false;
        }
    }

    // 2f. Invalid negative / non-finite / wrong-type probability_floor rejected during setup and setter
    {
        const std::vector<std::string> bad_floor_jsons = {
            "-0.01",
            "-1",
            R"("0.01")",
            "true",
            "[]"
        };
        for (std::size_t idx = 0; idx < bad_floor_jsons.size(); ++idx) {
            auto cfg = load_json_config(
                R"({"classname":"IntegerRouletteWheelSelectionFunction",)"
                R"("scoring_function":{"classname":"SuccessScoringFunction"},)"
                R"("score_size":10,"probability_floor":)" + bad_floor_jsons[idx] +
                R"(,"object":[0,1]})",
                "test_i34_rws_bad_floor_" + std::to_string(idx) + ".json");
            bool threw = false;
            try {
                (void)adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(cfg, pm);
            }
            catch (const std::invalid_argument&) {
                threw = true;
            }
            if (!require(threw, "Invalid probability_floor " + bad_floor_jsons[idx] + " must throw std::invalid_argument")) {
                return false;
            }
        }

        adef::RealRouletteWheelSelectionFunction fn;
        fn.set_probability_floor(0.05);
        const std::vector<double> bad_values = {
            -1e-12,
            -1.0,
            std::numeric_limits<double>::quiet_NaN(),
            std::numeric_limits<double>::infinity(),
            -std::numeric_limits<double>::infinity()
        };
        for (double bad : bad_values) {
            bool threw = false;
            try {
                fn.set_probability_floor(bad);
            }
            catch (const std::invalid_argument&) {
                threw = true;
            }
            if (!require(threw && approx_equal(fn.probability_floor(), 0.05),
                         "set_probability_floor must reject invalid value and preserve prior floor")) {
                return false;
            }
        }
    }

    // 2g. clone() preserves probability_floor and isolates updates
    {
        auto cfg = load_json_config(R"({
            "classname": "RealControlRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "SuccessScoringFunction" },
            "score_size": 10,
            "probability_floor": 0.02,
            "object": [
                { "classname": "RealConstantFunction", "object": 1.0 },
                { "classname": "RealConstantFunction", "object": 2.0 }
            ]
        })", "test_i34_rws_floor_clone.json");
        auto proto = adef::make_and_setup_type<adef::RealControlRouletteWheelSelectionFunction>(cfg, pm);
        auto cloned = proto->clone();
        if (!require(approx_equal(cloned->probability_floor(), 0.02),
                     "clone() must preserve probability_floor")) {
            return false;
        }
        cloned->set_probability_floor(0.5);
        if (!require(approx_equal(proto->probability_floor(), 0.02) &&
                         approx_equal(cloned->probability_floor(), 0.5),
                     "Mutating cloned probability_floor must not affect prototype")) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// 3. Flexible numeric ControlRange: closed, open, half-open, one-sided,
//    unbounded, read-only boundary metadata, invalid configs, and sampling
// ============================================================================
bool test_flexible_control_range(const adef::PrototypeManager& pm)
{
    const double nan_val = std::numeric_limits<double>::quiet_NaN();
    const double inf_val = std::numeric_limits<double>::infinity();

    // 3a. Backward-compatible closed [0.0, 1.0] and singleton [0.5, 0.5]
    {
        auto cfg = load_json_config(R"({
            "classname": "RealControlRange",
            "lower_bound": 0.0,
            "upper_bound": 1.0
        })", "test_i34_cr_closed.json");
        auto r = adef::make_and_setup_type<adef::RealControlRange>(cfg, pm);
        if (!require(r->has_lower_bound() && r->has_upper_bound() &&
                         approx_equal(*r->lower_bound(), 0.0) &&
                         approx_equal(*r->upper_bound(), 1.0) &&
                         r->is_lower_inclusive() && r->is_upper_inclusive() &&
                         r->is_bounded() && !r->is_unbounded(),
                     "Closed RealControlRange metadata mismatch")) {
            return false;
        }
        if (!require(r->is_valid(0.0) && r->is_valid(-0.0) && r->is_valid(0.5) && r->is_valid(1.0) &&
                         !r->is_valid(-1e-300) && !r->is_valid(std::nextafter(1.0, 2.0)) &&
                         !r->is_valid(nan_val) && !r->is_valid(inf_val) && !r->is_valid(-inf_val),
                     "Closed [0.0, 1.0] validation mismatch")) {
            return false;
        }

        adef::RealControlRange singleton(0.5, 0.5);
        if (!require(singleton.is_valid(0.5) &&
                         !singleton.is_valid(std::nextafter(0.5, 0.0)) &&
                         !singleton.is_valid(std::nextafter(0.5, 1.0)),
                     "Singleton closed [0.5, 0.5] validation mismatch")) {
            return false;
        }
    }

    // 3b. Half-open (0.0, 2.0] (SaDE F), [0.0, 2.0), and open (0.0, 2.0)
    {
        auto cfg_ho_l = load_json_config(R"({
            "classname": "RealControlRange",
            "lower_bound": 0.0,
            "upper_bound": 2.0,
            "lower_inclusive": false
        })", "test_i34_cr_half_open_l.json");
        auto r = adef::make_and_setup_type<adef::RealControlRange>(cfg_ho_l, pm);
        if (!require(r->has_lower_bound() && r->has_upper_bound() &&
                         approx_equal(*r->lower_bound(), 0.0) &&
                         approx_equal(*r->upper_bound(), 2.0) &&
                         !r->is_lower_inclusive() && r->is_upper_inclusive() &&
                         r->is_bounded() && !r->is_unbounded(),
                     "Half-open (0.0, 2.0] metadata mismatch")) {
            return false;
        }
        if (!require(!r->is_valid(0.0) && !r->is_valid(-0.0) && !r->is_valid(-1e-300) &&
                         r->is_valid(1e-300) && r->is_valid(0.5) && r->is_valid(2.0) &&
                         !r->is_valid(std::nextafter(2.0, 3.0)) &&
                         !r->is_valid(nan_val) && !r->is_valid(inf_val),
                     "Half-open (0.0, 2.0] validation mismatch")) {
            return false;
        }

        auto cfg_ho_u = load_json_config(R"({
            "classname": "RealControlRange",
            "lower_bound": 0.0,
            "upper_bound": 2.0,
            "upper_inclusive": false
        })", "test_i34_cr_half_open_u.json");
        auto ru = adef::make_and_setup_type<adef::RealControlRange>(cfg_ho_u, pm);
        if (!require(ru->is_lower_inclusive() && !ru->is_upper_inclusive() &&
                         ru->is_valid(0.0) && ru->is_valid(std::nextafter(2.0, 0.0)) &&
                         !ru->is_valid(2.0),
                     "Half-open [0.0, 2.0) validation mismatch")) {
            return false;
        }

        auto cfg_open = load_json_config(R"({
            "classname": "RealControlRange",
            "lower_bound": 0.0,
            "upper_bound": 2.0,
            "lower_inclusive": false,
            "upper_inclusive": false
        })", "test_i34_cr_open.json");
        auto ro = adef::make_and_setup_type<adef::RealControlRange>(cfg_open, pm);
        if (!require(!ro->is_lower_inclusive() && !ro->is_upper_inclusive() &&
                         !ro->is_valid(0.0) && !ro->is_valid(2.0) &&
                         ro->is_valid(1e-300) && ro->is_valid(std::nextafter(2.0, 0.0)),
                     "Open (0.0, 2.0) validation mismatch")) {
            return false;
        }
    }

    // 3c. One-sided bounds: [0, +inf), (0, +inf), (-inf, 2], (-inf, 2)
    {
        auto cfg_lo_closed = load_json_config(R"({
            "classname": "RealControlRange",
            "lower_bound": 0.0
        })", "test_i34_cr_lo_closed.json");
        auto r1 = adef::make_and_setup_type<adef::RealControlRange>(cfg_lo_closed, pm);
        if (!require(r1->has_lower_bound() && !r1->has_upper_bound() &&
                         r1->is_lower_inclusive() && !r1->is_upper_inclusive() &&
                         !r1->is_bounded() && !r1->is_unbounded() &&
                         !r1->is_valid(-1e-300) && r1->is_valid(0.0) && r1->is_valid(1e308) &&
                         !r1->is_valid(inf_val) && !r1->is_valid(nan_val),
                     "One-sided [0.0, +inf) mismatch")) {
            return false;
        }

        auto cfg_lo_open = load_json_config(R"({
            "classname": "RealControlRange",
            "lower_bound": 0.0,
            "upper_bound": null,
            "lower_inclusive": false
        })", "test_i34_cr_lo_open.json");
        auto r2 = adef::make_and_setup_type<adef::RealControlRange>(cfg_lo_open, pm);
        if (!require(r2->has_lower_bound() && !r2->has_upper_bound() &&
                         !r2->is_lower_inclusive() && !r2->is_upper_inclusive() &&
                         !r2->is_valid(0.0) && r2->is_valid(1e-300) && r2->is_valid(1e308) &&
                         !r2->is_valid(inf_val),
                     "One-sided (0.0, +inf) mismatch")) {
            return false;
        }

        auto cfg_hi_open = load_json_config(R"({
            "classname": "RealControlRange",
            "lower_bound": null,
            "upper_bound": 2.0,
            "upper_inclusive": false
        })", "test_i34_cr_hi_open.json");
        auto r3 = adef::make_and_setup_type<adef::RealControlRange>(cfg_hi_open, pm);
        if (!require(!r3->has_lower_bound() && r3->has_upper_bound() &&
                         !r3->is_lower_inclusive() && !r3->is_upper_inclusive() &&
                         r3->is_valid(-1e308) && r3->is_valid(std::nextafter(2.0, 0.0)) &&
                         !r3->is_valid(2.0) && !r3->is_valid(-inf_val) && !r3->is_valid(nan_val),
                     "One-sided (-inf, 2.0) mismatch")) {
            return false;
        }
    }

    // 3d. Unbounded (-inf, +inf) for both RealControlRange and IntegerControlRange
    {
        auto cfg_unb = load_json_config(R"({
            "classname": "RealControlRange"
        })", "test_i34_cr_unbounded.json");
        auto r = adef::make_and_setup_type<adef::RealControlRange>(cfg_unb, pm);
        if (!require(!r->has_lower_bound() && !r->has_upper_bound() &&
                         !r->lower_bound().has_value() && !r->upper_bound().has_value() &&
                         !r->is_lower_inclusive() && !r->is_upper_inclusive() &&
                         !r->is_bounded() && r->is_unbounded(),
                     "Unbounded RealControlRange metadata mismatch")) {
            return false;
        }
        if (!require(r->is_valid(-1e308) && r->is_valid(-5.5) && r->is_valid(0.0) &&
                         r->is_valid(1e308) &&
                         !r->is_valid(nan_val) && !r->is_valid(inf_val) && !r->is_valid(-inf_val),
                     "Unbounded RealControlRange must accept all finite values and reject NaN/+/-Inf")) {
            return false;
        }

        auto cfg_int_unb = load_json_config(R"({
            "classname": "IntegerControlRange",
            "lower_bound": null,
            "upper_bound": null
        })", "test_i34_cr_int_unbounded.json");
        auto ri = adef::make_and_setup_type<adef::IntegerControlRange>(cfg_int_unb, pm);
        if (!require(ri->is_unbounded() &&
                         ri->is_valid(std::numeric_limits<int>::min()) &&
                         ri->is_valid(0) &&
                         ri->is_valid(std::numeric_limits<int>::max()),
                     "Unbounded IntegerControlRange mismatch")) {
            return false;
        }

        auto cfg_int_open = load_json_config(R"({
            "classname": "IntegerControlRange",
            "lower_bound": 1,
            "upper_bound": 4,
            "lower_inclusive": false,
            "upper_inclusive": false
        })", "test_i34_cr_int_open.json");
        auto rio = adef::make_and_setup_type<adef::IntegerControlRange>(cfg_int_open, pm);
        if (!require(!rio->is_valid(1) && rio->is_valid(2) && rio->is_valid(3) && !rio->is_valid(4) &&
                         !rio->is_lower_inclusive() && !rio->is_upper_inclusive(),
                     "Open IntegerControlRange (1, 4) mismatch")) {
            return false;
        }
    }

    // 3e. Invalid range specifications fail fast during setup() and C++ construction/mutation
    {
        const std::vector<std::string> invalid_jsons = {
            R"({"classname":"RealControlRange","lower_bound":2.0,"upper_bound":1.0})",
            R"({"classname":"RealControlRange","lower_bound":1.0,"upper_bound":1.0,"lower_inclusive":false})",
            R"({"classname":"RealControlRange","lower_bound":1.0,"upper_bound":1.0,"upper_inclusive":false})",
            R"({"classname":"RealControlRange","lower_bound":1.0,"upper_bound":1.0,"lower_inclusive":false,"upper_inclusive":false})",
            R"({"classname":"RealControlRange","lower_bound":"0.0","upper_bound":1.0})",
            R"({"classname":"RealControlRange","lower_bound":0.0,"upper_bound":true})",
            R"({"classname":"RealControlRange","lower_bound":0.0,"lower_inclusive":"false"})",
            R"({"classname":"RealControlRange","upper_bound":1.0,"upper_inclusive":0})",
            R"({"classname":"RealControlRange","lower_inclusive":false})",
            R"({"classname":"RealControlRange","upper_inclusive":true})",
            R"({"classname":"IntegerControlRange","lower_bound":5,"upper_bound":2})",
            R"({"classname":"IntegerControlRange","lower_bound":1,"upper_bound":2,"lower_inclusive":false,"upper_inclusive":false})",
            R"({"classname":"IntegerControlRange","lower_bound":1.5,"upper_bound":5})",
            R"({"classname":"IntegerControlRange","lower_bound":9999999999999})",
            R"({"classname":"IntegerControlRange","lower_bound":2147483647,"lower_inclusive":false})",
            R"({"classname":"IntegerControlRange","upper_bound":-2147483648,"upper_inclusive":false})"
        };
        for (std::size_t idx = 0; idx < invalid_jsons.size(); ++idx) {
            auto cfg = load_json_config(invalid_jsons[idx],
                                        "test_i34_cr_invalid_" + std::to_string(idx) + ".json");
            bool threw = false;
            try {
                (void)adef::make_and_setup_type<adef::Prototype>(cfg, pm);
            }
            catch (const std::invalid_argument&) {
                threw = true;
            }
            if (!require(threw, "Expected std::invalid_argument for invalid ControlRange JSON: " + invalid_jsons[idx])) {
                return false;
            }
        }

        // Non-finite and degenerate empty floating-point bounds rejected with strong exception safety
        adef::RealControlRange r(0.0, 2.0, false, true);
        struct BadBoundCase {
            std::optional<double> lo;
            std::optional<double> hi;
            bool lo_inc;
            bool hi_inc;
        };
        const double max_dbl = std::numeric_limits<double>::max();
        const double low_dbl = std::numeric_limits<double>::lowest();
        const std::vector<BadBoundCase> bad_cases = {
            { nan_val, 2.0, true, true },
            { 0.0, nan_val, true, true },
            { -inf_val, 2.0, true, true },
            { 0.0, inf_val, true, true },
            { 3.0, 1.0, true, true },
            { max_dbl, std::nullopt, false, false },
            { std::nullopt, low_dbl, false, false },
            { 1.0, std::nextafter(1.0, 2.0), false, false },
            { -std::numeric_limits<double>::denorm_min(), 0.0, false, false }
        };
        for (const auto& bc : bad_cases) {
            bool threw = false;
            try {
                r.set_bounds(bc.lo, bc.hi, bc.lo_inc, bc.hi_inc);
            }
            catch (const std::invalid_argument&) {
                threw = true;
            }
            if (!require(threw && r.has_lower_bound() && r.has_upper_bound() &&
                             approx_equal(*r.lower_bound(), 0.0) &&
                             approx_equal(*r.upper_bound(), 2.0) &&
                             !r.is_lower_inclusive() && r.is_upper_inclusive(),
                         "Invalid set_bounds must throw std::invalid_argument and preserve prior state")) {
                return false;
            }
        }
    }

    // 3f. clone() isolation on ControlRange
    {
        auto orig = std::make_shared<adef::RealControlRange>(0.0, 2.0, false, true);
        auto cloned = orig->clone();
        orig->clear_lower_bound();
        orig->set_upper_bound(1.0, false);
        if (!require(!orig->has_lower_bound() && orig->has_upper_bound() &&
                         approx_equal(*orig->upper_bound(), 1.0) && !orig->is_upper_inclusive() &&
                         cloned->has_lower_bound() && cloned->has_upper_bound() &&
                         approx_equal(*cloned->lower_bound(), 0.0) && !cloned->is_lower_inclusive() &&
                         approx_equal(*cloned->upper_bound(), 2.0) && cloned->is_upper_inclusive(),
                     "ControlRange::clone() must preserve and isolate boundary metadata")) {
            return false;
        }
    }

    // 3g. End-to-end sampling through ControlMechanism:
    //     - Unbounded Cauchy(0, 1) produces negative values and values > 1.0 without artificial truncation.
    //     - Half-open (0.0, 2.0] with N(0.5, 0.3) produces strictly > 0.0 and <= 2.0, including values > 1.0,
    //       and rejects constant initial_value = 0.0 while accepting 2.0.
    {
        auto cauchy_cfg = load_json_config(R"({
            "classname": "RealControlMechanism",
            "ControlRange": { "classname": "RealControlRange" },
            "ControlParameter": { "classname": "RealSingleControlParameter" },
            "ControlFunction": {
                "classname": "SingleControlFunction",
                "Function": {
                    "classname": "RealCauchyDisFunction",
                    "location": { "classname": "RealConstantFunction", "object": 0.0 },
                    "scale": { "classname": "RealConstantFunction", "object": 1.0 }
                }
            },
            "ControlSelection": { "classname": "NonInfoControlSelection" },
            "ControlUpdate": []
        })", "test_i34_cm_unbounded_cauchy.json");
        auto cm = adef::make_and_setup_type<adef::RealControlMechanism>(cauchy_cfg, pm);
        auto repos = make_repos(601u);
        cm->init(repos);

        bool saw_negative = false;
        bool saw_above_one = false;
        for (int step = 0; step < 300; ++step) {
            repos->parameters()->store("target_index", std::size_t{ 0 });
            cm->prepare_generation(repos);
            const double val = cm->generate(repos);
            if (!require(std::isfinite(val), "Unbounded Cauchy ControlMechanism produced non-finite value")) {
                return false;
            }
            if (val < 0.0) {
                saw_negative = true;
            }
            if (val > 1.0) {
                saw_above_one = true;
            }
        }
        if (!require(saw_negative && saw_above_one,
                     "Unbounded Cauchy(0, 1) must produce both negative and >1.0 F values")) {
            return false;
        }

        auto sade_f_cfg = load_json_config(R"({
            "classname": "RealControlMechanism",
            "ControlRange": {
                "classname": "RealControlRange",
                "lower_bound": 0.0,
                "upper_bound": 2.0,
                "lower_inclusive": false
            },
            "ControlParameter": { "classname": "RealSingleControlParameter", "initial_value": 2.0 },
            "ControlFunction": {
                "classname": "SingleControlFunction",
                "Function": {
                    "classname": "RealNormalDisFunction",
                    "mean": { "classname": "RealConstantFunction", "object": 0.5 },
                    "stddev": { "classname": "RealConstantFunction", "object": 0.3 }
                }
            },
            "ControlSelection": { "classname": "NonInfoControlSelection" },
            "ControlUpdate": []
        })", "test_i34_cm_sade_f.json");
        auto sade_cm = adef::make_and_setup_type<adef::RealControlMechanism>(sade_f_cfg, pm);
        auto repos2 = make_repos(602u);
        sade_cm->init(repos2);

        bool saw_gt_one = false;
        for (int step = 0; step < 400; ++step) {
            repos2->parameters()->store("target_index", std::size_t{ 0 });
            sade_cm->prepare_generation(repos2);
            const double val = sade_cm->generate(repos2);
            if (!require(std::isfinite(val) && val > 0.0 && val <= 2.0,
                         "SaDE (0.0, 2.0] ControlMechanism produced out-of-range value: " +
                             std::to_string(val))) {
                return false;
            }
            if (val > 1.0) {
                saw_gt_one = true;
            }
        }
        if (!require(saw_gt_one,
                     "SaDE N(0.5, 0.3) over (0.0, 2.0] should produce values > 1.0 without [0, 1] truncation")) {
            return false;
        }

        // Open lower bound 0.0 must be rejected for constant initial_value = 0.0
        auto bad_init_cfg = load_json_config(R"({
            "classname": "RealControlMechanism",
            "ControlRange": {
                "classname": "RealControlRange",
                "lower_bound": 0.0,
                "upper_bound": 2.0,
                "lower_inclusive": false
            },
            "ControlParameter": { "classname": "RealSingleControlParameter", "initial_value": 0.0 },
            "ControlFunction": {
                "classname": "SingleControlFunction",
                "Function": { "classname": "RealConstantFunction", "object": 0.5 }
            },
            "ControlSelection": { "classname": "NonInfoControlSelection" },
            "ControlUpdate": []
        })", "test_i34_cm_open_init_oob.json");
        bool threw_open_init = false;
        try {
            (void)adef::make_and_setup_type<adef::RealControlMechanism>(bad_init_cfg, pm);
        }
        catch (const std::invalid_argument&) {
            threw_open_init = true;
        }
        if (!require(threw_open_init,
                     "Constant initial_value == 0.0 must fail fast against open lower bound (0.0, 2.0]")) {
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

    if (!test_learning_period_mode_parsing_and_schedule()) {
        return 1;
    }
    if (!test_sliding_window_median_function(pm)) {
        return 1;
    }
    if (!test_sliding_window_weighted_average_function(pm)) {
        return 1;
    }
    if (!test_sliding_window_roulette_wheel_selection(pm)) {
        return 1;
    }
    if (!test_sade_2005_vs_sade_2009_update_cadence(pm)) {
        return 1;
    }
    if (!test_roulette_wheel_probability_floor(pm)) {
        return 1;
    }
    if (!test_flexible_control_range(pm)) {
        return 1;
    }

    std::cout << "All Issue #34 tests (learning-period modes, probability floor, flexible ControlRange) passed."
              << std::endl;
    return 0;
}
