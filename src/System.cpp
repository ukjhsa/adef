#include <cstddef>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include "System.h"
#include "SystemStatistics.h"
#include "Experiment.h"
#include "Repository.h"
#include "Problem.h"
#include "Configuration.h"
#include "PrototypeManager.h"

namespace adef {

namespace {

constexpr const char* kDefaultSystemName = "system";

void validate_non_null_experiments(
    const std::vector<std::shared_ptr<Experiment>>& experiments)
{
    for (const auto& experiment : experiments) {
        if (!experiment) {
            throw std::invalid_argument(
                "System does not allow null Experiment entries.");
        }
    }
}

void validate_system_statistics_order(
    const std::shared_ptr<SystemStatistics>& statistics,
    const std::vector<std::shared_ptr<Experiment>>& experiments)
{
    if (!statistics) {
        return;
    }
    std::vector<std::string> problem_names;
    std::vector<std::string> algorithm_names;
    problem_names.reserve(experiments.size());
    algorithm_names.reserve(experiments.size());
    for (const auto& experiment : experiments) {
        if (experiment && experiment->repository() &&
            experiment->repository()->problem()) {
            problem_names.push_back(experiment->repository()->problem()->name());
            algorithm_names.push_back(experiment->repository()->algorithm_name());
        }
    }
    statistics->validate_order(problem_names, algorithm_names);
}

std::vector<std::shared_ptr<Experiment>> parse_experiments_from_config(
    const Configuration& config,
    const PrototypeManager& pm)
{
    auto experiments_config = config.get_config("Experiment");
    const auto experiment_count = experiments_config.get_array_size();
    std::vector<std::shared_ptr<Experiment>> parsed_experiments;
    parsed_experiments.reserve(experiment_count);
    for (unsigned int index = 0; index < experiment_count; ++index) {
        auto experiment_config = experiments_config.get_config(index);
        auto experiment = make_and_setup_type<Experiment>(experiment_config, pm);
        if (!experiment) {
            throw std::invalid_argument(
                "Configured \"Experiment\" object must derive from Experiment.");
        }
        parsed_experiments.push_back(std::move(experiment));
    }
    return parsed_experiments;
}

}

System::System() : name_(kDefaultSystemName)
{
}

System::System(Config config) : name_(kDefaultSystemName)
{
    validate_non_null_experiments(config.experiments);

    auto resolved_statistics = config.statistics
        ? std::move(config.statistics)
        : std::make_shared<SystemStatistics>();

    validate_system_statistics_order(resolved_statistics, config.experiments);

    name_ = std::move(config.name);
    statistics_ = std::move(resolved_statistics);
    experiments_ = std::move(config.experiments);
}

System::System(const System& rhs) :
    Prototype(rhs),
    name_(rhs.name_)
{
    if (rhs.statistics_) { statistics_ = rhs.statistics_->clone(); }

    experiments_.resize(rhs.experiments_.size());
    for (std::size_t index = 0; index < rhs.experiments_.size(); ++index) {
        if (rhs.experiments_[index]) {
            experiments_[index] = rhs.experiments_[index]->clone();
        }
    }
}

void System::setup(const Configuration& config, const PrototypeManager& pm)
{
    auto new_name = config.get_string_value("name");
    auto new_statistics = make_and_setup_type<SystemStatistics>(
                                "SystemStatistics", config, pm);
    if (!new_statistics) {
        throw std::invalid_argument(
            "Configured \"SystemStatistics\" object must derive from SystemStatistics.");
    }

    auto new_experiments = parse_experiments_from_config(config, pm);
    validate_system_statistics_order(new_statistics, new_experiments);

    name_ = std::move(new_name);
    statistics_ = std::move(new_statistics);
    experiments_ = std::move(new_experiments);
}

void System::set_name(std::string name)
{
    name_ = std::move(name);
}

void System::set_statistics(std::shared_ptr<SystemStatistics> statistics)
{
    if (!statistics) {
        throw std::invalid_argument(
            "System requires a non-null SystemStatistics.");
    }
    validate_system_statistics_order(statistics, experiments_);
    statistics_ = std::move(statistics);
}

void System::set_experiments(
    std::vector<std::shared_ptr<Experiment>> experiments)
{
    validate_non_null_experiments(experiments);
    validate_system_statistics_order(statistics_, experiments);
    experiments_ = std::move(experiments);
}

void System::add_experiment(std::shared_ptr<Experiment> experiment)
{
    if (!experiment) {
        throw std::invalid_argument(
            "System does not allow null Experiment entries.");
    }
    if (statistics_) {
        std::vector<std::shared_ptr<Experiment>> candidate = experiments_;
        candidate.push_back(experiment);
        validate_system_statistics_order(statistics_, candidate);
    }
    experiments_.push_back(std::move(experiment));
}

void System::run()
{
    if (!statistics_) {
        throw std::logic_error("System statistics is not initialized.");
    }
    for (const auto& experiment : experiments_) {
        if (!experiment) {
            throw std::logic_error("System contains a null Experiment.");
        }
    }
    validate_system_statistics_order(statistics_, experiments_);
    for (auto& experiment : experiments_) {
        experiment->run();
        statistics_->take_statistics(experiment);
    }
    statistics_->output_statistics(name_);
}

}
