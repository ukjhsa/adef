#include <any>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "adef.h"
#include "Configuration.h"
#include "Individual.h"
#include "Parameters.h"
#include "PrototypeManager.h"
#include "Random.h"
#include "Repository.h"
#include "cm/cf/func/ConstantFunction.h"
#include "cm/cf/func/Function.h"
#include "cm/cf/func/NormalDisFunction.h"
#include "cm/cf/func/CauchyDisFunction.h"
#include "cm/cf/func/RouletteWheelSelectionFunction.h"
#include "cm/cf/func/WeightedAverageFunction.h"
#include "cm/cf/func/sf/SuccessScoringFunction.h"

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

template<typename ValueType>
class CountingTypedFunction : public adef::Function<ValueType>
{
public:
    using Object = typename adef::Function<ValueType>::Object;

    explicit CountingTypedFunction(std::shared_ptr<int> setup_counter,
                                   Object value = Object{}) :
        setup_counter_(std::move(setup_counter)),
        value_(value)
    {
    }

    void setup(const adef::Configuration& /*config*/,
               const adef::PrototypeManager& /*pm*/) override
    {
        if (setup_counter_) {
            ++(*setup_counter_);
        }
    }

    Object generate() override
    {
        return value_;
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
    std::shared_ptr<int> setup_counter_;
    Object value_;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<CountingTypedFunction>(*this);
    }
};

class CountingSuccessScoringFunction : public adef::SuccessScoringFunction
{
public:
    explicit CountingSuccessScoringFunction(std::shared_ptr<int> call_counter) :
        call_counter_(std::move(call_counter))
    {
    }

    Score calculate_score(std::shared_ptr<const adef::Individual> parent,
                          std::shared_ptr<const adef::Individual> offspring) const override
    {
        if (call_counter_) {
            ++(*call_counter_);
        }
        return adef::SuccessScoringFunction::calculate_score(parent, offspring);
    }

private:
    std::shared_ptr<int> call_counter_;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<CountingSuccessScoringFunction>(*this);
    }
};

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
};

// Deterministic word-sequence Random that falls back to mt19937 after a finite
// number of cycles so rejection-based standard distributions can never hang.
class RepeatingWordSequenceRandom : public adef::Random
{
public:
    RepeatingWordSequenceRandom(std::vector<result_type> pattern,
                                std::size_t max_pattern_cycles,
                                SeedType fallback_seed = 42u) :
        adef::Random(fallback_seed),
        pattern_(std::move(pattern)),
        remaining_cycles_(max_pattern_cycles),
        pos_(0),
        fallback_draws_(0)
    {
    }

    RepeatingWordSequenceRandom(const RepeatingWordSequenceRandom& rhs) :
        adef::Random(rhs),
        pattern_(rhs.pattern_),
        remaining_cycles_(rhs.remaining_cycles_),
        pos_(rhs.pos_),
        fallback_draws_(rhs.fallback_draws_)
    {
    }

    result_type next() override
    {
        if (!pattern_.empty() && remaining_cycles_ > 0) {
            const result_type val = pattern_[pos_++];
            if (pos_ == pattern_.size()) {
                pos_ = 0;
                --remaining_cycles_;
            }
            return val;
        }
        ++fallback_draws_;
        return adef::Random::next();
    }

    std::size_t fallback_draws() const noexcept { return fallback_draws_; }

protected:
    void seed_engine(SeedType seed_value) override
    {
        adef::Random::seed_engine(seed_value);
        pos_ = 0;
    }

private:
    std::vector<result_type> pattern_;
    std::size_t remaining_cycles_;
    std::size_t pos_;
    std::size_t fallback_draws_;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<RepeatingWordSequenceRandom>(*this);
    }
};

std::shared_ptr<adef::Individual> make_individual(double fitness)
{
    auto ind = std::make_shared<adef::Individual>();
    ind->set_fitness_value(fitness);
    return ind;
}

std::shared_ptr<TestRepository> make_repos(adef::Random::SeedType seed)
{
    auto repos = std::make_shared<TestRepository>();
    repos->set_random(std::make_shared<adef::Random>(seed));
    return repos;
}

template<typename FunctionType>
bool expect_empty_generate_throws(std::shared_ptr<FunctionType> fn,
                                  const std::string& label)
{
    auto repos = make_repos(101u);
    fn->init(repos);

    bool threw = false;
    try {
        (void)fn->generate();
    }
    catch (const std::logic_error&) {
        threw = true;
    }
    return require(threw, label + ": expected std::logic_error on empty valued_objects_");
}

// ============================================================================
// 1. Empty-container guard across all four RouletteWheelSelectionFunction aliases
// ============================================================================
bool test_empty_container_throws(const adef::PrototypeManager& pm)
{
    // Default-constructed instances (no setup)
    if (!expect_empty_generate_throws(
            std::make_shared<adef::IntegerRouletteWheelSelectionFunction>(),
            "default IntegerRouletteWheelSelectionFunction")) {
        return false;
    }
    if (!expect_empty_generate_throws(
            std::make_shared<adef::RealRouletteWheelSelectionFunction>(),
            "default RealRouletteWheelSelectionFunction")) {
        return false;
    }
    if (!expect_empty_generate_throws(
            std::make_shared<adef::IntegerControlRouletteWheelSelectionFunction>(),
            "default IntegerControlRouletteWheelSelectionFunction")) {
        return false;
    }
    if (!expect_empty_generate_throws(
            std::make_shared<adef::RealControlRouletteWheelSelectionFunction>(),
            "default RealControlRouletteWheelSelectionFunction")) {
        return false;
    }

    // Missing, non-array, or empty "object" must fail fast in setup() with std::invalid_argument
    const std::vector<std::string> classnames = {
        "IntegerRouletteWheelSelectionFunction",
        "RealRouletteWheelSelectionFunction",
        "IntegerControlRouletteWheelSelectionFunction",
        "RealControlRouletteWheelSelectionFunction"
    };
    const std::vector<std::string> bad_object_clauses = {
        "",
        R"(,"object":null)",
        R"(,"object":123)",
        R"(,"object":{})",
        R"(,"object":[])"
    };
    for (const auto& cls : classnames) {
        for (std::size_t idx = 0; idx < bad_object_clauses.size(); ++idx) {
            auto cfg = load_json_config(
                R"({"classname":")" + cls +
                    R"(","scoring_function":{"classname":"SuccessScoringFunction"},"score_size":10)" +
                    bad_object_clauses[idx] + "}",
                "test_rws_empty_" + cls + "_" + std::to_string(idx) + ".json");
            if (!require_throws<std::invalid_argument>(
                    [&]() { (void)adef::make_and_setup_type<adef::BaseFunction>(cfg, pm); },
                    cls + " invalid/empty object clause #" + std::to_string(idx) +
                        " must throw std::invalid_argument during setup()")) {
                return false;
            }
        }
    }

    return true;
}

// ============================================================================
// 2. Zero-score and non-positive-score uniform fallback (k=1, k=2, k=4)
// ============================================================================
bool test_zero_score_uniform_fallback(const adef::PrototypeManager& pm)
{
    // k = 1
    {
        auto cfg = load_json_config(R"({
            "classname": "IntegerRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "SuccessScoringFunction" },
            "score_size": 10,
            "object": [7]
        })", "test_rws_zero_k1.json");
        auto fn = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(cfg, pm);
        fn->init(make_repos(11u));
        for (int i = 0; i < 50; ++i) {
            if (!require(fn->generate() == 7, "k=1 zero-score should always return sole candidate")) {
                return false;
            }
        }
    }

    // k = 2: initial zero scores, repeated batches without score mutation, and post-double-update reset
    {
        auto cfg = load_json_config(R"({
            "classname": "IntegerRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "SuccessScoringFunction" },
            "score_size": 10,
            "object": [0, 1]
        })", "test_rws_zero_k2.json");
        auto fn = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(cfg, pm);
        fn->init(make_repos(2026u));

        // Run two consecutive batches to verify generate() does not mutate scores into a biased state.
        // N=2000, p=0.5 => mean=1000, stddev~=22.36; [850, 1150] is +/-6.7 sigma.
        constexpr int kDraws = 2000;
        for (int batch = 0; batch < 2; ++batch) {
            std::vector<int> counts(2, 0);
            for (int i = 0; i < kDraws; ++i) {
                const int picked = fn->generate();
                if (!require(picked == 0 || picked == 1, "k=2 zero-score returned unexpected candidate")) {
                    return false;
                }
                ++counts[static_cast<std::size_t>(picked)];
            }
            for (std::size_t idx = 0; idx < 2; ++idx) {
                if (!require(counts[idx] >= 850 && counts[idx] <= 1150,
                             "k=2 zero-score batch " + std::to_string(batch) +
                                 " candidate " + std::to_string(idx) +
                                 " count out of uniform range: " + std::to_string(counts[idx]))) {
                    return false;
                }
            }
        }

        // Train candidate 1 to score 1.0, then reset scores to 0.0 via two consecutive update() calls.
        auto parent = make_individual(10.0);
        auto better = make_individual(5.0);
        fn->record({ 1 }, parent, better);
        fn->consolidate();
        fn->consolidate();

        std::vector<int> post_reset_counts(2, 0);
        for (int i = 0; i < kDraws; ++i) {
            const int picked = fn->generate();
            if (!require(picked == 0 || picked == 1, "k=2 post-reset returned unexpected candidate")) {
                return false;
            }
            ++post_reset_counts[static_cast<std::size_t>(picked)];
        }
        for (std::size_t idx = 0; idx < 2; ++idx) {
            if (!require(post_reset_counts[idx] >= 850 && post_reset_counts[idx] <= 1150,
                         "k=2 post-reset candidate " + std::to_string(idx) +
                             " count out of uniform range: " + std::to_string(post_reset_counts[idx]))) {
                return false;
            }
        }
    }

    // k = 4: initial zero scores (two consecutive batches) and post-double-update reset
    {
        auto cfg = load_json_config(R"({
            "classname": "IntegerRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "SuccessScoringFunction" },
            "score_size": 10,
            "object": [0, 1, 2, 3]
        })", "test_rws_zero_k4.json");
        auto fn = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(cfg, pm);
        fn->init(make_repos(3030u));

        // N=4000, p=0.25 => mean=1000, stddev~=27.39; [820, 1180] is +/-6.57 sigma.
        constexpr int kDraws = 4000;
        for (int batch = 0; batch < 2; ++batch) {
            std::vector<int> counts(4, 0);
            for (int i = 0; i < kDraws; ++i) {
                const int picked = fn->generate();
                if (!require(picked >= 0 && picked < 4, "k=4 zero-score returned unexpected candidate")) {
                    return false;
                }
                ++counts[static_cast<std::size_t>(picked)];
            }
            for (std::size_t idx = 0; idx < 4; ++idx) {
                if (!require(counts[idx] >= 820 && counts[idx] <= 1180,
                             "k=4 zero-score batch " + std::to_string(batch) +
                                 " candidate " + std::to_string(idx) +
                                 " count out of uniform range: " + std::to_string(counts[idx]))) {
                    return false;
                }
            }
        }

        auto parent = make_individual(10.0);
        auto better = make_individual(5.0);
        fn->record({ 3 }, parent, better);
        fn->consolidate();
        fn->consolidate();

        std::vector<int> post_reset_counts(4, 0);
        for (int i = 0; i < kDraws; ++i) {
            const int picked = fn->generate();
            if (!require(picked >= 0 && picked < 4, "k=4 post-reset returned unexpected candidate")) {
                return false;
            }
            ++post_reset_counts[static_cast<std::size_t>(picked)];
        }
        for (std::size_t idx = 0; idx < 4; ++idx) {
            if (!require(post_reset_counts[idx] >= 820 && post_reset_counts[idx] <= 1180,
                         "k=4 post-reset candidate " + std::to_string(idx) +
                             " count out of uniform range: " + std::to_string(post_reset_counts[idx]))) {
                return false;
            }
        }
    }

    // All-negative scores via ImprovedPercentageScoringFunction should also fall back to uniform selection
    {
        auto cfg = load_json_config(R"({
            "classname": "IntegerRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "ImprovedPercentageScoringFunction" },
            "score_size": 10,
            "object": [0, 1, 2]
        })", "test_rws_all_negative.json");
        auto fn = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(cfg, pm);
        fn->init(make_repos(4040u));

        // parent - offspring < 0 for every candidate
        fn->record({ 0 }, make_individual(1.0), make_individual(5.0)); // -4.0
        fn->record({ 1 }, make_individual(1.0), make_individual(2.0)); // -1.0
        fn->record({ 2 }, make_individual(1.0), make_individual(1.0)); //  0.0
        fn->consolidate();

        // N=3000, p=1/3 => mean=1000, stddev~=25.82; [830, 1170] is +/-6.58 sigma.
        constexpr int kDraws = 3000;
        std::vector<int> counts(3, 0);
        for (int i = 0; i < kDraws; ++i) {
            const int picked = fn->generate();
            if (!require(picked >= 0 && picked < 3, "all-negative returned unexpected candidate")) {
                return false;
            }
            ++counts[static_cast<std::size_t>(picked)];
        }
        for (std::size_t idx = 0; idx < 3; ++idx) {
            if (!require(counts[idx] >= 830 && counts[idx] <= 1170,
                         "all-negative candidate " + std::to_string(idx) +
                             " count out of uniform range: " + std::to_string(counts[idx]))) {
                return false;
            }
        }
    }

    return true;
}

// ============================================================================
// 3. Weighted proportional selection without index-0 bias
// ============================================================================
bool test_weighted_proportional_selection(const adef::PrototypeManager& pm)
{
    // Unequal positive scores via SuccessScoringFunction: averages [0.25, 0.50, 0.75] => ratios 1:2:3
    {
        auto cfg = load_json_config(R"({
            "classname": "IntegerRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "SuccessScoringFunction" },
            "score_size": 20,
            "object": [0, 1, 2]
        })", "test_rws_weighted_success.json");
        auto fn = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(cfg, pm);
        fn->init(make_repos(5050u));

        auto parent = make_individual(10.0);
        auto win = make_individual(5.0);
        auto loss = make_individual(15.0);

        // Candidate 0: 1/4 = 0.25
        fn->record({ 0 }, parent, win);
        fn->record({ 0 }, parent, loss);
        fn->record({ 0 }, parent, loss);
        fn->record({ 0 }, parent, loss);

        // Candidate 1: 2/4 = 0.50
        fn->record({ 1 }, parent, win);
        fn->record({ 1 }, parent, win);
        fn->record({ 1 }, parent, loss);
        fn->record({ 1 }, parent, loss);

        // Candidate 2: 3/4 = 0.75
        fn->record({ 2 }, parent, win);
        fn->record({ 2 }, parent, win);
        fn->record({ 2 }, parent, win);
        fn->record({ 2 }, parent, loss);

        fn->consolidate();

        // N=6000 => expected [1000, 2000, 3000]; max stddev~=38.7; tolerance +/-240 (>=6.2 sigma).
        constexpr int kDraws = 6000;
        std::vector<int> counts(3, 0);
        for (int i = 0; i < kDraws; ++i) {
            const int picked = fn->generate();
            if (!require(picked >= 0 && picked < 3, "weighted success returned unexpected candidate")) {
                return false;
            }
            ++counts[static_cast<std::size_t>(picked)];
        }
        if (!require(counts[0] >= 760 && counts[0] <= 1240 &&
                         counts[1] >= 1760 && counts[1] <= 2240 &&
                         counts[2] >= 2760 && counts[2] <= 3240,
                     "weighted success counts not proportional to 1:2:3 (" +
                         std::to_string(counts[0]) + ", " +
                         std::to_string(counts[1]) + ", " +
                         std::to_string(counts[2]) + ")")) {
            return false;
        }
    }

    // Small index-0 share [1.0, 9.0] via ImprovedPercentageScoringFunction => 10% vs 90%
    {
        auto cfg = load_json_config(R"({
            "classname": "IntegerRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "ImprovedPercentageScoringFunction" },
            "score_size": 10,
            "object": [0, 1]
        })", "test_rws_weighted_1_9.json");
        auto fn = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(cfg, pm);
        fn->init(make_repos(6060u));

        fn->record({ 0 }, make_individual(1.0), make_individual(0.0));
        fn->record({ 1 }, make_individual(9.0), make_individual(0.0));
        fn->consolidate();

        // N=5000, p0=0.1 => mean=500, stddev~=21.21; [360, 640] is +/-6.6 sigma.
        constexpr int kDraws = 5000;
        int count0 = 0;
        for (int i = 0; i < kDraws; ++i) {
            const int picked = fn->generate();
            if (!require(picked == 0 || picked == 1, "weighted 1:9 returned unexpected candidate")) {
                return false;
            }
            if (picked == 0) {
                ++count0;
            }
        }
        if (!require(count0 >= 360 && count0 <= 640,
                     "weighted 1:9 index-0 count out of range: " + std::to_string(count0))) {
            return false;
        }
    }

    // Equal positive scores [1.0, 1.0, 1.0] => 1/3 each (no index-0 bias)
    {
        auto cfg = load_json_config(R"({
            "classname": "IntegerRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "SuccessScoringFunction" },
            "score_size": 10,
            "object": [0, 1, 2]
        })", "test_rws_equal_positive.json");
        auto fn = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(cfg, pm);
        fn->init(make_repos(7070u));

        auto parent = make_individual(10.0);
        auto win = make_individual(5.0);
        fn->record({ 0 }, parent, win);
        fn->record({ 1 }, parent, win);
        fn->record({ 2 }, parent, win);
        fn->consolidate();

        constexpr int kDraws = 3000;
        std::vector<int> counts(3, 0);
        for (int i = 0; i < kDraws; ++i) {
            const int picked = fn->generate();
            if (!require(picked >= 0 && picked < 3, "equal positive returned unexpected candidate")) {
                return false;
            }
            ++counts[static_cast<std::size_t>(picked)];
        }
        for (std::size_t idx = 0; idx < 3; ++idx) {
            if (!require(counts[idx] >= 830 && counts[idx] <= 1170,
                         "equal positive candidate " + std::to_string(idx) +
                             " count out of range: " + std::to_string(counts[idx]))) {
                return false;
            }
        }
    }

    // Exact score_size window retention: score_size=4 keeps all 4 entries and evicts oldest on 5th;
    // score_size=1 retains its single entry instead of evicting immediately.
    {
        auto cfg = load_json_config(R"({
            "classname": "IntegerRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "SuccessScoringFunction" },
            "score_size": 4,
            "object": [0, 1]
        })", "test_rws_score_size_4.json");
        auto fn = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(cfg, pm);
        fn->init(make_repos(7171u));

        auto parent = make_individual(10.0);
        auto win = make_individual(5.0);
        auto loss = make_individual(15.0);

        // Candidate 0: [win, loss, loss, loss] -> exactly 4 entries -> score = 1/4 = 0.25
        // (would have dropped to 0.0 if the 4th push evicted the first entry).
        fn->record({ 0 }, parent, win);
        fn->record({ 0 }, parent, loss);
        fn->record({ 0 }, parent, loss);
        fn->record({ 0 }, parent, loss);

        // Candidate 1: [loss, win, win, win, win] -> 5th push evicts oldest loss -> [win, win, win, win] -> 1.0
        fn->record({ 1 }, parent, loss);
        fn->record({ 1 }, parent, win);
        fn->record({ 1 }, parent, win);
        fn->record({ 1 }, parent, win);
        fn->record({ 1 }, parent, win);

        fn->consolidate();

        // Expected P(0) = 0.25 / (0.25 + 1.0) = 0.20; N=5000 => mean=1000, stddev~=28.28; [810, 1190] is +/-6.7 sigma.
        constexpr int kDraws = 5000;
        int count0 = 0;
        for (int i = 0; i < kDraws; ++i) {
            if (fn->generate() == 0) {
                ++count0;
            }
        }
        if (!require(count0 >= 810 && count0 <= 1190,
                     "score_size=4 window retention expected P(0)=0.20 (1000/5000), got " +
                         std::to_string(count0))) {
            return false;
        }
    }
    {
        auto cfg = load_json_config(R"({
            "classname": "IntegerRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "SuccessScoringFunction" },
            "score_size": 1,
            "object": [0, 1]
        })", "test_rws_score_size_1.json");
        auto fn = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(cfg, pm);
        fn->init(make_repos(7272u));

        auto parent = make_individual(10.0);
        auto win = make_individual(5.0);
        auto loss = make_individual(15.0);

        fn->record({ 0 }, parent, loss);
        fn->record({ 1 }, parent, win);
        fn->consolidate();

        for (int i = 0; i < 200; ++i) {
            if (!require(fn->generate() == 1,
                         "score_size=1 must retain its single winning entry")) {
                return false;
            }
        }
    }

    return true;
}

// ============================================================================
// 4. Mixed zero / negative and positive scores
// ============================================================================
bool test_mixed_zero_and_positive_scores(const adef::PrototypeManager& pm)
{
    // [0.0, 1.0] => index 0 never selected
    {
        auto cfg = load_json_config(R"({
            "classname": "IntegerRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "SuccessScoringFunction" },
            "score_size": 10,
            "object": [0, 1]
        })", "test_rws_mixed_0_1.json");
        auto fn = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(cfg, pm);
        fn->init(make_repos(8080u));

        fn->record({ 0 }, make_individual(10.0), make_individual(15.0)); // 0
        fn->record({ 1 }, make_individual(10.0), make_individual(5.0));  // 1
        fn->consolidate();

        for (int i = 0; i < 1000; ++i) {
            if (!require(fn->generate() == 1, "mixed [0, 1] must never select zero-score index 0")) {
                return false;
            }
        }
    }

    // [1.0, 0.0] => trailing zero-score candidate never selected
    {
        auto cfg = load_json_config(R"({
            "classname": "IntegerRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "SuccessScoringFunction" },
            "score_size": 10,
            "object": [0, 1]
        })", "test_rws_mixed_1_0.json");
        auto fn = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(cfg, pm);
        fn->init(make_repos(8081u));

        fn->record({ 0 }, make_individual(10.0), make_individual(5.0));  // 1
        fn->record({ 1 }, make_individual(10.0), make_individual(15.0)); // 0
        fn->consolidate();

        for (int i = 0; i < 1000; ++i) {
            if (!require(fn->generate() == 0, "mixed [1, 0] must never select trailing zero-score index 1")) {
                return false;
            }
        }
    }

    // Interleaved [0.0, 1.0, 0.0, 3.0, 0.0] => only indices 1 (25%) and 3 (75%)
    {
        auto cfg = load_json_config(R"({
            "classname": "IntegerRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "ImprovedPercentageScoringFunction" },
            "score_size": 10,
            "object": [0, 1, 2, 3, 4]
        })", "test_rws_mixed_interleaved.json");
        auto fn = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(cfg, pm);
        fn->init(make_repos(8082u));

        fn->record({ 1 }, make_individual(1.0), make_individual(0.0));
        fn->record({ 3 }, make_individual(3.0), make_individual(0.0));
        fn->consolidate();

        // N=4000 => expected [0, 1000, 0, 3000, 0]; stddev~=27.39; +/-180 is +/-6.57 sigma.
        constexpr int kDraws = 4000;
        std::vector<int> counts(5, 0);
        for (int i = 0; i < kDraws; ++i) {
            const int picked = fn->generate();
            if (!require(picked >= 0 && picked < 5, "mixed interleaved returned unexpected candidate")) {
                return false;
            }
            ++counts[static_cast<std::size_t>(picked)];
        }
        if (!require(counts[0] == 0 && counts[2] == 0 && counts[4] == 0,
                     "mixed interleaved selected zero-score candidate")) {
            return false;
        }
        if (!require(counts[1] >= 820 && counts[1] <= 1180 &&
                         counts[3] >= 2820 && counts[3] <= 3180,
                     "mixed interleaved counts out of 25%/75% range (" +
                         std::to_string(counts[1]) + ", " + std::to_string(counts[3]) + ")")) {
            return false;
        }
    }

    // Mixed negative and positive scores [-5.0, 1.0, 3.0] => index 0 never selected; 1:3 ratio
    {
        auto cfg = load_json_config(R"({
            "classname": "IntegerRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "ImprovedPercentageScoringFunction" },
            "score_size": 10,
            "object": [0, 1, 2]
        })", "test_rws_mixed_neg_pos.json");
        auto fn = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(cfg, pm);
        fn->init(make_repos(8083u));

        fn->record({ 0 }, make_individual(0.0), make_individual(5.0)); // -5.0
        fn->record({ 1 }, make_individual(1.0), make_individual(0.0)); // +1.0
        fn->record({ 2 }, make_individual(3.0), make_individual(0.0)); // +3.0
        fn->consolidate();

        constexpr int kDraws = 4000;
        std::vector<int> counts(3, 0);
        for (int i = 0; i < kDraws; ++i) {
            const int picked = fn->generate();
            if (!require(picked >= 0 && picked < 3, "mixed neg/pos returned unexpected candidate")) {
                return false;
            }
            ++counts[static_cast<std::size_t>(picked)];
        }
        if (!require(counts[0] == 0, "mixed neg/pos must never select negative-score candidate")) {
            return false;
        }
        if (!require(counts[1] >= 820 && counts[1] <= 1180 &&
                         counts[2] >= 2820 && counts[2] <= 3180,
                     "mixed neg/pos positive counts out of 25%/75% range")) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// 5. Small positive weights (below epsilon), extreme scales, and boundary safety
// ============================================================================
bool test_small_weights_and_boundary_safety(const adef::PrototypeManager& pm)
{
    auto make_imp_rws = [&](const std::string& objects_json, const std::string& tag) {
        auto cfg = load_json_config(
            R"({"classname":"IntegerRouletteWheelSelectionFunction",)"
            R"("scoring_function":{"classname":"ImprovedPercentageScoringFunction"},)"
            R"("score_size":10,"object":)" + objects_json + "}",
            "test_rws_" + tag + ".json");
        return adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(cfg, pm);
    };

    // 5a. Equal tiny positive scores well below double::epsilon() (1e-20 and 1e-300)
    const std::vector<double> tiny_scales = { 1e-20, 1e-300 };
    for (std::size_t s = 0; s < tiny_scales.size(); ++s) {
        const double scale = tiny_scales[s];
        auto fn = make_imp_rws("[0, 1]", "tiny_eq_" + std::to_string(s));
        fn->init(make_repos(9000u + static_cast<adef::Random::SeedType>(s)));

        fn->record({ 0 }, make_individual(scale), make_individual(0.0));
        fn->record({ 1 }, make_individual(scale), make_individual(0.0));
        fn->consolidate();

        constexpr int kDraws = 2000;
        int count0 = 0;
        for (int i = 0; i < kDraws; ++i) {
            if (fn->generate() == 0) {
                ++count0;
            }
        }
        if (!require(count0 >= 850 && count0 <= 1150,
                     "equal tiny weights (scale index " + std::to_string(s) +
                         ") exhibited bias: count0=" + std::to_string(count0))) {
            return false;
        }
    }

    // 5b. Unequal tiny positive scores well below double::epsilon() ([1*scale, 3*scale]) => 25% / 75%
    for (std::size_t s = 0; s < tiny_scales.size(); ++s) {
        const double scale = tiny_scales[s];
        auto fn = make_imp_rws("[0, 1]", "tiny_uneq_" + std::to_string(s));
        fn->init(make_repos(9100u + static_cast<adef::Random::SeedType>(s)));

        fn->record({ 0 }, make_individual(scale), make_individual(0.0));
        fn->record({ 1 }, make_individual(3.0 * scale), make_individual(0.0));
        fn->consolidate();

        constexpr int kDraws = 4000;
        int count0 = 0;
        for (int i = 0; i < kDraws; ++i) {
            if (fn->generate() == 0) {
                ++count0;
            }
        }
        if (!require(count0 >= 820 && count0 <= 1180,
                     "unequal tiny weights 1:3 (scale index " + std::to_string(s) +
                         ") count0 out of 25% range: " + std::to_string(count0))) {
            return false;
        }
    }

    // 5c. Mixed zero and tiny positive scores: [0.0, 1e-20, 3e-20, 0.0]
    {
        auto fn = make_imp_rws("[0, 1, 2, 3]", "tiny_mixed");
        fn->init(make_repos(9200u));

        fn->record({ 1 }, make_individual(1e-20), make_individual(0.0));
        fn->record({ 2 }, make_individual(3e-20), make_individual(0.0));
        fn->consolidate();

        constexpr int kDraws = 4000;
        std::vector<int> counts(4, 0);
        for (int i = 0; i < kDraws; ++i) {
            const int picked = fn->generate();
            if (!require(picked >= 0 && picked < 4, "tiny mixed returned unexpected candidate")) {
                return false;
            }
            ++counts[static_cast<std::size_t>(picked)];
        }
        if (!require(counts[0] == 0 && counts[3] == 0,
                     "tiny mixed must never select zero-score candidates")) {
            return false;
        }
        if (!require(counts[1] >= 820 && counts[1] <= 1180 &&
                         counts[2] >= 2820 && counts[2] <= 3180,
                     "tiny mixed positive counts out of 25%/75% range")) {
            return false;
        }
    }

    // 5d. Huge positive scores whose raw sum would overflow double ([1e308, 1e308])
    {
        auto fn = make_imp_rws("[0, 1]", "huge_weights");
        fn->init(make_repos(9300u));

        fn->record({ 0 }, make_individual(1e308), make_individual(0.0));
        fn->record({ 1 }, make_individual(1e308), make_individual(0.0));
        fn->consolidate();

        constexpr int kDraws = 2000;
        int count0 = 0;
        for (int i = 0; i < kDraws; ++i) {
            const int picked = fn->generate();
            if (!require(picked == 0 || picked == 1, "huge weights returned unexpected candidate")) {
                return false;
            }
            if (picked == 0) {
                ++count0;
            }
        }
        if (!require(count0 >= 850 && count0 <= 1150,
                     "huge weights count0 out of uniform range: " + std::to_string(count0))) {
            return false;
        }
    }

    // 5e. Infinite positive scores do not produce NaN or throw
    {
        const double inf = std::numeric_limits<double>::infinity();
        auto fn = make_imp_rws("[0, 1, 2]", "inf_weights");
        fn->init(make_repos(9350u));

        fn->record({ 0 }, make_individual(1.0), make_individual(0.0));
        fn->record({ 1 }, make_individual(inf), make_individual(0.0));
        fn->record({ 2 }, make_individual(inf), make_individual(0.0));
        fn->consolidate();

        constexpr int kDraws = 2000;
        std::vector<int> counts(3, 0);
        for (int i = 0; i < kDraws; ++i) {
            const int picked = fn->generate();
            if (!require(picked >= 0 && picked < 3, "inf weights returned unexpected candidate")) {
                return false;
            }
            ++counts[static_cast<std::size_t>(picked)];
        }
        if (!require(counts[0] == 0 &&
                         counts[1] >= 850 && counts[1] <= 1150 &&
                         counts[2] >= 850 && counts[2] <= 1150,
                     "inf weights should select only +inf candidates uniformly")) {
            return false;
        }
    }

    // 5f. Lower (0u) and upper (max()) RNG word boundary tests on [0.0, 1.0, 2.0, 0.0] and [1.0, 2.0, 3.0]
    {
        auto fn = make_imp_rws("[0, 1, 2, 3]", "boundary_mixed");
        fn->record({ 1 }, make_individual(1.0), make_individual(0.0));
        fn->record({ 2 }, make_individual(2.0), make_individual(0.0));
        fn->consolidate();

        // Lower boundary: RNG emits 0u words => must pick index 1 (never zero-weight index 0)
        auto low_rng = std::make_shared<RepeatingWordSequenceRandom>(
            std::vector<adef::Random::result_type>{ 0u, 0u }, 8u, 123u);
        auto low_repos = std::make_shared<TestRepository>();
        low_repos->set_random(low_rng);
        fn->init(low_repos);

        const int low_pick = fn->generate();
        if (!require(low_pick == 1 || low_pick == 2,
                     "lower boundary must only pick positive-weight candidates")) {
            return false;
        }
        if (low_rng->fallback_draws() == 0) {
            if (!require(low_pick == 1,
                         "lower boundary (rnd == 0) should select first positive-weight candidate (index 1)")) {
                return false;
            }
        }

        // Upper boundary: RNG emits max() words => must not throw and must never pick trailing zero-weight index 3
        auto high_rng = std::make_shared<RepeatingWordSequenceRandom>(
            std::vector<adef::Random::result_type>{ adef::Random::max(), adef::Random::max() }, 8u, 456u);
        auto high_repos = std::make_shared<TestRepository>();
        high_repos->set_random(high_rng);
        fn->init(high_repos);

        const int high_pick = fn->generate();
        if (!require(high_pick == 1 || high_pick == 2,
                     "upper boundary must not pick trailing zero-weight candidate")) {
            return false;
        }
        if (high_rng->fallback_draws() == 0) {
            if (!require(high_pick == 2,
                         "upper boundary (max word) should select last positive-weight candidate (index 2)")) {
                return false;
            }
        }
    }

    {
        auto fn = make_imp_rws("[0, 1, 2]", "boundary_all_pos");
        fn->record({ 0 }, make_individual(0.1), make_individual(0.0));
        fn->record({ 1 }, make_individual(0.2), make_individual(0.0));
        fn->record({ 2 }, make_individual(0.3), make_individual(0.0));
        fn->consolidate();

        auto high_rng = std::make_shared<RepeatingWordSequenceRandom>(
            std::vector<adef::Random::result_type>{ adef::Random::max(), adef::Random::max() }, 8u, 789u);
        auto high_repos = std::make_shared<TestRepository>();
        high_repos->set_random(high_rng);
        fn->init(high_repos);

        for (int i = 0; i < 4; ++i) {
            const int picked = fn->generate();
            if (!require(picked >= 0 && picked < 3,
                         "upper boundary on all-positive weights must return a valid candidate without throwing")) {
                return false;
            }
        }
    }

    return true;
}

// ============================================================================
// 6. All four type aliases and SaNSDE-like RealControlRouletteWheelSelectionFunction
// ============================================================================
bool test_all_aliases_and_sansde_control_function(const adef::PrototypeManager& pm)
{
    // RealRouletteWheelSelectionFunction
    {
        auto cfg = load_json_config(R"({
            "classname": "RealRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "SuccessScoringFunction" },
            "score_size": 10,
            "object": [0.25, 0.75]
        })", "test_rws_alias_real.json");
        auto fn = adef::make_and_setup_type<adef::RealRouletteWheelSelectionFunction>(cfg, pm);
        fn->init(make_repos(1001u));

        int count_first = 0;
        constexpr int kDraws = 2000;
        for (int i = 0; i < kDraws; ++i) {
            const double val = fn->generate();
            if (!require(val == 0.25 || val == 0.75, "RealRouletteWheelSelectionFunction returned unexpected value")) {
                return false;
            }
            if (val == 0.25) {
                ++count_first;
            }
        }
        if (!require(count_first >= 850 && count_first <= 1150,
                     "RealRouletteWheelSelectionFunction zero-score selection biased")) {
            return false;
        }
    }

    // IntegerControlRouletteWheelSelectionFunction
    {
        auto cfg = load_json_config(R"({
            "classname": "IntegerControlRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "SuccessScoringFunction" },
            "score_size": 10,
            "object": [
                { "classname": "IntegerConstantFunction", "object": 11 },
                { "classname": "IntegerConstantFunction", "object": 22 }
            ]
        })", "test_rws_alias_int_ctrl.json");
        auto fn = adef::make_and_setup_type<adef::IntegerControlRouletteWheelSelectionFunction>(cfg, pm);
        fn->init(make_repos(1002u));

        int count_11 = 0;
        constexpr int kDraws = 2000;
        for (int i = 0; i < kDraws; ++i) {
            auto picked = fn->generate();
            if (!require(picked != nullptr, "IntegerControlRouletteWheelSelectionFunction returned null")) {
                return false;
            }
            const int v = picked->generate();
            if (!require(v == 11 || v == 22, "IntegerControlRouletteWheelSelectionFunction returned unexpected inner value")) {
                return false;
            }
            if (v == 11) {
                ++count_11;
            }
        }
        if (!require(count_11 >= 850 && count_11 <= 1150,
                     "IntegerControlRouletteWheelSelectionFunction zero-score selection biased")) {
            return false;
        }
    }

    // RealControlRouletteWheelSelectionFunction matching example/SaNSDE.json (Normal vs Cauchy)
    {
        auto cfg = load_json_config(R"({
            "classname": "RealControlRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "SuccessScoringFunction" },
            "score_size": 50,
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
        })", "test_rws_sansde_ctrl.json");
        auto fn = adef::make_and_setup_type<adef::RealControlRouletteWheelSelectionFunction>(cfg, pm);
        fn->init(make_repos(1003u));

        constexpr int kDraws = 2000;
        int normal_count = 0;
        int cauchy_count = 0;
        std::shared_ptr<adef::RealFunction> cauchy_ptr;
        for (int i = 0; i < kDraws; ++i) {
            auto picked = fn->generate();
            if (!require(picked != nullptr, "SaNSDE RouletteWheel returned null function")) {
                return false;
            }
            if (std::dynamic_pointer_cast<adef::RealNormalDisFunction>(picked) != nullptr) {
                ++normal_count;
            }
            else if (std::dynamic_pointer_cast<adef::RealCauchyDisFunction>(picked) != nullptr) {
                ++cauchy_count;
                cauchy_ptr = picked;
            }
            else {
                return require(false, "SaNSDE RouletteWheel returned unexpected function subtype");
            }
        }
        if (!require(normal_count >= 850 && normal_count <= 1150 &&
                         cauchy_count >= 850 && cauchy_count <= 1150 &&
                         cauchy_ptr != nullptr,
                     "SaNSDE initial zero-score selection must sample Normal and Cauchy uniformly (" +
                         std::to_string(normal_count) + " vs " + std::to_string(cauchy_count) + ")")) {
            return false;
        }

        // Record wins for Cauchy only -> after update(), Cauchy is selected 100% of the time
        fn->record({ cauchy_ptr }, make_individual(10.0), make_individual(5.0));
        fn->consolidate();
        for (int i = 0; i < 200; ++i) {
            auto picked = fn->generate();
            if (!require(picked == cauchy_ptr,
                         "SaNSDE RouletteWheel should select Cauchy 100% when only Cauchy has positive score")) {
                return false;
            }
        }

        // Second update() resets scores to [0, 0] -> reverts to uniform Normal/Cauchy selection
        fn->consolidate();
        int reset_cauchy_count = 0;
        for (int i = 0; i < kDraws; ++i) {
            if (fn->generate() == cauchy_ptr) {
                ++reset_cauchy_count;
            }
        }
        if (!require(reset_cauchy_count >= 850 && reset_cauchy_count <= 1150,
                     "SaNSDE RouletteWheel should sample uniformly after repeated update() resets scores")) {
            return false;
        }
    }

    return true;
}

// ============================================================================
// 7. Determinism and clone isolation
// ============================================================================
bool test_determinism_and_clone_isolation(const adef::PrototypeManager& pm)
{
    auto cfg = load_json_config(R"({
        "classname": "IntegerRouletteWheelSelectionFunction",
        "scoring_function": { "classname": "ImprovedPercentageScoringFunction" },
        "score_size": 10,
        "object": [0, 1, 2, 3]
    })", "test_rws_determinism.json");

    auto proto = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(cfg, pm);

    // Zero-score determinism
    {
        auto fn_a = proto->clone();
        auto fn_b = proto->clone();
        fn_a->init(make_repos(7777u));
        fn_b->init(make_repos(7777u));

        for (int i = 0; i < 200; ++i) {
            if (!require(fn_a->generate() == fn_b->generate(),
                         "zero-score determinism failed at draw " + std::to_string(i))) {
                return false;
            }
        }
    }

    // Weighted determinism + clone isolation
    {
        auto fn_a = proto->clone();
        auto fn_b = proto->clone();
        fn_a->init(make_repos(8888u));
        fn_b->init(make_repos(8888u));

        for (auto& fn : { fn_a, fn_b }) {
            fn->record({ 0 }, make_individual(1.0), make_individual(0.0));
            fn->record({ 1 }, make_individual(2.0), make_individual(0.0));
            fn->record({ 2 }, make_individual(3.0), make_individual(0.0));
            fn->record({ 3 }, make_individual(4.0), make_individual(0.0));
            fn->consolidate();
        }

        // Clone fn_a AFTER updating and mutate fn_a further; fn_c must remain identical to fn_b.
        auto fn_c = fn_a->clone();
        fn_c->init(make_repos(8888u));

        // Mutate fn_a so only candidate 0 has positive score
        fn_a->record({ 0 }, make_individual(10.0), make_individual(0.0));
        fn_a->consolidate();

        for (int i = 0; i < 200; ++i) {
            if (!require(fn_a->generate() == 0,
                         "mutated clone fn_a should select candidate 0 exclusively")) {
                return false;
            }
            if (!require(fn_b->generate() == fn_c->generate(),
                         "weighted determinism / clone isolation failed at draw " + std::to_string(i))) {
                return false;
            }
        }
    }

    return true;
}

// ============================================================================
// 8. Setup-time candidate & scoring_function validation and state preservation
// ============================================================================
bool test_candidate_and_scoring_function_validation(adef::PrototypeManager pm)
{
    auto real_setup_count = std::make_shared<int>(0);
    auto int_setup_count = std::make_shared<int>(0);
    pm.register_type("CountingRealFunction",
                     std::make_shared<CountingTypedFunction<double>>(real_setup_count, 1.5));
    pm.register_type("CountingIntegerFunction",
                     std::make_shared<CountingTypedFunction<int>>(int_setup_count, 9));

    // 8a. IntegerControlRouletteWheelSelectionFunction rejects incompatible real candidates
    //     before invoking child setup() and preserves prior valid candidates on failure.
    {
        auto ok_cfg = load_json_config(R"({
            "classname": "IntegerControlRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "SuccessScoringFunction" },
            "score_size": 5,
            "object": [
                { "classname": "IntegerConstantFunction", "object": 7 }
            ]
        })", "test_rws_ic_ok.json");
        auto fn = adef::make_and_setup_type<adef::IntegerControlRouletteWheelSelectionFunction>(
            ok_cfg, pm);
        fn->init(make_repos(31u));

        const std::vector<std::string> bad_candidates = {
            R"({"classname":"CountingRealFunction"})",
            R"({})",
            R"({"classname":""})",
            R"({"classname":123})",
            R"({"classname":"UnregisteredCandidateFunction"})",
            R"(42)"
        };
        for (std::size_t i = 0; i < bad_candidates.size(); ++i) {
            auto bad_cfg = load_json_config(
                R"({
                    "classname": "IntegerControlRouletteWheelSelectionFunction",
                    "scoring_function": { "classname": "SuccessScoringFunction" },
                    "score_size": 5,
                    "object": [)" + bad_candidates[i] + R"(]
                })",
                "test_rws_ic_bad_" + std::to_string(i) + ".json");
            if (!require_throws<std::invalid_argument>(
                    [&]() { fn->setup(bad_cfg, pm); },
                    "IntegerControlRouletteWheelSelectionFunction bad candidate #" +
                        std::to_string(i) + " must throw std::invalid_argument")) {
                return false;
            }
        }
        if (!require(*real_setup_count == 0,
                     "Incompatible real candidate must never execute setup()")) {
            return false;
        }
        auto picked = fn->generate();
        if (!require(picked != nullptr && picked->generate() == 7,
                     "Failed IntegerControlRouletteWheelSelectionFunction::setup must preserve prior candidates")) {
            return false;
        }
    }

    // 8b. RealControlRouletteWheelSelectionFunction rejects incompatible integer candidates
    //     before invoking child setup() and preserves prior valid candidates on failure.
    {
        auto ok_cfg = load_json_config(R"({
            "classname": "RealControlRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "SuccessScoringFunction" },
            "score_size": 5,
            "object": [
                { "classname": "RealConstantFunction", "object": 3.5 }
            ]
        })", "test_rws_rc_ok.json");
        auto fn = adef::make_and_setup_type<adef::RealControlRouletteWheelSelectionFunction>(
            ok_cfg, pm);
        fn->init(make_repos(32u));

        auto bad_cfg = load_json_config(R"({
            "classname": "RealControlRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "SuccessScoringFunction" },
            "score_size": 5,
            "object": [
                { "classname": "CountingIntegerFunction" }
            ]
        })", "test_rws_rc_bad.json");
        if (!require_throws<std::invalid_argument>(
                [&]() { fn->setup(bad_cfg, pm); },
                "RealControlRouletteWheelSelectionFunction incompatible integer candidate must throw") ||
            !require(*int_setup_count == 0,
                     "Incompatible integer candidate must never execute setup()")) {
            return false;
        }
        auto picked = fn->generate();
        if (!require(picked != nullptr && picked->generate() == 3.5,
                     "Failed RealControlRouletteWheelSelectionFunction::setup must preserve prior candidates")) {
            return false;
        }

        auto empty_cfg = load_json_config(R"({
            "classname": "RealControlRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "SuccessScoringFunction" },
            "score_size": 5,
            "object": []
        })", "test_rws_rc_empty.json");
        if (!require_throws<std::invalid_argument>(
                [&]() { fn->setup(empty_cfg, pm); },
                "Repeated setup with empty object array must throw std::invalid_argument") ||
            !require(fn->generate() != nullptr && fn->generate()->generate() == 3.5,
                     "Repeated setup with empty object array must preserve prior candidates")) {
            return false;
        }
    }

    // 8c. ScoredFunction ("scoring_function") validation across RouletteWheelSelectionFunction
    //     and WeightedAverageFunction: zero child setup calls and state preservation on failure.
    {
        auto rws_ok = load_json_config(R"({
            "classname": "RealRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "SuccessScoringFunction" },
            "score_size": 5,
            "object": [0.25, 0.75]
        })", "test_rws_sf_ok.json");
        auto rws = adef::make_and_setup_type<adef::RealRouletteWheelSelectionFunction>(rws_ok, pm);
        rws->init(make_repos(41u));
        rws->record({ 0.75 }, make_individual(10.0), make_individual(2.0));
        rws->consolidate();

        auto waf_ok = load_json_config(R"({
            "classname": "WeightedAverageFunction",
            "scoring_function": { "classname": "ImprovedPercentageScoringFunction" },
            "object_size": 5,
            "initial_value": 0.5
        })", "test_waf_sf_ok.json");
        auto waf = adef::make_and_setup_type<adef::WeightedAverageFunction>(waf_ok, pm);
        waf->record({ 0.25 }, make_individual(10.0), make_individual(5.0));
        waf->consolidate();
        if (!require(std::abs(waf->generate() - 0.25) < 1e-12,
                     "WeightedAverageFunction pre-failure value expected 0.25")) {
            return false;
        }

        const std::vector<std::string> bad_scoring = {
            R"({"classname":"CountingRealFunction"})",
            R"({})",
            R"({"classname":""})",
            R"({"classname":"UnregisteredScoringFunction"})",
            R"(null)",
            R"(123)"
        };
        for (std::size_t i = 0; i < bad_scoring.size(); ++i) {
            auto rws_bad = load_json_config(
                R"({
                    "classname": "RealRouletteWheelSelectionFunction",
                    "scoring_function": )" + bad_scoring[i] + R"(,
                    "score_size": 5,
                    "object": [0.1]
                })",
                "test_rws_sf_bad_" + std::to_string(i) + ".json");
            auto waf_bad = load_json_config(
                R"({
                    "classname": "WeightedAverageFunction",
                    "scoring_function": )" + bad_scoring[i] + R"(,
                    "object_size": 5,
                    "initial_value": 0.9
                })",
                "test_waf_sf_bad_" + std::to_string(i) + ".json");
            if (!require_throws<std::invalid_argument>(
                    [&]() { rws->setup(rws_bad, pm); },
                    "RouletteWheelSelectionFunction invalid scoring_function #" +
                        std::to_string(i) + " must throw std::invalid_argument") ||
                !require_throws<std::invalid_argument>(
                    [&]() { waf->setup(waf_bad, pm); },
                    "WeightedAverageFunction invalid scoring_function #" +
                        std::to_string(i) + " must throw std::invalid_argument")) {
                return false;
            }
        }
        if (!require(*real_setup_count == 0,
                     "Incompatible scoring_function prototype must never execute setup()")) {
            return false;
        }

        // Prior scoring_function and consolidated values must remain intact and usable.
        if (!require(rws->generate() == 0.75 && std::abs(waf->generate() - 0.25) < 1e-12,
                     "Failed scoring_function setup must preserve prior consolidated values")) {
            return false;
        }
        rws->record({ 0.25 }, make_individual(10.0), make_individual(1.0));
        rws->consolidate();
        waf->record({ 0.8 }, make_individual(10.0), make_individual(2.0));
        waf->consolidate();
        if (!require(rws->generate() == 0.25 && std::abs(waf->generate() - 0.8) < 1e-12,
                     "Preserved scoring_function must remain valid for subsequent scoring")) {
            return false;
        }
    }

    // 8d. Scalar candidate validation: integer truncation/overflow, real type check, and bool check.
    {
        auto irws_ok = load_json_config(R"({
            "classname": "IntegerRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "SuccessScoringFunction" },
            "score_size": 5,
            "object": [11]
        })", "test_irws_scalar_ok.json");
        auto irws = adef::make_and_setup_type<adef::IntegerRouletteWheelSelectionFunction>(irws_ok, pm);
        irws->init(make_repos(51u));

        for (const std::string& bad_int : { "1.5", "2147483648", "-2147483649", "\"1\"", "true", "null" }) {
            auto bad_cfg = load_json_config(
                R"({
                    "classname": "IntegerRouletteWheelSelectionFunction",
                    "scoring_function": { "classname": "SuccessScoringFunction" },
                    "score_size": 5,
                    "object": [)" + bad_int + R"(]
                })",
                "test_irws_scalar_bad.json");
            if (!require_throws<std::invalid_argument>(
                    [&]() { irws->setup(bad_cfg, pm); },
                    "IntegerRouletteWheelSelectionFunction must reject " + bad_int) ||
                !require(irws->generate() == 11,
                         "Failed IntegerRouletteWheelSelectionFunction::setup must preserve 11")) {
                return false;
            }
        }

        auto rrws_ok = load_json_config(R"({
            "classname": "RealRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "SuccessScoringFunction" },
            "score_size": 5,
            "object": [2.5]
        })", "test_rrws_scalar_ok.json");
        auto rrws = adef::make_and_setup_type<adef::RealRouletteWheelSelectionFunction>(rrws_ok, pm);
        rrws->init(make_repos(52u));
        for (const std::string& bad_real : { "\"1.5\"", "true", "null", "{}" }) {
            auto bad_cfg = load_json_config(
                R"({
                    "classname": "RealRouletteWheelSelectionFunction",
                    "scoring_function": { "classname": "SuccessScoringFunction" },
                    "score_size": 5,
                    "object": [)" + bad_real + R"(]
                })",
                "test_rrws_scalar_bad.json");
            if (!require_throws<std::invalid_argument>(
                    [&]() { rrws->setup(bad_cfg, pm); },
                    "RealRouletteWheelSelectionFunction must reject " + bad_real) ||
                !require(rrws->generate() == 2.5,
                         "Failed RealRouletteWheelSelectionFunction::setup must preserve 2.5")) {
                return false;
            }
        }

        adef::RouletteWheelSelectionFunction<bool> brws;
        auto brws_ok = load_json_config(R"({
            "scoring_function": { "classname": "SuccessScoringFunction" },
            "score_size": 5,
            "object": [true]
        })", "test_brws_ok.json");
        auto brws_bad = load_json_config(R"({
            "scoring_function": { "classname": "SuccessScoringFunction" },
            "score_size": 5,
            "object": [1]
        })", "test_brws_bad.json");
        brws.setup(brws_ok, pm);
        brws.init(make_repos(53u));
        if (!require(brws.generate() == true,
                     "RouletteWheelSelectionFunction<bool> must accept JSON true") ||
            !require_throws<std::invalid_argument>(
                [&]() { brws.setup(brws_bad, pm); },
                "RouletteWheelSelectionFunction<bool> must reject integer 1") ||
            !require(brws.generate() == true,
                     "Failed RouletteWheelSelectionFunction<bool>::setup must preserve true")) {
            return false;
        }
    }

    // 8e. Capacity & numeric format validation ("score_size", "object_size", "initial_value"):
    //     reject fractional, negative, out-of-range, and non-numeric values with
    //     std::invalid_argument while preserving prior state and explicit integer 0 behavior.
    {
        auto score_calls = std::make_shared<int>(0);
        pm.register_type("CountingSuccessScoringFunction",
                         std::make_shared<CountingSuccessScoringFunction>(score_calls));

        auto rws_five_cfg = load_json_config(R"({
            "classname": "RealRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "CountingSuccessScoringFunction" },
            "score_size": 5,
            "object": [0.25, 0.75]
        })", "test_rws_cap_five.json");
        auto rws = adef::make_and_setup_type<adef::RealRouletteWheelSelectionFunction>(
            rws_five_cfg, pm);
        rws->init(make_repos(61u));
        if (!require(rws->record({ 0.75 }, make_individual(10.0), make_individual(2.0)),
                     "RouletteWheelSelectionFunction record() with score_size=5 must return true") ||
            !require(*score_calls == 1,
                     "RouletteWheelSelectionFunction with score_size=5 must invoke scoring_function")) {
            return false;
        }
        rws->consolidate();
        if (!require(rws->generate() == 0.75,
                     "RouletteWheelSelectionFunction with score_size=5 must record score for 0.75")) {
            return false;
        }

        auto waf_five_cfg = load_json_config(R"({
            "classname": "WeightedAverageFunction",
            "scoring_function": { "classname": "ImprovedPercentageScoringFunction" },
            "object_size": 5,
            "initial_value": 0.5
        })", "test_waf_cap_five.json");
        auto waf = adef::make_and_setup_type<adef::WeightedAverageFunction>(waf_five_cfg, pm);
        if (!require(waf->record({ 0.25 }, make_individual(10.0), make_individual(5.0)),
                     "WeightedAverageFunction record() with object_size=5 must return true")) {
            return false;
        }
        waf->consolidate();
        if (!require(std::abs(waf->generate() - 0.25) < 1e-12,
                     "WeightedAverageFunction with object_size=5 must update to 0.25")) {
            return false;
        }

        const std::vector<std::string> bad_capacities = {
            "0.5", "0.0", "5.0", "-1", "4294967296", "\"5\"", "true", "null", "[]"
        };
        for (std::size_t i = 0; i < bad_capacities.size(); ++i) {
            auto bad_rws_cfg = load_json_config(
                R"({
                    "classname": "RealRouletteWheelSelectionFunction",
                    "scoring_function": { "classname": "SuccessScoringFunction" },
                    "score_size": )" + bad_capacities[i] + R"(,
                    "object": [0.25, 0.75]
                })",
                "test_rws_cap_bad_" + std::to_string(i) + ".json");
            auto bad_waf_cfg = load_json_config(
                R"({
                    "classname": "WeightedAverageFunction",
                    "scoring_function": { "classname": "ImprovedPercentageScoringFunction" },
                    "object_size": )" + bad_capacities[i] + R"(,
                    "initial_value": 0.5
                })",
                "test_waf_cap_bad_" + std::to_string(i) + ".json");
            if (!require_throws<std::invalid_argument>(
                    [&]() { rws->setup(bad_rws_cfg, pm); },
                    "RouletteWheelSelectionFunction invalid score_size " + bad_capacities[i] +
                        " must throw std::invalid_argument") ||
                !require_throws<std::invalid_argument>(
                    [&]() { waf->setup(bad_waf_cfg, pm); },
                    "WeightedAverageFunction invalid object_size " + bad_capacities[i] +
                        " must throw std::invalid_argument")) {
                return false;
            }
        }

        for (const std::string& bad_init : { "\"0.5\"", "true", "null", "{}" }) {
            auto bad_waf_init = load_json_config(
                R"({
                    "classname": "WeightedAverageFunction",
                    "scoring_function": { "classname": "ImprovedPercentageScoringFunction" },
                    "object_size": 5,
                    "initial_value": )" + bad_init + R"(
                })",
                "test_waf_init_bad.json");
            if (!require_throws<std::invalid_argument>(
                    [&]() { waf->setup(bad_waf_init, pm); },
                    "WeightedAverageFunction invalid initial_value " + bad_init +
                        " must throw std::invalid_argument")) {
                return false;
            }
        }

        // Prior state must remain preserved and usable after failed repeated setup().
        if (!require(rws->generate() == 0.75 && std::abs(waf->generate() - 0.25) < 1e-12,
                     "Failed capacity/initial_value setup must preserve prior consolidated values")) {
            return false;
        }
        if (!require(rws->record({ 0.25 }, make_individual(10.0), make_individual(1.0)) &&
                         *score_calls == 2,
                     "Preserved RouletteWheelSelectionFunction must keep active score_size=5")) {
            return false;
        }
        rws->consolidate();
        waf->record({ 0.9 }, make_individual(10.0), make_individual(1.0));
        waf->consolidate();
        if (!require(rws->generate() == 0.25 && std::abs(waf->generate() - 0.9) < 1e-12,
                     "Preserved functions must continue scoring normally after failed setup()")) {
            return false;
        }

        // Explicit integer capacity 0 remains permitted as a documented no-op.
        *score_calls = 0;
        auto rws_zero_cfg = load_json_config(R"({
            "classname": "RealRouletteWheelSelectionFunction",
            "scoring_function": { "classname": "CountingSuccessScoringFunction" },
            "score_size": 0,
            "object": [0.25, 0.75]
        })", "test_rws_cap_zero.json");
        rws->setup(rws_zero_cfg, pm);
        rws->init(make_repos(62u));
        if (!require(rws->record({ 0.75 }, make_individual(10.0), make_individual(2.0)) &&
                         *score_calls == 0,
                     "Explicit integer score_size=0 must return true without calling scoring_function")) {
            return false;
        }

        auto waf_zero_cfg = load_json_config(R"({
            "classname": "WeightedAverageFunction",
            "scoring_function": { "classname": "ImprovedPercentageScoringFunction" },
            "object_size": 0,
            "initial_value": 0.5
        })", "test_waf_cap_zero.json");
        waf->setup(waf_zero_cfg, pm);
        if (!require(waf->record({ 0.25 }, make_individual(10.0), make_individual(5.0)),
                     "Explicit integer object_size=0 record() must return true")) {
            return false;
        }
        waf->consolidate();
        if (!require(std::abs(waf->generate() - 0.5) < 1e-12,
                     "Explicit integer object_size=0 must preserve initial_value 0.5")) {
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

    if (!test_empty_container_throws(pm)) {
        return 1;
    }
    if (!test_zero_score_uniform_fallback(pm)) {
        return 1;
    }
    if (!test_weighted_proportional_selection(pm)) {
        return 1;
    }
    if (!test_mixed_zero_and_positive_scores(pm)) {
        return 1;
    }
    if (!test_small_weights_and_boundary_safety(pm)) {
        return 1;
    }
    if (!test_all_aliases_and_sansde_control_function(pm)) {
        return 1;
    }
    if (!test_determinism_and_clone_isolation(pm)) {
        return 1;
    }
    if (!test_candidate_and_scoring_function_validation(pm)) {
        return 1;
    }

    std::cout << "All RouletteWheelSelectionFunction unit tests passed." << std::endl;
    return 0;
}
