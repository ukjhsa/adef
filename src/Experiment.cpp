#include <cstdint>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include "Experiment.h"
#include "Random.h"
#include "ExperimentalStatistics.h"
#include "Repository.h"
#include "Problem.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Evolution.h"

namespace adef {

namespace {

constexpr const char* kDefaultExperimentName = "experiment";

std::shared_ptr<Random> resolve_random_from_config(const Configuration& config,
                                                   const PrototypeManager& pm)
{
    auto random_config = config.get_config("Random");
    if (random_config.is_null()) {
        std::shared_ptr<Random> random;
        try {
            random = pm.make_type<Random>("Random");
        }
        catch (const std::logic_error&) {
            random = std::make_shared<Random>();
        }
        if (!random) {
            random = std::make_shared<Random>();
        }
        random->auto_seed();
        return random;
    }

    auto random = make_and_setup_type<Random>(random_config, pm);
    if (!random) {
        throw std::invalid_argument(
            "Configured \"Random\" object must derive from Random.");
    }
    return random;
}

std::optional<std::string> derive_repository_name(
    const std::shared_ptr<const Repository>& repository)
{
    if (repository && repository->problem()) {
        return repository->algorithm_name() + "_" +
               repository->problem()->name();
    }
    return std::nullopt;
}

std::string format_run_output_prefix(const std::string& output_prefix,
                                     unsigned int run_index)
{
    std::ostringstream stream;
    stream << output_prefix << "_run" << run_index + 1;
    return stream.str();
}

void execute_single_run(
    const std::shared_ptr<Repository>& repository_prototype,
    const std::shared_ptr<Random>& master_random,
    const std::shared_ptr<ExperimentalStatistics>& statistics,
    const std::string& output_prefix,
    unsigned int run_index,
    std::vector<std::uint32_t>& run_seeds)
{
    auto run_repository = repository_prototype->clone();
    auto run_random = master_random->derive(run_index);
    const auto run_seed = run_random->seed();
    run_repository->init(run_random);
    run_seeds.push_back(run_seed);

    run_repository->evolution()->evolve(run_repository);

    statistics->output_statistics_on_run(
        run_repository, format_run_output_prefix(output_prefix, run_index));
    statistics->take_statistics(run_repository);
}

}

Experiment::Experiment() : name_(kDefaultExperimentName), number_of_runs_(0)
{
}

Experiment::Experiment(Config config) :
    name_(kDefaultExperimentName),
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
    auto new_random = resolve_random_from_config(config, pm);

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
    if (auto derived = derive_repository_name(repository_)) {
        return *derived;
    }
    return name_;
}

void Experiment::sync_cached_name()
{
    if (explicit_name_.has_value()) {
        name_ = *explicit_name_;
    }
    else if (auto derived = derive_repository_name(repository_)) {
        name_ = std::move(*derived);
    }
    else {
        name_ = kDefaultExperimentName;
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

    for (unsigned int run_index = 0; run_index < number_of_runs_; ++run_index) {
        execute_single_run(repository_,
                           random_,
                           statistics_,
                           output_prefix,
                           run_index,
                           run_seeds_);
    }
    statistics_->output_statistics(output_prefix + ".csv");
}

}
