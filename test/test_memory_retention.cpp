#include <any>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <memory>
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
#include "cm/cf/func/ConstantFunction.h"
#include "cm/cf/func/Function.h"
#include "cm/cf/func/LearningPeriodFunction.h"
#include "cm/cf/func/MedianFunction.h"
#include "cm/cf/func/MemoryRetention.h"
#include "cm/cf/func/RouletteWheelSelectionFunction.h"
#include "cm/cf/func/WeightedAverageFunction.h"
#include "cm/cf/func/sf/ScoringFunction.h"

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

template<typename Fn>
bool expect_invalid_argument(Fn&& fn, const std::string& message)
{
    try {
        fn();
    }
    catch (const std::invalid_argument&) {
        return true;
    }
    catch (const std::exception& e) {
        std::cerr << "FAIL: " << message << " (threw unexpected exception: "
                  << e.what() << ")" << std::endl;
        return false;
    }
    std::cerr << "FAIL: " << message << " (did not throw)" << std::endl;
    return false;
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
        "test_i37_pop_" + tag + ".json");
    auto pop = adef::make_and_setup_type<adef::Population>(cfg, pm);
    for (std::size_t idx = 0; idx < fitnesses.size(); ++idx) {
        pop->at(idx)->set_fitness_value(fitnesses[idx]);
    }
    return pop;
}

class ThrowingScoringFunction : public adef::ScoringFunction
{
public:
    void setup(const adef::Configuration&, const adef::PrototypeManager&) override
    {
    }

    Score calculate_score(std::shared_ptr<const adef::Individual>,
                          std::shared_ptr<const adef::Individual>) const override
    {
        throw std::runtime_error("ScoringFunction should not be called when score_size == 0");
    }

private:
    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<ThrowingScoringFunction>(*this);
    }
};

template<typename FunctionType>
bool verify_uniform_two(std::shared_ptr<FunctionType> fn,
                        int draws,
                        int min_count,
                        int max_count,
                        const std::string& label)
{
    int count_first = 0;
    for (int i = 0; i < draws; ++i) {
        if (fn->generate() == 0) {
            ++count_first;
        }
    }
    return require(count_first >= min_count && count_first <= max_count,
                   label + ": expected uniform count in [" +
                       std::to_string(min_count) + ", " +
                       std::to_string(max_count) + "], got " +
                       std::to_string(count_first));
}

template<typename FunctionType>
bool verify_always_equals(std::shared_ptr<FunctionType> fn,
                          const typename FunctionType::Object& expected,
                          int draws,
                          const std::string& label)
{
    for (int i = 0; i < draws; ++i) {
        if (!require(fn->generate() == expected,
                     label + ": unexpected candidate on draw " + std::to_string(i))) {
            return false;
        }
    }
    return true;
}

std::string make_rws_json(const std::string& classname,
                          unsigned int score_size,
                          const std::string& objects_json,
                          const std::string& extra_fields = "",
                          const std::string& scoring_classname = "SuccessScoringFunction")
{
    return R"({"classname":")" + classname +
           R"(","scoring_function":{"classname":")" + scoring_classname +
           R"("},"score_size":)" + std::to_string(score_size) +
           extra_fields +
           R"(,"object":)" + objects_json + "}";
}

// ============================================================================
// 1. Parsing, defaults, validation, exception safety, and mutual exclusion
// ============================================================================
bool test_parsing_and_validation(const adef::PrototypeManager& pm)
{
    // Default-constructed functions report MemoryRetention::Reset
    if (!require(adef::RealMedianFunction().memory_retention() == adef::MemoryRetention::Reset &&
                     adef::IntegerMedianFunction().memory_retention() == adef::MemoryRetention::Reset &&
                     adef::WeightedAverageFunction().memory_retention() == adef::MemoryRetention::Reset &&
                     adef::IntegerRouletteWheelSelectionFunction().memory_retention() == adef::MemoryRetention::Reset &&
                     adef::RealRouletteWheelSelectionFunction().memory_retention() == adef::MemoryRetention::Reset &&
                     adef::IntegerControlRouletteWheelSelectionFunction().memory_retention() == adef::MemoryRetention::Reset &&
                     adef::RealControlRouletteWheelSelectionFunction().memory_retention() == adef::MemoryRetention::Reset &&
                     adef::RealConstantFunction().memory_retention() == adef::MemoryRetention::Reset,
                 "Default-constructed functions must report MemoryRetention::Reset")) {
        return false;
    }

    // parse_memory_retention rejects invalid default_retention when field is omitted
    {
        auto empty_cfg = load_json_config("{}", "test_i37_empty_cfg.json");
        if (!expect_invalid_argument(
                [&]() {
                    (void)adef::parse_memory_retention(
                        empty_cfg,
                        "TestFunction",
                        static_cast<adef::MemoryRetention>(99));
                },
                "parse_memory_retention must reject invalid default_retention")) {
            return false;
        }
    }

    struct FunctionSpec {
        std::string classname;
        std::string prefix;
        std::string suffix;
    };
    const std::vector<FunctionSpec> specs = {
        { "RealMedianFunction",
          R"({"classname":"RealMedianFunction","storage_size":4,"initial_value":0.5)",
          "}" },
        { "IntegerMedianFunction",
          R"({"classname":"IntegerMedianFunction","storage_size":4,"initial_value":5)",
          "}" },
        { "WeightedAverageFunction",
          R"({"classname":"WeightedAverageFunction","scoring_function":{"classname":"ImprovedPercentageScoringFunction"},"object_size":4,"initial_value":0.5)",
          "}" },
        { "IntegerRouletteWheelSelectionFunction",
          R"({"classname":"IntegerRouletteWheelSelectionFunction","scoring_function":{"classname":"SuccessScoringFunction"},"score_size":4,"object":[0,1])",
          "}" },
        { "RealRouletteWheelSelectionFunction",
          R"({"classname":"RealRouletteWheelSelectionFunction","scoring_function":{"classname":"SuccessScoringFunction"},"score_size":4,"object":[0.2,0.8])",
          "}" },
        { "IntegerControlRouletteWheelSelectionFunction",
          R"({"classname":"IntegerControlRouletteWheelSelectionFunction","scoring_function":{"classname":"SuccessScoringFunction"},"score_size":4,"object":[{"classname":"IntegerConstantFunction","object":1},{"classname":"IntegerConstantFunction","object":2}])",
          "}" },
        { "RealControlRouletteWheelSelectionFunction",
          R"({"classname":"RealControlRouletteWheelSelectionFunction","scoring_function":{"classname":"SuccessScoringFunction"},"score_size":4,"object":[{"classname":"RealConstantFunction","object":0.2},{"classname":"RealConstantFunction","object":0.8}])",
          "}" }
    };

    const std::vector<std::pair<std::string, adef::MemoryRetention>> valid_values = {
        { "", adef::MemoryRetention::Reset },
        { R"(,"memory_retention":null)", adef::MemoryRetention::Reset },
        { R"(,"memory_retention":"reset")", adef::MemoryRetention::Reset },
        { R"(,"memory_retention":"rolling")", adef::MemoryRetention::Rolling }
    };

    const std::vector<std::string> invalid_values = {
        R"("")",
        R"("persist")",
        R"("RESET")",
        R"("ROLLING")",
        R"("sliding_window")",
        R"("fixed_period")",
        R"("batch")",
        "0",
        "123",
        "true",
        "false",
        "[]",
        "{}"
    };

    for (const auto& spec : specs) {
        for (std::size_t v = 0; v < valid_values.size(); ++v) {
            auto cfg = load_json_config(
                spec.prefix + valid_values[v].first + spec.suffix,
                "test_i37_valid_" + spec.classname + "_" + std::to_string(v) + ".json");
            auto fn = adef::make_and_setup_type<adef::BaseFunction>(cfg, pm);
            if (!require(fn->memory_retention() == valid_values[v].second,
                         spec.classname + ": unexpected parsed memory_retention for case " +
                             std::to_string(v))) {
                return false;
            }
        }

        for (std::size_t idx = 0; idx < invalid_values.size(); ++idx) {
            auto cfg = load_json_config(
                spec.prefix + R"(,"memory_retention":)" + invalid_values[idx] + spec.suffix,
                "test_i37_invalid_" + spec.classname + "_" + std::to_string(idx) + ".json");
            if (!expect_invalid_argument(
                    [&]() { (void)adef::make_and_setup_type<adef::BaseFunction>(cfg, pm); },
                    spec.classname + ": invalid memory_retention " + invalid_values[idx] +
                        " must throw std::invalid_argument")) {
                return false;
            }
        }
    }

    // Invalid enum values and mutual exclusion with generation-window mode
    auto check_mutators = [](auto& fn, const std::string& label) -> bool {
        fn->set_memory_retention(adef::MemoryRetention::Reset);
        fn->set_generation_window_mode(false);

        if (!expect_invalid_argument(
                [&]() { fn->set_memory_retention(static_cast<adef::MemoryRetention>(99)); },
                label + ": invalid enum must throw")) {
            return false;
        }
        if (!require(fn->memory_retention() == adef::MemoryRetention::Reset,
                     label + ": invalid enum must not mutate retention")) {
            return false;
        }

        fn->set_memory_retention(adef::MemoryRetention::Rolling);
        if (!require(fn->memory_retention() == adef::MemoryRetention::Rolling,
                     label + ": set_memory_retention(Rolling) failed")) {
            return false;
        }
        // Disabling generation-window mode while Rolling is a valid no-op
        fn->set_generation_window_mode(false);
        if (!require(fn->memory_retention() == adef::MemoryRetention::Rolling,
                     label + ": set_generation_window_mode(false) must preserve Rolling")) {
            return false;
        }
        // Enabling generation-window mode while Rolling must throw
        if (!expect_invalid_argument(
                [&]() { fn->set_generation_window_mode(true); },
                label + ": set_generation_window_mode(true) while Rolling must throw")) {
            return false;
        }

        // Enabling Rolling while generation-window mode is active must throw
        fn->set_memory_retention(adef::MemoryRetention::Reset);
        fn->set_generation_window_mode(true);
        if (!expect_invalid_argument(
                [&]() { fn->set_memory_retention(adef::MemoryRetention::Rolling); },
                label + ": set_memory_retention(Rolling) during generation-window mode must throw")) {
            return false;
        }
        if (!require(fn->memory_retention() == adef::MemoryRetention::Reset,
                     label + ": failed set_memory_retention(Rolling) must leave Reset")) {
            return false;
        }
        fn->set_generation_window_mode(false);
        return true;
    };

    {
        auto med = adef::make_and_setup_type<adef::RealMedianFunction>(
            load_json_config(R"({"classname":"RealMedianFunction","storage_size":3,"initial_value":0.5})",
                             "test_i37_mut_med.json"),
            pm);
        auto waf = adef::make_and_setup_type<adef::WeightedAverageFunction>(
            load_json_config(
                R"({"classname":"WeightedAverageFunction","scoring_function":{"classname":"ImprovedPercentageScoringFunction"},"object_size":3,"initial_value":0.5})",
                "test_i37_mut_waf.json"),
            pm);
        auto rws = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(
            load_json_config(make_rws_json("IntegerRouletteWheelSelectionFunction", 3u, "[0,1]"),
                             "test_i37_mut_rws.json"),
            pm);

        if (!check_mutators(med, "MedianFunction") ||
            !check_mutators(waf, "WeightedAverageFunction") ||
            !check_mutators(rws, "RouletteWheelSelectionFunction")) {
            return false;
        }
    }

    // Strong exception safety: failed repeated setup() must preserve existing state
    {
        auto med = adef::make_and_setup_type<adef::RealMedianFunction>(
            load_json_config(
                R"({"classname":"RealMedianFunction","storage_size":3,"initial_value":0.5,"memory_retention":"rolling"})",
                "test_i37_strong_med_ok.json"),
            pm);
        med->record({ 0.9 });
        med->consolidate();

        auto bad_med = load_json_config(
            R"({"classname":"RealMedianFunction","storage_size":1,"initial_value":0.1,"memory_retention":"invalid"})",
            "test_i37_strong_med_bad.json");
        if (!expect_invalid_argument(
                [&]() { med->setup(bad_med, pm); },
                "MedianFunction repeated setup with invalid memory_retention must throw")) {
            return false;
        }
        med->consolidate();
        if (!require(med->memory_retention() == adef::MemoryRetention::Rolling &&
                         med->number_of_parameters() == 3u &&
                         approx_equal(med->generate(), 0.9),
                     "MedianFunction failed setup must preserve retention, size, and median")) {
            return false;
        }
    }
    {
        auto waf = adef::make_and_setup_type<adef::WeightedAverageFunction>(
            load_json_config(
                R"({"classname":"WeightedAverageFunction","scoring_function":{"classname":"ImprovedPercentageScoringFunction"},"object_size":3,"initial_value":0.5,"memory_retention":"rolling"})",
                "test_i37_strong_waf_ok.json"),
            pm);
        waf->record({ 0.8 }, make_individual(10.0), make_individual(0.0));
        waf->consolidate();

        auto bad_waf = load_json_config(
            R"({"classname":"WeightedAverageFunction","scoring_function":{"classname":"ImprovedPercentageScoringFunction"},"object_size":1,"initial_value":0.1,"memory_retention":"invalid"})",
            "test_i37_strong_waf_bad.json");
        if (!expect_invalid_argument(
                [&]() { waf->setup(bad_waf, pm); },
                "WeightedAverageFunction repeated setup with invalid memory_retention must throw")) {
            return false;
        }
        waf->consolidate();
        if (!require(waf->memory_retention() == adef::MemoryRetention::Rolling &&
                         approx_equal(waf->generate(), 0.8),
                     "WeightedAverageFunction failed setup must preserve retention and value")) {
            return false;
        }
    }
    {
        auto rws = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(
            load_json_config(
                make_rws_json("IntegerRouletteWheelSelectionFunction", 2u, "[0,1]",
                              R"(,"memory_retention":"rolling")"),
                "test_i37_strong_rws_ok.json"),
            pm);
        rws->init(make_repos(77u));
        rws->record({ 1 }, make_individual(10.0), make_individual(5.0));
        rws->consolidate();

        auto bad_rws = load_json_config(
            make_rws_json("IntegerRouletteWheelSelectionFunction", 0u, "[0]",
                          R"(,"memory_retention":"invalid")"),
            "test_i37_strong_rws_bad.json");
        if (!expect_invalid_argument(
                [&]() { rws->setup(bad_rws, pm); },
                "RouletteWheelSelectionFunction repeated setup with invalid memory_retention must throw")) {
            return false;
        }
        rws->consolidate();
        if (!require(rws->memory_retention() == adef::MemoryRetention::Rolling,
                     "RouletteWheelSelectionFunction failed setup must preserve retention") ||
            !verify_always_equals(rws, 1, 100,
                                  "RouletteWheelSelectionFunction failed setup must preserve retained scores")) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// 2. MedianFunction (Real & Integer) rolling vs. reset retention
// ============================================================================
bool test_median_function_retention(const adef::PrototypeManager& pm)
{
    // 2a. Explicit reset mode clears buffer on consolidate()
    {
        auto cfg = load_json_config(R"({
            "classname": "RealMedianFunction",
            "storage_size": 3,
            "initial_value": 0.5,
            "memory_retention": "reset"
        })", "test_i37_med_reset.json");
        auto fn = adef::make_and_setup_type<adef::RealMedianFunction>(cfg, pm);
        fn->record({ 9.0 });
        fn->record({ 9.0 });
        fn->consolidate();
        fn->record({ 1.0 });
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 1.0),
                     "MedianFunction reset mode must clear prior entries on consolidate()")) {
            return false;
        }
    }

    // 2b. RealMedianFunction rolling mode: empty preservation, no zero-padding, strict FIFO wrap-around
    {
        auto cfg = load_json_config(R"({
            "classname": "RealMedianFunction",
            "storage_size": 3,
            "initial_value": 0.5,
            "memory_retention": "rolling"
        })", "test_i37_med_rolling.json");
        auto fn = adef::make_and_setup_type<adef::RealMedianFunction>(cfg, pm);

        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.5),
                     "MedianFunction rolling empty consolidate must preserve initial_value")) {
            return false;
        }

        // Under capacity (no zero-padding): [5.0] -> [5.0, 1.0] -> [5.0, 1.0, 9.0]
        fn->record({ 5.0 });
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 5.0), "Median rolling [5] expected 5.0")) {
            return false;
        }
        fn->record({ 1.0 });
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 3.0), "Median rolling [5,1] expected 3.0")) {
            return false;
        }
        fn->record({ 9.0 });
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 5.0), "Median rolling [5,1,9] expected 5.0")) {
            return false;
        }

        // Repeated consolidate() without new records is idempotent
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 5.0), "Median rolling repeated consolidate expected 5.0")) {
            return false;
        }

        // Strict FIFO eviction across consolidate() calls (verifies nth_element never corrupts slot order)
        // [5, 1, 9] -> record 0 -> [0, 1, 9] (evicts 5) -> 1.0
        fn->record({ 0.0 });
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 1.0), "Median rolling [0,1,9] expected 1.0")) {
            return false;
        }
        // [0, 1, 9] -> record 8 -> [0, 8, 9] (evicts 1) -> 8.0
        fn->record({ 8.0 });
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 8.0), "Median rolling [0,8,9] expected 8.0")) {
            return false;
        }
        // [0, 8, 9] -> record 7 -> [0, 8, 7] (evicts 9) -> 7.0
        fn->record({ 7.0 });
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 7.0), "Median rolling [0,8,7] expected 7.0")) {
            return false;
        }
        // [0, 8, 7] -> multi-value record {100, 100} via 4-arg overload -> [100, 100, 7] -> 100.0
        fn->record({ 100.0, 100.0 }, make_individual(10.0), make_individual(5.0));
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 100.0), "Median rolling [100,100,7] expected 100.0")) {
            return false;
        }

        // Clone mid-window with storage_counter_ == 2 (slots [100, 100, 7], oldest is 7 at slot 2)
        auto copy = fn->clone();
        if (!require(copy->memory_retention() == adef::MemoryRetention::Rolling,
                     "MedianFunction clone must preserve Rolling retention")) {
            return false;
        }
        // Original: record 100 -> [100, 100, 100] (evicts 7, counter=0) -> 100
        //           record 2   -> [2, 100, 100]   (evicts 100, counter=1) -> 100
        //           record 2   -> [2, 2, 100]     (evicts 100, counter=2) -> 2
        fn->record({ 100.0 });
        fn->consolidate();
        fn->record({ 2.0 });
        fn->consolidate();
        fn->record({ 2.0 });
        fn->consolidate();

        // Clone: record 1 -> [100, 100, 1] (evicts 7, counter=0) -> 100
        //        record 1 -> [1, 100, 1]   (evicts 100, counter=1) -> 1
        //        consolidate again with no new records -> still 1
        copy->record({ 1.0 });
        copy->consolidate();
        if (!require(approx_equal(copy->generate(), 100.0),
                     "MedianFunction clone step 1 expected 100.0")) {
            return false;
        }
        copy->record({ 1.0 });
        copy->consolidate();
        copy->consolidate();
        if (!require(approx_equal(copy->generate(), 1.0) &&
                         approx_equal(fn->generate(), 2.0),
                     "MedianFunction clone isolation failed")) {
            return false;
        }

        // Switching Rolling -> Reset clears on the NEXT consolidate() after aggregating current window [2, 2, 100]
        fn->set_memory_retention(adef::MemoryRetention::Reset);
        fn->record({ 50.0 }); // [2, 2, 50] -> 2.0, then cleared
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 2.0),
                     "MedianFunction switch to Reset must aggregate prior buffer before clearing")) {
            return false;
        }
        fn->record({ 77.0 }); // [77] -> 77.0
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 77.0),
                     "MedianFunction switch to Reset must have cleared buffer")) {
            return false;
        }
    }

    // 2c. IntegerMedianFunction rolling with storage_size=4 (even/odd, negative values, FIFO)
    {
        auto cfg = load_json_config(R"({
            "classname": "IntegerMedianFunction",
            "storage_size": 4,
            "initial_value": 42,
            "memory_retention": "rolling"
        })", "test_i37_imed_rolling.json");
        auto fn = adef::make_and_setup_type<adef::IntegerMedianFunction>(cfg, pm);

        fn->record({ 10 });
        fn->consolidate();
        if (!require(fn->generate() == 10, "IntegerMedian rolling [10] expected 10")) {
            return false;
        }
        fn->record({ -20, 30 });
        fn->consolidate();
        if (!require(fn->generate() == 10, "IntegerMedian rolling [10,-20,30] expected 10")) {
            return false;
        }
        fn->record({ 0 });
        fn->consolidate();
        if (!require(fn->generate() == 5, "IntegerMedian rolling [10,-20,30,0] expected 5")) {
            return false;
        }
        // Evicts 10 -> [-40, -20, 30, 0] -> sorted [-40, -20, 0, 30] -> -10
        fn->record({ -40 });
        fn->consolidate();
        if (!require(fn->generate() == -10, "IntegerMedian rolling [-40,-20,30,0] expected -10")) {
            return false;
        }
    }

    // 2d. storage_size == 1, storage_size == 0, and repeated setup() reset semantics
    {
        auto fn = adef::make_and_setup_type<adef::RealMedianFunction>(
            load_json_config(
                R"({"classname":"RealMedianFunction","storage_size":1,"initial_value":0.5,"memory_retention":"rolling"})",
                "test_i37_med_k1.json"),
            pm);
        fn->record({ 0.2 });
        fn->consolidate();
        fn->record({ 0.9 });
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.9), "Median rolling storage_size=1 expected 0.9")) {
            return false;
        }

        // Re-setup after rolling with omitted retention resets retention to Reset and clears retained state
        fn->setup(
            load_json_config(
                R"({"classname":"RealMedianFunction","storage_size":3,"initial_value":0.25})",
                "test_i37_med_resetup_default.json"),
            pm);
        fn->consolidate();
        if (!require(fn->memory_retention() == adef::MemoryRetention::Reset &&
                         approx_equal(fn->generate(), 0.25),
                     "Median repeated setup omitting retention must reset to Reset and initial_value")) {
            return false;
        }

        // Re-setup from active generation-window mode directly to rolling succeeds and clears buckets
        fn->set_generation_window_mode(true);
        fn->record({ 0.99 });
        fn->setup(
            load_json_config(
                R"({"classname":"RealMedianFunction","storage_size":3,"initial_value":0.3,"memory_retention":"rolling"})",
                "test_i37_med_resetup_rolling.json"),
            pm);
        fn->consolidate();
        if (!require(fn->memory_retention() == adef::MemoryRetention::Rolling &&
                         approx_equal(fn->generate(), 0.3),
                     "Median repeated setup from generation-window mode to rolling must succeed and clear buckets")) {
            return false;
        }

        auto fn_zero = adef::make_and_setup_type<adef::RealMedianFunction>(
            load_json_config(
                R"({"classname":"RealMedianFunction","storage_size":0,"initial_value":0.42,"memory_retention":"rolling"})",
                "test_i37_med_k0.json"),
            pm);
        fn_zero->record({ 0.99 });
        fn_zero->consolidate();
        if (!require(approx_equal(fn_zero->generate(), 0.42),
                     "Median rolling storage_size=0 must preserve initial_value")) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// 3. WeightedAverageFunction rolling vs. reset retention
// ============================================================================
bool test_weighted_average_function_retention(const adef::PrototypeManager& pm)
{
    auto make_waf = [&](unsigned int object_size,
                        double initial_value,
                        const std::string& extra,
                        const std::string& tag) {
        return adef::make_and_setup_type<adef::WeightedAverageFunction>(
            load_json_config(
                R"({"classname":"WeightedAverageFunction",)"
                R"("scoring_function":{"classname":"ImprovedPercentageScoringFunction"},)"
                R"("object_size":)" + std::to_string(object_size) +
                    R"(,"initial_value":)" + std::to_string(initial_value) +
                    extra + "}",
                "test_i37_waf_" + tag + ".json"),
            pm);
    };

    // 3a. Explicit reset mode clears after consolidate()
    {
        auto fn = make_waf(3u, 0.5, R"(,"memory_retention":"reset")", "reset");
        fn->record({ 0.2 }, make_individual(100.0), make_individual(0.0));
        fn->consolidate();
        fn->record({ 0.9 }, make_individual(1.0), make_individual(0.0));
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.9),
                     "WeightedAverageFunction reset mode must clear prior entries")) {
            return false;
        }
    }

    // 3b. Rolling mode: empty, no zero-padding, FIFO wrap-around, non-positive eviction, clone isolation
    {
        auto fn = make_waf(3u, 0.5, R"(,"memory_retention":"rolling")", "rolling");

        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.5),
                     "WAF rolling empty consolidate must preserve initial_value")) {
            return false;
        }

        // [(0.2, 10)] -> 0.2
        fn->record({ 0.2 }, make_individual(10.0), make_individual(0.0));
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.2), "WAF rolling step 1 expected 0.2")) {
            return false;
        }

        // [(0.2, 10), (0.8, 30)] -> (2 + 24) / 40 = 0.65
        fn->record({ 0.8 }, make_individual(30.0), make_individual(0.0));
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.65), "WAF rolling step 2 expected 0.65")) {
            return false;
        }

        // [(0.2, 10), (0.8, 30), (0.5, 10)] -> (2 + 24 + 5) / 50 = 0.62
        fn->record({ 0.5 }, make_individual(10.0), make_individual(0.0));
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.62), "WAF rolling step 3 expected 0.62")) {
            return false;
        }

        // Repeated consolidate() without new records is idempotent
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.62), "WAF rolling repeated consolidate expected 0.62")) {
            return false;
        }

        // Evict (0.2, 10) -> [(0.9, 10), (0.8, 30), (0.5, 10)] -> (9 + 24 + 5) / 50 = 0.76
        fn->record({ 0.9 }, make_individual(10.0), make_individual(0.0));
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.76), "WAF rolling evict 1 expected 0.76")) {
            return false;
        }

        // Clone mid-window when valued_object_counter_ == 1 (oldest is (0.8, 30) at slot 1)
        auto copy = fn->clone();
        if (!require(copy->memory_retention() == adef::MemoryRetention::Rolling,
                     "WAF clone must preserve Rolling retention")) {
            return false;
        }

        // Original: evict (0.8, 30) with (0.1, 20) -> [(0.9, 10), (0.1, 20), (0.5, 10)] -> 0.40
        fn->record({ 0.1 }, make_individual(20.0), make_individual(0.0));
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.40), "WAF rolling evict 2 expected 0.40")) {
            return false;
        }

        // Original: evict (0.5, 10) with (0.3, 10) -> [(0.9, 10), (0.1, 20), (0.3, 10)] -> 0.35
        fn->record({ 0.3 }, make_individual(10.0), make_individual(0.0));
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.35), "WAF rolling evict 3 expected 0.35")) {
            return false;
        }

        // Clone: evict (0.8, 30) with (0.7, 30) -> [(0.9, 10), (0.7, 30), (0.5, 10)] -> (9+21+5)/50 = 0.70
        copy->record({ 0.7 }, make_individual(30.0), make_individual(0.0));
        copy->consolidate();
        copy->consolidate();
        if (!require(approx_equal(copy->generate(), 0.70), "WAF clone expected 0.70")) {
            return false;
        }

        // Evict all 3 positive entries on original with zero/negative scores -> must preserve 0.35
        fn->record({ 0.99 }, make_individual(5.0), make_individual(5.0));   // score = 0
        fn->record({ 0.99 }, make_individual(5.0), make_individual(10.0));  // score = -5
        fn->record({ 0.99 }, make_individual(1.0), make_individual(1.0));   // score = 0
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.35),
                     "WAF rolling all non-positive buffer must preserve current weighted_average 0.35")) {
            return false;
        }

        // Next single positive entry governs the average (non-positive retained entries ignored)
        fn->record({ 0.12 }, make_individual(4.0), make_individual(0.0));
        fn->consolidate();
        if (!require(approx_equal(fn->generate(), 0.12),
                     "WAF rolling single positive among non-positive expected 0.12")) {
            return false;
        }
    }

    // 3c. object_size == 1, object_size == 0, and repeated setup() reset semantics
    {
        auto fn1 = make_waf(1u, 0.5, R"(,"memory_retention":"rolling")", "k1");
        fn1->record({ 0.3 }, make_individual(100.0), make_individual(0.0));
        fn1->consolidate();
        fn1->record({ 0.7 }, make_individual(1.0), make_individual(0.0));
        fn1->consolidate();
        if (!require(approx_equal(fn1->generate(), 0.7), "WAF rolling object_size=1 expected 0.7")) {
            return false;
        }

        // Repeated setup omitting memory_retention resets state and mode
        fn1->setup(
            load_json_config(
                R"({"classname":"WeightedAverageFunction","scoring_function":{"classname":"ImprovedPercentageScoringFunction"},"object_size":3,"initial_value":0.25})",
                "test_i37_waf_resetup_default.json"),
            pm);
        fn1->consolidate();
        if (!require(fn1->memory_retention() == adef::MemoryRetention::Reset &&
                         approx_equal(fn1->generate(), 0.25),
                     "WAF repeated setup omitting retention must reset to Reset and initial_value")) {
            return false;
        }

        // Repeated setup from active generation-window mode directly to rolling
        fn1->set_generation_window_mode(true);
        fn1->record({ 0.99 }, make_individual(10.0), make_individual(0.0));
        fn1->setup(
            load_json_config(
                R"({"classname":"WeightedAverageFunction","scoring_function":{"classname":"ImprovedPercentageScoringFunction"},"object_size":3,"initial_value":0.4,"memory_retention":"rolling"})",
                "test_i37_waf_resetup_rolling.json"),
            pm);
        fn1->consolidate();
        if (!require(fn1->memory_retention() == adef::MemoryRetention::Rolling &&
                         approx_equal(fn1->generate(), 0.4),
                     "WAF repeated setup from generation-window mode to rolling must succeed and clear buckets")) {
            return false;
        }

        auto fn0 = make_waf(0u, 0.42, R"(,"memory_retention":"rolling")", "k0");
        fn0->record({ 0.9 }, make_individual(10.0), make_individual(0.0));
        fn0->consolidate();
        if (!require(approx_equal(fn0->generate(), 0.42),
                     "WAF rolling object_size=0 must preserve initial_value")) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// 4. RouletteWheelSelectionFunction (all 4 variants) rolling vs. reset
// ============================================================================
bool test_roulette_wheel_selection_retention(const adef::PrototypeManager& pm)
{
    auto parent = make_individual(10.0);
    auto win = make_individual(5.0);
    auto loss = make_individual(15.0);

    // 4a. Reset vs. rolling persistence across consecutive empty consolidations
    {
        auto fn_reset = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(
            load_json_config(
                make_rws_json("IntegerRouletteWheelSelectionFunction", 2u, "[0,1]",
                              R"(,"memory_retention":"reset")"),
                "test_i37_rws_reset.json"),
            pm);
        auto fn_rolling = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(
            load_json_config(
                make_rws_json("IntegerRouletteWheelSelectionFunction", 2u, "[0,1]",
                              R"(,"memory_retention":"rolling")"),
                "test_i37_rws_rolling.json"),
            pm);
        fn_reset->init(make_repos(1001u));
        fn_rolling->init(make_repos(1002u));

        // Initial empty consolidate -> uniform
        fn_rolling->consolidate();
        if (!verify_uniform_two(fn_rolling, 2000, 850, 1150,
                                "RWS rolling initial empty consolidate")) {
            return false;
        }

        fn_reset->record({ 0 }, parent, win);
        fn_reset->record({ 1 }, parent, loss);
        fn_reset->consolidate();

        fn_rolling->record({ 0 }, parent, win);
        fn_rolling->record({ 1 }, parent, loss);
        fn_rolling->consolidate();

        if (!verify_always_equals(fn_reset, 0, 100, "RWS reset after win") ||
            !verify_always_equals(fn_rolling, 0, 100, "RWS rolling after win")) {
            return false;
        }

        // Second consolidate() without new records: reset -> uniform, rolling -> still 100% cand 0
        fn_reset->consolidate();
        fn_rolling->consolidate();
        if (!verify_uniform_two(fn_reset, 2000, 850, 1150,
                                "RWS reset after empty consolidate") ||
            !verify_always_equals(fn_rolling, 0, 200,
                                  "RWS rolling after empty consolidate must retain cand 0")) {
            return false;
        }

        // Strict per-candidate FIFO eviction with score_size=2:
        // Cand 0: [win] -> record loss -> [win, loss] (0.5), still always selects 0
        fn_rolling->record({ 0 }, parent, loss);
        fn_rolling->consolidate();
        if (!verify_always_equals(fn_rolling, 0, 200,
                                  "RWS rolling cand 0 [win, loss] expected 100% cand 0")) {
            return false;
        }

        // Cand 0: [win, loss] -> record loss -> evicts win -> [loss, loss] (0.0) -> uniform fallback
        fn_rolling->record({ 0 }, parent, loss);
        fn_rolling->consolidate();
        if (!verify_uniform_two(fn_rolling, 2000, 850, 1150,
                                "RWS rolling after evicting cand 0 win must fall back to uniform")) {
            return false;
        }

        // Cand 1: [loss] -> record win -> [loss, win] (0.5) -> always selects 1
        fn_rolling->record({ 1 }, parent, win);
        fn_rolling->consolidate();
        if (!verify_always_equals(fn_rolling, 1, 200,
                                  "RWS rolling cand 1 [loss, win] expected 100% cand 1")) {
            return false;
        }
    }

    // 4b. Proportional trailing weights with score_size=3 across consolidations + clone isolation + determinism
    {
        auto cfg = load_json_config(
            make_rws_json("IntegerRouletteWheelSelectionFunction", 3u, "[0,1]",
                          R"(,"memory_retention":"rolling")"),
            "test_i37_rws_prop.json");
        auto fn_a = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(cfg, pm);
        auto fn_b = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(cfg, pm);
        fn_a->init(make_repos(2026u));
        fn_b->init(make_repos(2026u));

        for (auto& fn : { fn_a, fn_b }) {
            // Cand 0: [loss, win, win] -> 2/3; Cand 1: [win, win, win] -> 1.0
            fn->record({ 0 }, parent, loss);
            fn->record({ 0 }, parent, win);
            fn->record({ 0 }, parent, win);
            fn->record({ 1 }, parent, win);
            fn->record({ 1 }, parent, win);
            fn->record({ 1 }, parent, win);
            fn->consolidate();
        }

        // Clone fn_a mid-window and record divergent outcomes on fn_a vs clone
        auto fn_clone = fn_a->clone();
        fn_clone->init(make_repos(3030u));
        if (!require(fn_clone->memory_retention() == adef::MemoryRetention::Rolling,
                     "RWS clone must preserve Rolling retention")) {
            return false;
        }

        // Advance fn_a and fn_b identically:
        // Cand 0 + win -> [win, win, win] (1.0); Cand 1 + loss, loss -> [win, loss, loss] (1/3)
        // P(0) = 1.0 / (4/3) = 0.75
        for (auto& fn : { fn_a, fn_b }) {
            fn->record({ 0 }, parent, win);
            fn->record({ 1 }, parent, loss);
            fn->record({ 1 }, parent, loss);
            fn->consolidate();
        }

        constexpr int kDraws = 4000;
        int count0 = 0;
        for (int i = 0; i < kDraws; ++i) {
            const int a = fn_a->generate();
            const int b = fn_b->generate();
            if (!require(a == b, "RWS rolling same-seed determinism mismatch at draw " + std::to_string(i))) {
                return false;
            }
            if (a == 0) {
                ++count0;
            }
        }
        // N=4000, p=0.75 => mean=3000, stddev~=27.39; [2800, 3200] is +/-7.3 sigma
        if (!require(count0 >= 2800 && count0 <= 3200,
                     "RWS rolling proportional P(0)=0.75 expected ~3000/4000, got " +
                         std::to_string(count0))) {
            return false;
        }

        // Clone still had Cand 0 = [loss, win, win], Cand 1 = [win, win, win].
        // Record 3 losses on Cand 0 -> [loss, loss, loss] (0.0); Cand 1 stays 1.0 -> always selects 1
        fn_clone->record({ 0 }, parent, loss);
        fn_clone->record({ 0 }, parent, loss);
        fn_clone->record({ 0 }, parent, loss);
        fn_clone->consolidate();
        fn_clone->consolidate();
        if (!verify_always_equals(fn_clone, 1, 200,
                                  "RWS clone isolation after divergent rolling updates")) {
            return false;
        }
    }

    // 4c. Rolling mode combined with probability_floor > 0
    {
        auto fn = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(
            load_json_config(
                make_rws_json("IntegerRouletteWheelSelectionFunction", 2u, "[0,1]",
                              R"(,"memory_retention":"rolling","probability_floor":0.1)"),
                "test_i37_rws_floor.json"),
            pm);
        fn->init(make_repos(4040u));
        fn->record({ 0 }, parent, loss);
        fn->record({ 1 }, parent, win);
        fn->consolidate();
        fn->consolidate(); // retained: cand 0 = 0.0 + 0.1, cand 1 = 1.0 + 0.1 => P(0) = 1/12

        int count0 = 0;
        for (int i = 0; i < 4000; ++i) {
            if (fn->generate() == 0) {
                ++count0;
            }
        }
        // N=4000, p=1/12 => mean=333.3, stddev~=17.48; [220, 450] is +/-6.5 sigma
        if (!require(count0 >= 220 && count0 <= 450,
                     "RWS rolling + probability_floor=0.1 expected ~333/4000, got " +
                         std::to_string(count0))) {
            return false;
        }
    }

    // 4d. score_size == 1, score_size == 0 (no-op + invalid candidate still throws + scoring not called)
    {
        auto fn1 = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(
            load_json_config(
                make_rws_json("IntegerRouletteWheelSelectionFunction", 1u, "[0,1]",
                              R"(,"memory_retention":"rolling")"),
                "test_i37_rws_k1.json"),
            pm);
        fn1->init(make_repos(5050u));
        fn1->record({ 0 }, parent, win);
        fn1->record({ 1 }, parent, loss);
        fn1->consolidate();
        fn1->record({ 0 }, parent, loss);
        fn1->record({ 1 }, parent, win);
        fn1->consolidate();
        fn1->consolidate();
        if (!verify_always_equals(fn1, 1, 100, "RWS rolling score_size=1 expected cand 1")) {
            return false;
        }

        // Repeated setup omitting retention resets mode and clears state
        fn1->setup(
            load_json_config(
                make_rws_json("IntegerRouletteWheelSelectionFunction", 2u, "[0,1]"),
                "test_i37_rws_resetup_default.json"),
            pm);
        if (!require(fn1->memory_retention() == adef::MemoryRetention::Reset,
                     "RWS repeated setup omitting retention must reset to Reset") ||
            !verify_uniform_two(fn1, 2000, 850, 1150,
                                "RWS repeated setup must reset candidate scores to uniform")) {
            return false;
        }

        // Repeated setup from generation-window mode directly to rolling
        fn1->set_generation_window_mode(true);
        fn1->record({ 0 }, parent, win);
        fn1->setup(
            load_json_config(
                make_rws_json("IntegerRouletteWheelSelectionFunction", 2u, "[0,1]",
                              R"(,"memory_retention":"rolling")"),
                "test_i37_rws_resetup_rolling.json"),
            pm);
        fn1->consolidate();
        if (!require(fn1->memory_retention() == adef::MemoryRetention::Rolling,
                     "RWS repeated setup from generation-window mode to rolling must succeed") ||
            !verify_uniform_two(fn1, 2000, 850, 1150,
                                "RWS repeated setup to rolling must clear windowed scores")) {
            return false;
        }

        auto fn0 = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(
            load_json_config(
                make_rws_json("IntegerRouletteWheelSelectionFunction", 0u, "[0,1]",
                              R"(,"memory_retention":"rolling")",
                              "ThrowingScoringFunction"),
                "test_i37_rws_k0.json"),
            pm);
        fn0->init(make_repos(6060u));
        fn0->record({ 0 }, parent, win);
        fn0->record({ 1 }, parent, loss);
        fn0->consolidate();
        if (!verify_uniform_two(fn0, 2000, 850, 1150,
                                "RWS rolling score_size=0 must stay uniform")) {
            return false;
        }
        bool threw_logic = false;
        try {
            fn0->record({ 999 }, parent, win);
        }
        catch (const std::logic_error&) {
            threw_logic = true;
        }
        if (!require(threw_logic,
                     "RWS score_size=0 must still throw std::logic_error for unknown candidate")) {
            return false;
        }
    }

    // 4e. Remaining 3 variants: Real, IntegerControl, RealControl (including clone isolation)
    {
        auto fn_real = adef::make_and_setup_type<adef::RealRouletteWheelSelectionFunction>(
            load_json_config(
                make_rws_json("RealRouletteWheelSelectionFunction", 2u, "[0.25,0.75]",
                              R"(,"memory_retention":"rolling")"),
                "test_i37_rws_real.json"),
            pm);
        fn_real->init(make_repos(7001u));
        fn_real->record({ 0.75 }, parent, win);
        fn_real->consolidate();
        fn_real->consolidate();
        if (!verify_always_equals(fn_real, 0.75, 100,
                                  "RealRouletteWheelSelectionFunction rolling must retain winner")) {
            return false;
        }
    }
    {
        auto fn_ic = adef::make_and_setup_type<adef::IntegerControlRouletteWheelSelectionFunction>(
            load_json_config(
                make_rws_json(
                    "IntegerControlRouletteWheelSelectionFunction",
                    2u,
                    R"([{"classname":"IntegerConstantFunction","object":11},{"classname":"IntegerConstantFunction","object":22}])",
                    R"(,"memory_retention":"rolling")"),
                "test_i37_rws_ic.json"),
            pm);
        fn_ic->init(make_repos(7002u));
        std::shared_ptr<adef::IntegerFunction> cand_22;
        for (int i = 0; i < 200 && !cand_22; ++i) {
            auto picked = fn_ic->generate();
            if (picked->generate() == 22) {
                cand_22 = picked;
            }
        }
        if (!require(cand_22 != nullptr, "IntegerControlRWS failed to sample candidate 22")) {
            return false;
        }
        fn_ic->record({ cand_22 }, parent, win);
        fn_ic->consolidate();
        fn_ic->consolidate();
        if (!verify_always_equals(fn_ic, cand_22, 100,
                                  "IntegerControlRWS rolling must retain winning candidate")) {
            return false;
        }
    }
    {
        auto fn_rc = adef::make_and_setup_type<adef::RealControlRouletteWheelSelectionFunction>(
            load_json_config(
                make_rws_json(
                    "RealControlRouletteWheelSelectionFunction",
                    1u,
                    R"([{"classname":"RealMedianFunction","storage_size":2,"initial_value":0.1,"memory_retention":"rolling"},{"classname":"RealConstantFunction","object":0.9}])",
                    R"(,"memory_retention":"rolling")"),
                "test_i37_rws_rc.json"),
            pm);
        fn_rc->init(make_repos(7003u));
        std::shared_ptr<adef::RealFunction> cand_med;
        std::shared_ptr<adef::RealFunction> cand_const;
        for (int i = 0; i < 200 && (!cand_med || !cand_const); ++i) {
            auto picked = fn_rc->generate();
            if (std::dynamic_pointer_cast<adef::RealMedianFunction>(picked)) {
                cand_med = picked;
            }
            else {
                cand_const = picked;
            }
        }
        if (!require(cand_med != nullptr && cand_const != nullptr,
                     "RealControlRWS failed to sample both candidate functions")) {
            return false;
        }

        cand_med->record({ 0.4 });
        cand_med->consolidate();
        fn_rc->record({ cand_med }, parent, win);
        fn_rc->consolidate();

        auto rc_clone = fn_rc->clone();
        rc_clone->init(make_repos(7004u));

        // Mutate original outer winner and inner median
        fn_rc->record({ cand_med }, parent, loss);
        fn_rc->record({ cand_const }, parent, win);
        fn_rc->consolidate();
        cand_med->record({ 0.8 });
        cand_med->consolidate();

        // Clone keeps its own rolling outer selection (cand_med clone) and inner retained median (0.4)
        rc_clone->consolidate();
        auto clone_picked = rc_clone->generate();
        if (!require(clone_picked != cand_med &&
                         std::dynamic_pointer_cast<adef::RealMedianFunction>(clone_picked) != nullptr &&
                         approx_equal(clone_picked->generate(), 0.4) &&
                         clone_picked->memory_retention() == adef::MemoryRetention::Rolling &&
                         approx_equal(cand_med->generate(), 0.6),
                     "RealControlRWS clone must isolate both outer scores and nested rolling function")) {
            return false;
        }
        if (!verify_always_equals(fn_rc, cand_const, 50,
                                  "RealControlRWS original must switch to constant candidate")) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// 5. LearningPeriodFunction & ControlMechanism integration
// ============================================================================
bool test_learning_period_and_control_mechanism_integration(const adef::PrototypeManager& pm)
{
    // 5a. sliding_window + rolling is rejected during setup() (both LP > 0 and LP == 0)
    struct LpfCase {
        std::string lpf_class;
        std::string inner_json;
    };
    const std::vector<LpfCase> conflict_cases = {
        { "RealLearningPeriodFunction",
          R"({"classname":"RealMedianFunction","storage_size":3,"initial_value":0.5,"memory_retention":"rolling"})" },
        { "RealLearningPeriodFunction",
          R"({"classname":"WeightedAverageFunction","scoring_function":{"classname":"ImprovedPercentageScoringFunction"},"object_size":3,"initial_value":0.5,"memory_retention":"rolling"})" },
        { "IntegerLearningPeriodFunction",
          make_rws_json("IntegerRouletteWheelSelectionFunction", 3u, "[0,1]",
                        R"(,"memory_retention":"rolling")") }
    };
    for (std::size_t idx = 0; idx < conflict_cases.size(); ++idx) {
        for (unsigned int lp : { 3u, 0u }) {
            auto cfg = load_json_config(
                R"({"classname":")" + conflict_cases[idx].lpf_class +
                    R"(","learning_period":)" + std::to_string(lp) +
                    R"(,"mode":"sliding_window","object":)" +
                    conflict_cases[idx].inner_json + "}",
                "test_i37_lpf_conflict_" + std::to_string(idx) + "_" + std::to_string(lp) + ".json");
            if (!expect_invalid_argument(
                    [&]() { (void)adef::make_and_setup_type<adef::BaseFunction>(cfg, pm); },
                    "LearningPeriodFunction sliding_window + rolling (LP=" +
                        std::to_string(lp) + ") must throw std::invalid_argument")) {
                return false;
            }
        }
    }

    // Failed repeated LearningPeriodFunction::setup() preserves prior valid state
    {
        auto lpf = adef::make_and_setup_type<adef::RealLearningPeriodFunction>(
            load_json_config(
                R"({"classname":"RealLearningPeriodFunction","learning_period":2,"mode":"fixed_period","object":{"classname":"RealMedianFunction","storage_size":3,"initial_value":0.5,"memory_retention":"rolling"}})",
                "test_i37_lpf_strong_ok.json"),
            pm);
        auto bad_cfg = load_json_config(
            R"({"classname":"RealLearningPeriodFunction","learning_period":2,"mode":"sliding_window","object":{"classname":"RealMedianFunction","storage_size":3,"initial_value":0.1,"memory_retention":"rolling"}})",
            "test_i37_lpf_strong_bad.json");
        if (!expect_invalid_argument(
                [&]() { lpf->setup(bad_cfg, pm); },
                "LearningPeriodFunction repeated setup conflict must throw")) {
            return false;
        }
        if (!require(lpf->mode() == adef::LearningPeriodMode::FixedPeriod &&
                         lpf->learning_period() == 2u &&
                         approx_equal(lpf->generate(), 0.5),
                     "LearningPeriodFunction failed setup must preserve prior mode, LP, and value")) {
            return false;
        }
    }

    // 5b. sliding_window + explicit "reset" succeeds and preserves generation-age eviction
    {
        auto lpf = adef::make_and_setup_type<adef::RealLearningPeriodFunction>(
            load_json_config(
                R"({"classname":"RealLearningPeriodFunction","learning_period":2,"mode":"sliding_window","object":{"classname":"RealMedianFunction","storage_size":2,"initial_value":0.5,"memory_retention":"reset"}})",
                "test_i37_lpf_sw_reset.json"),
            pm);
        lpf->record({ 0.1 }, "object");
        lpf->record({ 0.1 }, "object");
        lpf->record({ 0.1 }, "object"); // > storage_size=2, still retained in gen-age window
        lpf->record({ 1 }, "generation");
        lpf->consolidate();
        lpf->record({ 0.9 }, "object");
        lpf->record({ 2 }, "generation");
        lpf->consolidate(); // window [1,2] = {0.1, 0.1, 0.1, 0.9} -> 0.1
        if (!require(approx_equal(lpf->generate(), 0.1),
                     "sliding_window + explicit reset expected 0.1 in window [1,2]")) {
            return false;
        }
    }

    // 5c. fixed_period + rolling consolidates every LP gens while retaining trailing K samples
    {
        auto lpf_med = adef::make_and_setup_type<adef::RealLearningPeriodFunction>(
            load_json_config(
                R"({"classname":"RealLearningPeriodFunction","learning_period":2,"mode":"fixed_period","object":{"classname":"RealMedianFunction","storage_size":3,"initial_value":0.5,"memory_retention":"rolling"}})",
                "test_i37_lpf_fp_med.json"),
            pm);
        lpf_med->record({ 1.0 }, "object");
        lpf_med->record({ 1 }, "generation");
        lpf_med->consolidate(); // G=1: not yet LP=2 -> stays 0.5
        if (!require(approx_equal(lpf_med->generate(), 0.5),
                     "fixed_period + rolling median G=1 must stay 0.5")) {
            return false;
        }
        lpf_med->record({ 1.0 }, "object");
        lpf_med->record({ 2 }, "generation");
        lpf_med->consolidate(); // G=2: [1, 1] -> 1.0 (retained)
        if (!require(approx_equal(lpf_med->generate(), 1.0),
                     "fixed_period + rolling median G=2 expected 1.0")) {
            return false;
        }
        lpf_med->record({ 9.0 }, "object");
        lpf_med->record({ 3 }, "generation");
        lpf_med->consolidate(); // G=3: stays 1.0
        lpf_med->record({ 4 }, "generation");
        lpf_med->consolidate(); // G=4: [1, 1, 9] -> 1.0 (proves period 1 samples were retained!)
        if (!require(approx_equal(lpf_med->generate(), 1.0),
                     "fixed_period + rolling median G=4 expected 1.0")) {
            return false;
        }
        lpf_med->record({ 9.0 }, "object");
        lpf_med->record({ 5 }, "generation");
        lpf_med->consolidate();
        lpf_med->record({ 6 }, "generation");
        lpf_med->consolidate(); // G=6: [9, 1, 9] -> 9.0 (oldest 1.0 evicted)
        if (!require(approx_equal(lpf_med->generate(), 9.0),
                     "fixed_period + rolling median G=6 expected 9.0")) {
            return false;
        }
    }

    // 5d. fixed_period + rolling with WeightedAverageFunction and RouletteWheelSelectionFunction
    {
        auto lpf_waf = adef::make_and_setup_type<adef::RealLearningPeriodFunction>(
            load_json_config(
                R"({"classname":"RealLearningPeriodFunction","learning_period":2,"object":{"classname":"WeightedAverageFunction","scoring_function":{"classname":"ImprovedPercentageScoringFunction"},"object_size":2,"initial_value":0.5,"memory_retention":"rolling"}})",
                "test_i37_lpf_fp_waf.json"),
            pm);
        lpf_waf->record({ 0.2 }, make_individual(10.0), make_individual(0.0), "object");
        lpf_waf->record({ 1 }, "generation");
        lpf_waf->consolidate();
        lpf_waf->record({ 2 }, "generation");
        lpf_waf->consolidate(); // [(0.2, 10)] -> 0.2
        lpf_waf->record({ 0.8 }, make_individual(10.0), make_individual(0.0), "object");
        lpf_waf->record({ 3 }, "generation");
        lpf_waf->consolidate();
        lpf_waf->record({ 4 }, "generation");
        lpf_waf->consolidate(); // [(0.2, 10), (0.8, 10)] -> 0.5 (retained from period 1)
        if (!require(approx_equal(lpf_waf->generate(), 0.5),
                     "fixed_period + rolling WAF G=4 expected 0.5")) {
            return false;
        }

        auto lpf_rws = adef::make_and_setup_type<adef::IntegerLearningPeriodFunction>(
            load_json_config(
                R"({"classname":"IntegerLearningPeriodFunction","learning_period":2,"object":)" +
                    make_rws_json("IntegerRouletteWheelSelectionFunction", 2u, "[0,1]",
                                  R"(,"memory_retention":"rolling")") +
                    "}",
                "test_i37_lpf_fp_rws.json"),
            pm);
        lpf_rws->init(make_repos(8080u));
        lpf_rws->record({ 1 }, make_individual(10.0), make_individual(5.0), "object");
        lpf_rws->record({ 2 }, "generation");
        lpf_rws->consolidate();
        // Empty period 2: still retains cand 1 win
        lpf_rws->record({ 4 }, "generation");
        lpf_rws->consolidate();
        if (!verify_always_equals(lpf_rws, 1, 100,
                                  "fixed_period + rolling RWS G=4 must retain cand 1")) {
            return false;
        }
    }

    // 5e. Standalone rolling vs. reset RouletteWheelSelectionFunction inside RealControlMechanism
    //     (without LearningPeriodFunction): proves per-generation consolidate() retains rolling
    //     memory across empty/non-improving generations while reset reverts to uniform, and that
    //     ControlMechanism::clone() preserves Rolling retention and deep-copy isolates buffers.
    {
        auto make_cm = [&](const std::string& retention,
                           const std::string& selection_classname,
                           const std::string& tag) {
            return adef::make_and_setup_type<adef::RealControlMechanism>(
                load_json_config(R"({
                    "classname": "RealControlMechanism",
                    "ControlRange": { "classname": "RealControlRange", "lower_bound": 0.0, "upper_bound": 1.0 },
                    "ControlParameter": { "classname": "RealSingleControlParameter" },
                    "ControlFunction": {
                        "classname": "SingleControlFunction",
                        "Function": {
                            "classname": "RealRouletteWheelSelectionFunction",
                            "scoring_function": { "classname": "SuccessScoringFunction" },
                            "score_size": 2,
                            "memory_retention": ")" + retention + R"(",
                            "object": [0.25, 0.75]
                        }
                    },
                    "ControlSelection": { "classname": ")" + selection_classname + R"(" },
                    "ControlUpdate": []
                })", "test_i37_cm_" + tag + ".json"),
                pm);
        };

        auto run_gen = [](auto& cm, const std::shared_ptr<TestRepository>& repos) -> double {
            cm->prepare_generation(repos);
            repos->parameters()->store("target_index", std::size_t{ 0 });
            const double val = cm->generate(repos);
            repos->parameters()->store("target_index", std::size_t{ 0 });
            cm->select(repos);
            cm->consolidate(repos);
            return val;
        };

        // Empty-generation retention: BetterOffspringControlSelection skips worse offspring
        auto cm_rolling = make_cm("rolling", "RealBetterOffspringControlSelection", "rolling");
        auto cm_reset = make_cm("reset", "RealBetterOffspringControlSelection", "reset");

        auto repos_rolling = make_repos(9090u);
        auto repos_reset = make_repos(9090u);
        for (auto& r : { repos_rolling, repos_reset }) {
            r->set_population(make_population_with_fitness({ 10.0 }, pm, "cm_p"));
            r->set_offspring(make_population_with_fitness({ 5.0 }, pm, "cm_o_win"));
        }
        cm_rolling->init(repos_rolling);
        cm_reset->init(repos_reset);

        // Gen 1: both draw the same winning candidate and record 1 success
        const double winner = run_gen(cm_rolling, repos_rolling);
        const double reset_winner = run_gen(cm_reset, repos_reset);
        if (!require(winner == reset_winner,
                     "Standalone ControlMechanism gen 1 same-seed winner mismatch")) {
            return false;
        }

        // Clone rolling ControlMechanism after gen 1; consolidate twice on an empty gen so
        // any regression that drops MemoryRetention::Rolling back to Reset on clone() is caught.
        auto cm_clone = cm_rolling->clone();
        auto repos_clone = make_repos(9091u);
        cm_clone->init(repos_clone);

        // Gen 2: non-improving offspring -> no new record, then consolidate()
        for (auto& r : { repos_rolling, repos_reset, repos_clone }) {
            r->set_population(make_population_with_fitness({ 10.0 }, pm, "cm_p2"));
            r->set_offspring(make_population_with_fitness({ 20.0 }, pm, "cm_o_loss"));
        }
        (void)run_gen(cm_rolling, repos_rolling);
        (void)run_gen(cm_clone, repos_clone);
        cm_clone->consolidate(repos_clone);
        (void)run_gen(cm_reset, repos_reset);

        // Subsequent generations: rolling and its clone still pick winner 100%; reset is uniform (~50%)
        int reset_winner_count = 0;
        for (int gen = 0; gen < 2000; ++gen) {
            cm_rolling->prepare_generation(repos_rolling);
            repos_rolling->parameters()->store("target_index", std::size_t{ 0 });
            if (!require(cm_rolling->generate(repos_rolling) == winner,
                         "Standalone rolling ControlMechanism must retain winner across empty gen")) {
                return false;
            }
            cm_clone->prepare_generation(repos_clone);
            repos_clone->parameters()->store("target_index", std::size_t{ 0 });
            if (!require(cm_clone->generate(repos_clone) == winner,
                         "Standalone rolling ControlMechanism clone must retain winner")) {
                return false;
            }
            cm_reset->prepare_generation(repos_reset);
            repos_reset->parameters()->store("target_index", std::size_t{ 0 });
            if (cm_reset->generate(repos_reset) == winner) {
                ++reset_winner_count;
            }
        }
        if (!require(reset_winner_count >= 850 && reset_winner_count <= 1150,
                     "Standalone reset ControlMechanism must revert to uniform after empty gen, got " +
                         std::to_string(reset_winner_count))) {
            return false;
        }

        // Divergent clone isolation: AllOffspringControlSelection records losses on the original
        // to evict its Gen 1 win (score_size = 2 -> uniform fallback) while the clone stays at 100%.
        auto cm_all = make_cm("rolling", "RealAllOffspringControlSelection", "all_rolling");
        auto repos_all = make_repos(9191u);
        repos_all->set_population(make_population_with_fitness({ 10.0 }, pm, "cm_all_p1"));
        repos_all->set_offspring(make_population_with_fitness({ 5.0 }, pm, "cm_all_o1"));
        cm_all->init(repos_all);

        const double all_winner = run_gen(cm_all, repos_all);

        auto cm_all_clone = cm_all->clone();
        auto repos_all_clone = make_repos(9192u);
        cm_all_clone->init(repos_all_clone);

        // Record 2 consecutive losses on cm_all (each generation still draws all_winner before eviction)
        repos_all->set_offspring(make_population_with_fitness({ 20.0 }, pm, "cm_all_loss"));
        const double g2_pick = run_gen(cm_all, repos_all);
        const double g3_pick = run_gen(cm_all, repos_all);
        if (!require(g2_pick == all_winner && g3_pick == all_winner,
                     "Standalone AllOffspring ControlMechanism should still draw winner before 2nd loss evicts win")) {
            return false;
        }

        // Consolidate clone twice without recording to confirm both isolation and retained Rolling mode
        cm_all_clone->consolidate(repos_all_clone);
        cm_all_clone->consolidate(repos_all_clone);

        int all_winner_count = 0;
        for (int gen = 0; gen < 2000; ++gen) {
            cm_all->prepare_generation(repos_all);
            repos_all->parameters()->store("target_index", std::size_t{ 0 });
            if (cm_all->generate(repos_all) == all_winner) {
                ++all_winner_count;
            }
            if (gen < 200) {
                cm_all_clone->prepare_generation(repos_all_clone);
                repos_all_clone->parameters()->store("target_index", std::size_t{ 0 });
                if (!require(cm_all_clone->generate(repos_all_clone) == all_winner,
                             "Standalone ControlMechanism clone must remain isolated from original losses")) {
                    return false;
                }
            }
        }
        if (!require(all_winner_count >= 850 && all_winner_count <= 1150,
                     "Standalone AllOffspring ControlMechanism must revert to uniform after evicting win, got " +
                         std::to_string(all_winner_count))) {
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
    pm.register_type("ThrowingScoringFunction", std::make_shared<ThrowingScoringFunction>());

    if (!test_parsing_and_validation(pm)) {
        return 1;
    }
    if (!test_median_function_retention(pm)) {
        return 1;
    }
    if (!test_weighted_average_function_retention(pm)) {
        return 1;
    }
    if (!test_roulette_wheel_selection_retention(pm)) {
        return 1;
    }
    if (!test_learning_period_and_control_mechanism_integration(pm)) {
        return 1;
    }

    std::cout << "All memory retention tests passed." << std::endl;
    return 0;
}
