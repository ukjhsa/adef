#include <algorithm>
#include <cstddef>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include "Repository.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Evolution.h"
#include "Problem.h"
#include "Statistics.h"
#include "Parameters.h"
#include "Initializer.h"
#include "Evaluator.h"
#include "Population.h"
#include "Individual.h"
#include "Reproduction.h"
#include "EnvironmentalSelection.h"
#include "Mutation.h"
#include "Crossover.h"
#include "Repair.h"
#include "Random.h"
#include "cm/BaseControlMechanism.h"

namespace adef {

Repository::ReadOnlyPopulationScope::ReadOnlyPopulationScope(Repository* repos) noexcept :
    owner_(repos != nullptr ? repos->weak_from_this().lock() : nullptr),
    repos_(repos)
{
    if (repos_ != nullptr) {
        ++repos_->read_only_population_scope_depth_;
    }
}

Repository::ReadOnlyPopulationScope::ReadOnlyPopulationScope(
    const std::shared_ptr<Repository>& repos) noexcept :
    owner_(repos),
    repos_(repos.get())
{
    if (repos_ != nullptr) {
        ++repos_->read_only_population_scope_depth_;
    }
}

Repository::ReadOnlyPopulationScope::ReadOnlyPopulationScope(
    ReadOnlyPopulationScope&& other) noexcept :
    owner_(std::move(other.owner_)),
    repos_(other.repos_)
{
    other.repos_ = nullptr;
}

Repository::ReadOnlyPopulationScope::~ReadOnlyPopulationScope() noexcept
{
    if (repos_ != nullptr) {
        repos_->exit_read_only_population_scope();
    }
}

Repository::Repository() :
    algorithm_name_("algorithm"),
    read_only_population_scope_depth_(0),
    population_fitness_summary_(std::nullopt)
{
}

Repository::Repository(Config config) :
    algorithm_name_("algorithm"),
    read_only_population_scope_depth_(0),
    population_fitness_summary_(std::nullopt)
{
    if (!config.evolution) {
        throw std::invalid_argument(
            "Repository requires a non-null Evolution.");
    }
    if (!config.problem) {
        throw std::invalid_argument(
            "Repository requires a non-null Problem.");
    }
    if (!config.population) {
        throw std::invalid_argument(
            "Repository requires a non-null Population.");
    }
    if (!config.reproduction) {
        throw std::invalid_argument(
            "Repository requires a non-null Reproduction.");
    }
    if (!config.environmental_selection) {
        throw std::invalid_argument(
            "Repository requires a non-null EnvironmentalSelection.");
    }
    if (!config.mutation) {
        throw std::invalid_argument(
            "Repository requires a non-null Mutation.");
    }
    if (!config.crossover) {
        throw std::invalid_argument(
            "Repository requires a non-null Crossover.");
    }
    if (!config.repair) {
        throw std::invalid_argument(
            "Repository requires a non-null Repair.");
    }

    auto resolved_statistics = config.statistics
        ? std::move(config.statistics)
        : std::make_shared<Statistics>();
    auto resolved_parameters = config.parameters
        ? std::move(config.parameters)
        : std::make_shared<Parameters>();
    auto resolved_initializer = config.initializer
        ? std::move(config.initializer)
        : std::make_shared<Initializer>();
    auto resolved_evaluator = config.evaluator
        ? std::move(config.evaluator)
        : std::make_shared<Evaluator>();

    algorithm_name_ = std::move(config.algorithm_name);
    evolution_ = std::move(config.evolution);
    problem_ = std::move(config.problem);
    statistics_ = std::move(resolved_statistics);
    parameters_ = std::move(resolved_parameters);
    initializer_ = std::move(resolved_initializer);
    evaluator_ = std::move(resolved_evaluator);
    population_ = std::move(config.population);
    reproduction_ = std::move(config.reproduction);
    environmental_selection_ = std::move(config.environmental_selection);
    mutation_ = std::move(config.mutation);
    crossover_ = std::move(config.crossover);
    repair_ = std::move(config.repair);
}

Repository::Repository(const Repository& rhs) : Prototype(rhs),
    enable_shared_from_this(rhs), algorithm_name_(rhs.algorithm_name_),
    read_only_population_scope_depth_(0),
    population_fitness_summary_(std::nullopt)
{
    if (rhs.random_) { random_ = rhs.random_->clone(); }
    if (rhs.evolution_) { evolution_ = rhs.evolution_->clone(); }
    if (rhs.problem_) { problem_ = rhs.problem_->clone(); }
    if (rhs.statistics_) { statistics_ = rhs.statistics_->clone(); }
    if (rhs.parameters_) { parameters_ = rhs.parameters_->clone(); }

    if (rhs.initializer_) { initializer_ = rhs.initializer_->clone(); }
    if (rhs.evaluator_) { evaluator_ = rhs.evaluator_->clone(); }

    if (rhs.population_) { population_ = rhs.population_->clone(); }
    if (rhs.offspring_) { offspring_ = rhs.offspring_->clone(); }

    if (rhs.reproduction_) { reproduction_ = rhs.reproduction_->clone(); }
    if (rhs.environmental_selection_) {
            environmental_selection_ = rhs.environmental_selection_->clone();
    }
    if (rhs.mutation_) { mutation_ = rhs.mutation_->clone(); }
    if (rhs.crossover_) { crossover_ = rhs.crossover_->clone(); }
    if (rhs.repair_) { repair_ = rhs.repair_->clone(); }
}

void Repository::setup(const Configuration& config, const PrototypeManager& pm)
{
    auto new_algorithm_name = config.get_string_value("algorithm_name");

    auto new_evolution = make_and_setup_type<Evolution>("Evolution", config, pm);
    if (!new_evolution) {
        throw std::invalid_argument(
            "Repository requires a compatible Evolution.");
    }
    auto new_problem = make_and_setup_type<Problem>("Problem", config, pm);
    if (!new_problem) {
        throw std::invalid_argument(
            "Repository requires a compatible Problem.");
    }
    auto new_statistics = make_and_setup_type<Statistics>("Statistics", config, pm);
    if (!new_statistics) {
        throw std::invalid_argument(
            "Repository requires a compatible Statistics.");
    }
    auto new_parameters = make_and_setup_type<Parameters>("Parameters", config, pm);
    if (!new_parameters) {
        throw std::invalid_argument(
            "Repository requires a compatible Parameters.");
    }

    auto new_initializer = make_and_setup_type<Initializer>("Initializer", config, pm);
    if (!new_initializer) {
        throw std::invalid_argument(
            "Repository requires a compatible Initializer.");
    }
    auto new_evaluator = make_and_setup_type<Evaluator>("Evaluator", config, pm);
    if (!new_evaluator) {
        throw std::invalid_argument(
            "Repository requires a compatible Evaluator.");
    }

    auto new_population = make_and_setup_type<Population>("Population", config, pm);
    if (!new_population) {
        throw std::invalid_argument(
            "Repository requires a compatible Population.");
    }
    // offspring is created through population in init()

    auto new_reproduction = make_and_setup_type<Reproduction>(
                                "Reproduction", config, pm);
    if (!new_reproduction) {
        throw std::invalid_argument(
            "Repository requires a compatible Reproduction.");
    }
    auto new_environmental_selection =
        make_and_setup_type<EnvironmentalSelection>(
            "EnvironmentalSelection", config, pm);
    if (!new_environmental_selection) {
        throw std::invalid_argument(
            "Repository requires a compatible EnvironmentalSelection.");
    }
    auto new_mutation = make_and_setup_type<Mutation>("Mutation", config, pm);
    if (!new_mutation) {
        throw std::invalid_argument(
            "Repository requires a compatible Mutation.");
    }
    auto new_crossover = make_and_setup_type<Crossover>("Crossover", config, pm);
    if (!new_crossover) {
        throw std::invalid_argument(
            "Repository requires a compatible Crossover.");
    }
    auto new_repair = make_and_setup_type<Repair>("Repair", config, pm);
    if (!new_repair) {
        throw std::invalid_argument(
            "Repository requires a compatible Repair.");
    }

    algorithm_name_ = std::move(new_algorithm_name);
    evolution_ = std::move(new_evolution);
    problem_ = std::move(new_problem);
    statistics_ = std::move(new_statistics);
    parameters_ = std::move(new_parameters);
    initializer_ = std::move(new_initializer);
    evaluator_ = std::move(new_evaluator);
    population_ = std::move(new_population);
    offspring_.reset();
    reproduction_ = std::move(new_reproduction);
    environmental_selection_ = std::move(new_environmental_selection);
    mutation_ = std::move(new_mutation);
    crossover_ = std::move(new_crossover);
    repair_ = std::move(new_repair);
    population_fitness_summary_.reset();
    control_mechanisms_.clear();
}

void Repository::set_algorithm_name(std::string algorithm_name)
{
    algorithm_name_ = std::move(algorithm_name);
}

void Repository::set_evolution(std::shared_ptr<Evolution> evolution)
{
    if (!evolution) {
        throw std::invalid_argument(
            "Repository requires a non-null Evolution.");
    }
    evolution_ = std::move(evolution);
}

void Repository::set_problem(std::shared_ptr<Problem> problem)
{
    if (!problem) {
        throw std::invalid_argument(
            "Repository requires a non-null Problem.");
    }
    problem_ = std::move(problem);
}

void Repository::set_statistics(std::shared_ptr<Statistics> statistics)
{
    if (!statistics) {
        throw std::invalid_argument(
            "Repository requires a non-null Statistics.");
    }
    statistics_ = std::move(statistics);
}

void Repository::set_parameters(std::shared_ptr<Parameters> parameters)
{
    if (!parameters) {
        throw std::invalid_argument(
            "Repository requires a non-null Parameters.");
    }
    parameters_ = std::move(parameters);
}

void Repository::set_initializer(std::shared_ptr<Initializer> initializer)
{
    if (!initializer) {
        throw std::invalid_argument(
            "Repository requires a non-null Initializer.");
    }
    initializer_ = std::move(initializer);
}

void Repository::set_evaluator(std::shared_ptr<Evaluator> evaluator)
{
    if (!evaluator) {
        throw std::invalid_argument(
            "Repository requires a non-null Evaluator.");
    }
    evaluator_ = std::move(evaluator);
}

void Repository::set_population(std::shared_ptr<Population> population)
{
    if (!population) {
        throw std::invalid_argument(
            "Repository requires a non-null Population.");
    }
    population_ = std::move(population);
    population_fitness_summary_.reset();
}

void Repository::set_reproduction(std::shared_ptr<Reproduction> reproduction)
{
    if (!reproduction) {
        throw std::invalid_argument(
            "Repository requires a non-null Reproduction.");
    }
    reproduction_ = std::move(reproduction);
}

void Repository::set_environmental_selection(
    std::shared_ptr<EnvironmentalSelection> environmental_selection)
{
    if (!environmental_selection) {
        throw std::invalid_argument(
            "Repository requires a non-null EnvironmentalSelection.");
    }
    environmental_selection_ = std::move(environmental_selection);
}

void Repository::set_mutation(std::shared_ptr<Mutation> mutation)
{
    if (!mutation) {
        throw std::invalid_argument(
            "Repository requires a non-null Mutation.");
    }
    mutation_ = std::move(mutation);
}

void Repository::set_crossover(std::shared_ptr<Crossover> crossover)
{
    if (!crossover) {
        throw std::invalid_argument(
            "Repository requires a non-null Crossover.");
    }
    crossover_ = std::move(crossover);
}

void Repository::set_repair(std::shared_ptr<Repair> repair)
{
    if (!repair) {
        throw std::invalid_argument(
            "Repository requires a non-null Repair.");
    }
    repair_ = std::move(repair);
}

void Repository::init(std::shared_ptr<Random> random)
{
    if (!random) {
        throw std::invalid_argument(
            "Repository::init() requires a non-null Random.");
    }
    auto self = weak_from_this().lock();
    if (!self) {
        throw std::logic_error(
            "Repository::init() requires Repository to be managed by std::shared_ptr.");
    }
    if (!evolution_) {
        throw std::logic_error(
            "Repository::init() requires a non-null Evolution.");
    }
    if (!problem_) {
        throw std::logic_error(
            "Repository::init() requires a non-null Problem.");
    }
    if (!statistics_) {
        throw std::logic_error(
            "Repository::init() requires a non-null Statistics.");
    }
    if (!parameters_) {
        throw std::logic_error(
            "Repository::init() requires a non-null Parameters.");
    }
    if (!initializer_) {
        throw std::logic_error(
            "Repository::init() requires a non-null Initializer.");
    }
    if (!evaluator_) {
        throw std::logic_error(
            "Repository::init() requires a non-null Evaluator.");
    }
    if (!population_) {
        throw std::logic_error(
            "Repository::init() requires a non-null Population.");
    }
    if (!reproduction_) {
        throw std::logic_error(
            "Repository::init() requires a non-null Reproduction.");
    }
    if (!environmental_selection_) {
        throw std::logic_error(
            "Repository::init() requires a non-null EnvironmentalSelection.");
    }
    if (!mutation_) {
        throw std::logic_error(
            "Repository::init() requires a non-null Mutation.");
    }
    if (!crossover_) {
        throw std::logic_error(
            "Repository::init() requires a non-null Crossover.");
    }
    if (!repair_) {
        throw std::logic_error(
            "Repository::init() requires a non-null Repair.");
    }

    population_fitness_summary_.reset();
    control_mechanisms_.clear();
    random_ = std::move(random);

    evolution_->init(self);
    problem_->init(self);
    statistics_->init(self);
    parameters_->init(self);

    initializer_->init(self);
    evaluator_->init(self);

    population_->init(self);
    offspring_ = population_->empty_clone();

    reproduction_->init(self);
    environmental_selection_->init(self);
    mutation_->init(self);
    crossover_->init(self);
    repair_->init(self);
}

Repository::ReadOnlyPopulationScope Repository::enter_read_only_population_scope() noexcept
{
    return ReadOnlyPopulationScope(this);
}

void Repository::exit_read_only_population_scope() noexcept
{
    if (read_only_population_scope_depth_ > 0) {
        --read_only_population_scope_depth_;
        if (read_only_population_scope_depth_ == 0) {
            population_fitness_summary_.reset();
        }
    }
}

PopulationFitnessSummary Repository::population_fitness_summary() const
{
    if (read_only_population_scope_depth_ > 0) {
        if (!population_fitness_summary_.has_value()) {
            population_fitness_summary_ = compute_population_fitness_summary();
        }
        return *population_fitness_summary_;
    }
    return compute_population_fitness_summary();
}

PopulationFitnessSummary Repository::compute_population_fitness_summary() const
{
    if (!population_) {
        throw std::logic_error("Repository population is null");
    }

    PopulationFitnessSummary summary;
    const auto pop_size = population_->population_size();
    summary.count = pop_size;
    if (pop_size == 0) {
        return summary;
    }

    const double first = population_->at(0)->fitness();
    double sum = 0.0;
    sum += first;
    double min_val = first;
    double max_val = first;

    for (std::size_t idx = 1; idx < pop_size; ++idx) {
        const double current = population_->at(idx)->fitness();
        sum += current;
        if (min_val > current) {
            min_val = current;
        }
        if (max_val < current) {
            max_val = current;
        }
    }

    summary.min = min_val;
    summary.max = max_val;
    summary.average = sum / static_cast<double>(pop_size);
    return summary;
}

void Repository::register_control_mechanism(
    std::shared_ptr<BaseControlMechanism> mechanism)
{
    if (!mechanism) {
        return;
    }
    if (std::find(control_mechanisms_.begin(),
                  control_mechanisms_.end(),
                  mechanism) == control_mechanisms_.end()) {
        control_mechanisms_.push_back(std::move(mechanism));
    }
}

void Repository::consolidate_control_mechanisms()
{
    auto self = weak_from_this().lock();
    if (!self) {
        throw std::logic_error(
            "Repository::consolidate_control_mechanisms() requires Repository "
            "to be managed by std::shared_ptr.");
    }

    auto scope = enter_read_only_population_scope();
    const auto mechanisms = control_mechanisms_;
    for (const auto& mechanism : mechanisms) {
        if (mechanism) {
            mechanism->consolidate(self);
        }
    }
}

}
