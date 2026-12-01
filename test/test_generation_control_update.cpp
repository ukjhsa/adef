#include <cstdio>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include "Configuration.h"
#include "Parameters.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "cm/cf/func/Function.h"
#include "cm/cf/func/LearningPeriodFunction.h"
#include "cm/cf/func/VariableFunction.h"
#include "cm/cu/GenerationControlUpdate.h"

namespace {

class CountingRealFunction : public adef::RealFunction
{
public:
    void setup(const adef::Configuration&, const adef::PrototypeManager&) override
    {
    }

    double generate() override
    {
        return static_cast<double>(consolidate_count_);
    }

    void consolidate() override
    {
        ++consolidate_count_;
    }

    unsigned int number_of_parameters() const override
    {
        return 0;
    }

private:
    int consolidate_count_ = 0;

    std::shared_ptr<adef::Prototype> clone_impl() const override
    {
        return std::make_shared<CountingRealFunction>(*this);
    }
};

class TestRepository : public adef::Repository
{
public:
    TestRepository()
    {
        parameters_ = std::make_shared<adef::Parameters>();
    }
};

bool require(bool condition, const std::string& message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << std::endl;
        return false;
    }
    return true;
}

std::shared_ptr<adef::RealLearningPeriodFunction> make_learning_period_function(
    unsigned int learning_period,
    const std::string& config_filename,
    const adef::PrototypeManager& pm)
{
    {
        std::ofstream ofs(config_filename);
        ofs << "{\n"
            << "  \"object\": { \"classname\": \"CountingRealFunction\" },\n"
            << "  \"learning_period\": " << learning_period << "\n"
            << "}\n";
    }

    adef::Configuration config;
    const bool loaded = config.load_config(config_filename);
    std::remove(config_filename.c_str());
    if (!loaded) {
        throw std::runtime_error("Failed to load test configuration: " + config_filename);
    }

    auto lpf = std::make_shared<adef::RealLearningPeriodFunction>();
    lpf->setup(config, pm);
    return lpf;
}

} // namespace

int main()
{
    adef::PrototypeManager pm;
    pm.register_type("IntegerVariableFunction", std::make_shared<adef::IntegerVariableFunction>());
    pm.register_type("CountingRealFunction", std::make_shared<CountingRealFunction>());

    auto repos = std::make_shared<TestRepository>();
    adef::GenerationControlUpdate updater;

    // 1. Normal unsigned int generation recorded into LearningPeriodFunction (period = 3)
    //    With post-selection consolidation on 1-indexed completed generations,
    //    fixed-period updates trigger naturally at G = LP, 2*LP, ... (3, 6, ...),
    //    and pre-reproduction prepare() never triggers consolidation.
    auto lpf = make_learning_period_function(3, "test_lpf_period3.json", pm);
    for (unsigned int gen = 1; gen <= 8; ++gen) {
        lpf->prepare();
        const double expected_before = static_cast<double>((gen - 1) / 3);
        if (!require(lpf->generate() == expected_before,
                     "Expected pre-reproduction count " + std::to_string(expected_before) +
                     " at generation " + std::to_string(gen) +
                     ", got " + std::to_string(lpf->generate()))) {
            return 1;
        }

        repos->parameters()->store("generation", gen);
        updater.update(repos, nullptr, lpf);
        lpf->consolidate();

        const double expected_after = static_cast<double>(gen / 3);
        if (!require(lpf->generate() == expected_after,
                     "Expected post-selection consolidation count " + std::to_string(expected_after) +
                     " after completed generation " + std::to_string(gen) +
                     ", got " + std::to_string(lpf->generate()))) {
            return 1;
        }
    }

    // 1b. learning_period == 1 never triggers during pre-reproduction prepare() at gen == 1,
    //     and triggers after each completed generation G = 1, 2, 3, 4.
    auto lpf_one = make_learning_period_function(1, "test_lpf_period1.json", pm);
    for (unsigned int gen = 1; gen <= 4; ++gen) {
        lpf_one->prepare();
        const double expected_before = static_cast<double>(gen - 1);
        if (!require(lpf_one->generate() == expected_before,
                     "Expected LP=1 pre-reproduction count " + std::to_string(expected_before) +
                     " at generation " + std::to_string(gen) +
                     ", got " + std::to_string(lpf_one->generate()))) {
            return 1;
        }

        repos->parameters()->store("generation", gen);
        updater.update(repos, nullptr, lpf_one);
        lpf_one->consolidate();

        const double expected_after = static_cast<double>(gen);
        if (!require(lpf_one->generate() == expected_after,
                     "Expected LP=1 post-selection count " + std::to_string(expected_after) +
                     " after completed generation " + std::to_string(gen) +
                     ", got " + std::to_string(lpf_one->generate()))) {
            return 1;
        }
    }

    // 1c. generation == 0 should not trigger LearningPeriodFunction consolidation
    auto lpf_gen0 = make_learning_period_function(1, "test_lpf_gen0.json", pm);
    repos->parameters()->store("generation", 0u);
    updater.update(repos, nullptr, lpf_gen0);
    lpf_gen0->consolidate();
    if (!require(lpf_gen0->generate() == 0.0,
                 "Expected 0 consolidations when generation == 0")) {
        return 1;
    }

    // 2. Overflow protection when unsigned int exceeds INT_MAX
    bool threw_overflow = false;
    try {
        const unsigned int huge_gen =
            static_cast<unsigned int>(std::numeric_limits<int>::max()) + 1u;
        repos->parameters()->store("generation", huge_gen);
        updater.update(repos, nullptr, lpf);
    }
    catch (const std::overflow_error&) {
        threw_overflow = true;
    }
    if (!require(threw_overflow, "Expected std::overflow_error for generation > INT_MAX")) {
        return 1;
    }

    // 3. learning_period == 0 should safely skip consolidation without dividing by zero
    auto lpf_zero = make_learning_period_function(0, "test_lpf_period0.json", pm);
    repos->parameters()->store("generation", 2u);
    updater.update(repos, nullptr, lpf_zero);
    lpf_zero->consolidate();
    if (!require(lpf_zero->generate() == 0.0,
                 "Expected 0 consolidations when learning_period == 0")) {
        return 1;
    }

    // 4. Negative generation should not trigger LearningPeriodFunction consolidation
    auto lpf_neg = make_learning_period_function(3, "test_lpf_neg.json", pm);
    lpf_neg->record({ -3 }, "generation");
    lpf_neg->consolidate();
    if (!require(lpf_neg->generate() == 0.0,
                 "Expected 0 consolidations when generation < 0")) {
        return 1;
    }

    // 5. Same-generation repeated consolidate() calls trigger inner object->consolidate() only once
    auto lpf_dedup = make_learning_period_function(3, "test_lpf_dedup.json", pm);
    repos->parameters()->store("generation", 3u);
    for (int repeat = 0; repeat < 5; ++repeat) {
        updater.update(repos, nullptr, lpf_dedup);
        lpf_dedup->consolidate();
    }
    if (!require(lpf_dedup->generate() == 1.0,
                 "Expected repeated LearningPeriodFunction::consolidate() in gen=3 to trigger inner consolidate only once")) {
        return 1;
    }

    // Subsequent learning period generation (gen = 6) triggers once again
    repos->parameters()->store("generation", 6u);
    for (int repeat = 0; repeat < 4; ++repeat) {
        updater.update(repos, nullptr, lpf_dedup);
        lpf_dedup->consolidate();
    }
    if (!require(lpf_dedup->generate() == 2.0,
                 "Expected repeated LearningPeriodFunction::consolidate() in gen=6 to trigger inner consolidate once more")) {
        return 1;
    }

    // 6. clone() and init() reset last_updated_generation_ so new runs are not blocked
    auto lpf_cloned = lpf_dedup->clone();
    repos->parameters()->store("generation", 6u);
    updater.update(repos, nullptr, lpf_cloned);
    lpf_cloned->consolidate();
    if (!require(lpf_cloned->generate() == 3.0,
                 "Expected cloned LearningPeriodFunction to reset last_updated_generation_")) {
        return 1;
    }

    lpf_dedup->init(repos);
    repos->parameters()->store("generation", 6u);
    updater.update(repos, nullptr, lpf_dedup);
    lpf_dedup->consolidate();
    if (!require(lpf_dedup->generate() == 3.0,
                 "Expected LearningPeriodFunction::init() to reset last_updated_generation_")) {
        return 1;
    }

    std::cout << "All GenerationControlUpdate & LearningPeriodFunction tests passed." << std::endl;
    return 0;
}
