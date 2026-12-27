#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include "Experiment.h"
#include "Random.h"
#include "ExperimentalStatistics.h"
#include "Repository.h"
#include "Problem.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Evolution.h"

namespace adef {

Experiment::Experiment() : name_("experiment"), number_of_runs_(0)
{
}

Experiment::Experiment(Config config) :
    name_("experiment"),
    number_of_runs_(0)
{
    if (!config.repository) {
        throw std::invalid_argument(
            "Experiment requires a non-null Repository.");
    }

    auto resolved_random = std::move(config.random);
    if (!resolved_random) {
        resolved_random = std::make_shared<Random>();
        resolved_random->auto_seed();
    }

    auto resolved_statistics = config.statistics
        ? std::move(config.statistics)
        : std::make_shared<ExperimentalStatistics>();

    number_of_runs_ = config.number_of_runs;
    random_ = std::move(resolved_random);
    statistics_ = std::move(resolved_statistics);
    repository_ = std::move(config.repository);
    explicit_name_ = std::move(config.name);
    sync_cached_name();
}

Experiment::Experiment(const Experiment& rhs) :
    Prototype(rhs),
    name_(rhs.name_),
    number_of_runs_(rhs.number_of_runs_),
    run_seeds_(rhs.run_seeds_),
    explicit_name_(rhs.explicit_name_)
{
    if (rhs.random_) { random_ = rhs.random_->clone(); }
    if (rhs.statistics_) { statistics_ = rhs.statistics_->clone(); }
    if (rhs.repository_) { repository_ = rhs.repository_->clone(); }
}

void Experiment::setup(const Configuration& config, const PrototypeManager& pm)
{
    const auto new_number_of_runs = config.get_uint_value("number_of_runs");

    std::shared_ptr<Random> new_random;
    auto random_config = config.get_config("Random");
    if (random_config.is_null()) {
        try {
            new_random = pm.make_type<Random>("Random");
        }
        catch (const std::logic_error&) {
            new_random = std::make_shared<Random>();
        }
        if (!new_random) {
            new_random = std::make_shared<Random>();
        }
        new_random->auto_seed();
    }
    else {
        new_random = make_and_setup_type<Random>(random_config, pm);
        if (!new_random) {
            throw std::invalid_argument(
                "Configured \"Random\" object must derive from Random.");
        }
    }

    auto new_statistics = make_and_setup_type<ExperimentalStatistics>(
                                "ExperimentalStatistics", config, pm);
    if (!new_statistics) {
        throw std::invalid_argument(
            "Configured \"ExperimentalStatistics\" object must derive from ExperimentalStatistics.");
    }
    auto new_repository = make_and_setup_type<Repository>("Repository", config, pm);
    if (!new_repository) {
        throw std::invalid_argument(
            "Configured \"Repository\" object must derive from Repository.");
    }

    number_of_runs_ = new_number_of_runs;
    random_ = std::move(new_random);
    statistics_ = std::move(new_statistics);
    repository_ = std::move(new_repository);
    run_seeds_.clear();
    explicit_name_.reset();
    sync_cached_name();
}

void Experiment::set_number_of_runs(unsigned int number_of_runs)
{
    number_of_runs_ = number_of_runs;
}

void Experiment::set_random(std::shared_ptr<Random> random)
{
    if (!random) {
        throw std::invalid_argument(
            "Experiment requires a non-null Random.");
    }
    random_ = std::move(random);
}

void Experiment::set_statistics(
    std::shared_ptr<ExperimentalStatistics> statistics)
{
    if (!statistics) {
        throw std::invalid_argument(
            "Experiment requires a non-null ExperimentalStatistics.");
    }
    statistics_ = std::move(statistics);
}

void Experiment::set_repository(std::shared_ptr<Repository> repository)
{
    if (!repository) {
        throw std::invalid_argument(
            "Experiment requires a non-null Repository.");
    }
    repository_ = std::move(repository);
    sync_cached_name();
}

void Experiment::set_name(std::string name)
{
    explicit_name_ = std::move(name);
    sync_cached_name();
}

void Experiment::clear_name()
{
    explicit_name_.reset();
    sync_cached_name();
}

std::string Experiment::name() const
{
    if (explicit_name_.has_value()) {
        return *explicit_name_;
    }
    if (repository_ && repository_->problem()) {
        return repository_->algorithm_name() + "_" +
               repository_->problem()->name();
    }
    return name_;
}

void Experiment::sync_cached_name()
{
    if (explicit_name_.has_value()) {
        name_ = *explicit_name_;
    }
    else if (repository_ && repository_->problem()) {
        name_ = repository_->algorithm_name() + "_" +
                repository_->problem()->name();
    }
    else {
        name_ = "experiment";
    }
}

void Experiment::run()
{
    if (!random_) {
        throw std::logic_error("Experiment random generator is not initialized.");
    }
    if (!statistics_) {
        throw std::logic_error("Experiment statistics is not initialized.");
    }
    if (!repository_) {
        throw std::logic_error("Experiment repository is not initialized.");
    }

    const std::string output_prefix = name();

    run_seeds_.clear();
    run_seeds_.reserve(number_of_runs_);

    for (decltype(number_of_runs_) times = 0; times < number_of_runs_; ++times) {
        // clone a Repository for each run
        auto repos = repository_->clone();
        // derive an independent, deterministic per-run Random instance
        auto run_random = random_->derive(times);
        const auto run_seed = run_random->seed();
        // initialize all evolutionary states
        repos->init(run_random);
        run_seeds_.push_back(run_seed);

        // evolve the evolution
        repos->evolution()->evolve(repos);

        std::stringstream ss;
        ss << output_prefix << "_run" << times + 1;
        statistics_->output_statistics_on_run(repos, ss.str());

        statistics_->take_statistics(repos);
    }
    statistics_->output_statistics(output_prefix + ".csv");
}

} // namespace adef
