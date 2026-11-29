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
        return static_cast<double>(update_count_);
    }

    void update() override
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
    //    With 1-indexed generations, fixed-period updates trigger at G = LP + 1, 2*LP + 1, ... (4, 7, ...)
    auto lpf = make_learning_period_function(3, "test_lpf_period3.json", pm);
    for (unsigned int gen = 1; gen <= 8; ++gen) {
        repos->parameters()->store("generation", gen);
        updater.update(repos, nullptr, lpf);
        lpf->update();

        const double expected_updates = static_cast<double>((gen - 1) / 3);
        if (!require(lpf->generate() == expected_updates,
                     "Expected update count " + std::to_string(expected_updates) +
                     " at generation " + std::to_string(gen) +
                     ", got " + std::to_string(lpf->generate()))) {
            return 1;
        }
    }

    // 1b. learning_period == 1 must NEVER trigger at gen == 1 (before any selection has occurred),
    //     and must trigger at gen == 2, 3, 4, ...
    auto lpf_one = make_learning_period_function(1, "test_lpf_period1.json", pm);
    for (unsigned int gen = 1; gen <= 4; ++gen) {
        repos->parameters()->store("generation", gen);
        updater.update(repos, nullptr, lpf_one);
        lpf_one->update();

        const double expected_updates = static_cast<double>(gen - 1);
        if (!require(lpf_one->generate() == expected_updates,
                     "Expected LP=1 update count " + std::to_string(expected_updates) +
                     " at generation " + std::to_string(gen) +
                     ", got " + std::to_string(lpf_one->generate()))) {
            return 1;
        }
    }

    // 1c. generation == 0 should not trigger LearningPeriodFunction update
    auto lpf_gen0 = make_learning_period_function(1, "test_lpf_gen0.json", pm);
    repos->parameters()->store("generation", 0u);
    updater.update(repos, nullptr, lpf_gen0);
    lpf_gen0->update();
    if (!require(lpf_gen0->generate() == 0.0,
                 "Expected 0 updates when generation == 0")) {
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

    // 3. learning_period == 0 should safely skip updates without dividing by zero
    auto lpf_zero = make_learning_period_function(0, "test_lpf_period0.json", pm);
    repos->parameters()->store("generation", 2u);
    updater.update(repos, nullptr, lpf_zero);
    lpf_zero->update();
    if (!require(lpf_zero->generate() == 0.0,
                 "Expected 0 updates when learning_period == 0")) {
        return 1;
    }

    // 4. Negative generation should not trigger LearningPeriodFunction update
    auto lpf_neg = make_learning_period_function(3, "test_lpf_neg.json", pm);
    lpf_neg->record({ -2 }, "generation");
    lpf_neg->update();
    if (!require(lpf_neg->generate() == 0.0,
                 "Expected 0 updates when generation < 0")) {
        return 1;
    }

    // 5. Same-generation repeated update() calls trigger inner object->update() only once
    auto lpf_dedup = make_learning_period_function(3, "test_lpf_dedup.json", pm);
    repos->parameters()->store("generation", 4u);
    for (int repeat = 0; repeat < 5; ++repeat) {
        updater.update(repos, nullptr, lpf_dedup);
        lpf_dedup->update();
    }
    if (!require(lpf_dedup->generate() == 1.0,
                 "Expected repeated LearningPeriodFunction::update() in gen=4 to trigger inner update only once")) {
        return 1;
    }

    // Subsequent learning period generation (gen = 7) triggers once again
    repos->parameters()->store("generation", 7u);
    for (int repeat = 0; repeat < 4; ++repeat) {
        updater.update(repos, nullptr, lpf_dedup);
        lpf_dedup->update();
    }
    if (!require(lpf_dedup->generate() == 2.0,
                 "Expected repeated LearningPeriodFunction::update() in gen=7 to trigger inner update once more")) {
        return 1;
    }

    // 6. clone() and init() reset last_updated_generation_ so new runs are not blocked
    auto lpf_cloned = lpf_dedup->clone();
    repos->parameters()->store("generation", 7u);
    updater.update(repos, nullptr, lpf_cloned);
    lpf_cloned->update();
    if (!require(lpf_cloned->generate() == 3.0,
                 "Expected cloned LearningPeriodFunction to reset last_updated_generation_")) {
        return 1;
    }

    lpf_dedup->init(repos);
    repos->parameters()->store("generation", 7u);
    updater.update(repos, nullptr, lpf_dedup);
    lpf_dedup->update();
    if (!require(lpf_dedup->generate() == 3.0,
                 "Expected LearningPeriodFunction::init() to reset last_updated_generation_")) {
        return 1;
    }

    std::cout << "All GenerationControlUpdate & LearningPeriodFunction tests passed." << std::endl;
    return 0;
}
