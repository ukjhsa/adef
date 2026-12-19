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
    for (const auto& exp : experiments) {
        if (exp && exp->repository() && exp->repository()->problem()) {
            problem_names.push_back(exp->repository()->problem()->name());
            algorithm_names.push_back(exp->repository()->algorithm_name());
        }
    }
    statistics->validate_order(problem_names, algorithm_names);
}

} // namespace

System::System() : name_("system")
{
}

System::System(const System& rhs) :
    name_(rhs.name_)
{
    if (rhs.statistics_) { statistics_ = rhs.statistics_->clone(); }

    experiments_.resize(rhs.experiments_.size());
    for (std::size_t idx = 0; idx < rhs.experiments_.size(); ++idx) {

                experiments_[idx] = rhs.experiments_[idx]->clone();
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

    auto exps_config = config.get_config("Experiment");
    auto exp_size = exps_config.get_array_size();
    std::vector<std::shared_ptr<Experiment>> new_experiments;
    new_experiments.reserve(exp_size);
    for (decltype(exp_size) idx = 0; idx < exp_size; ++idx) {
        auto exp_config = exps_config.get_config(idx);
        auto exp = make_and_setup_type<Experiment>(exp_config, pm);
        if (!exp) {
            throw std::invalid_argument(
                "Configured \"Experiment\" object must derive from Experiment.");
        }
        new_experiments.push_back(exp);
    }

    validate_system_statistics_order(new_statistics, new_experiments);

    name_ = std::move(new_name);
    statistics_ = std::move(new_statistics);
    experiments_ = std::move(new_experiments);
}

void System::run()
{
    validate_system_statistics_order(statistics_, experiments_);
    for (auto&& exp : experiments_) {
        exp->run();

        statistics_->take_statistics(exp);
    }
    statistics_->output_statistics(name_);
}

}
