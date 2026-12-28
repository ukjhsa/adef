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

namespace {

constexpr const char* kDefaultAlgorithmName = "algorithm";

template<typename ExceptionType, typename Ptr>
void require_non_null(const Ptr& component, const char* message)
{
    if (!component) {
        throw ExceptionType(message);
    }
}

template<typename Component>
std::shared_ptr<Component> make_required_component(
    const char* key,
    const Configuration& config,
    const PrototypeManager& pm,
    const char* error_message)
{
    auto component = make_and_setup_type<Component>(key, config, pm);
    require_non_null<std::invalid_argument>(component, error_message);
    return component;
}

template<typename Component>
std::shared_ptr<Component> resolve_or_make_default(
    std::shared_ptr<Component> component)
{
    return component ? std::move(component) : std::make_shared<Component>();
}

template<typename Ptr>
Ptr clone_if_present(const Ptr& component)
{
    return component ? component->clone() : nullptr;
}

}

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
    algorithm_name_(kDefaultAlgorithmName),
    read_only_population_scope_depth_(0),
    population_fitness_summary_(std::nullopt)
{
}

Repository::Repository(Config config) :
    algorithm_name_(kDefaultAlgorithmName),
    read_only_population_scope_depth_(0),
    population_fitness_summary_(std::nullopt)
{
    require_non_null<std::invalid_argument>(
        config.evolution, "Repository requires a non-null Evolution.");
    require_non_null<std::invalid_argument>(
        config.problem, "Repository requires a non-null Problem.");
    require_non_null<std::invalid_argument>(
        config.population, "Repository requires a non-null Population.");
    require_non_null<std::invalid_argument>(
        config.reproduction, "Repository requires a non-null Reproduction.");
    require_non_null<std::invalid_argument>(
        config.environmental_selection,
        "Repository requires a non-null EnvironmentalSelection.");
    require_non_null<std::invalid_argument>(
        config.mutation, "Repository requires a non-null Mutation.");
    require_non_null<std::invalid_argument>(
        config.crossover, "Repository requires a non-null Crossover.");
    require_non_null<std::invalid_argument>(
        config.repair, "Repository requires a non-null Repair.");

    auto resolved_statistics = resolve_or_make_default(std::move(config.statistics));
    auto resolved_parameters = resolve_or_make_default(std::move(config.parameters));
    auto resolved_initializer = resolve_or_make_default(std::move(config.initializer));
    auto resolved_evaluator = resolve_or_make_default(std::move(config.evaluator));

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

Repository::Repository(const Repository& rhs) :
    Prototype(rhs),
    enable_shared_from_this(rhs),
    algorithm_name_(rhs.algorithm_name_),
    read_only_population_scope_depth_(0),
    population_fitness_summary_(std::nullopt)
{
    random_ = clone_if_present(rhs.random_);
    evolution_ = clone_if_present(rhs.evolution_);
    problem_ = clone_if_present(rhs.problem_);
    statistics_ = clone_if_present(rhs.statistics_);
    parameters_ = clone_if_present(rhs.parameters_);

    initializer_ = clone_if_present(rhs.initializer_);
    evaluator_ = clone_if_present(rhs.evaluator_);

    population_ = clone_if_present(rhs.population_);
    offspring_ = clone_if_present(rhs.offspring_);

    reproduction_ = clone_if_present(rhs.reproduction_);
    environmental_selection_ = clone_if_present(rhs.environmental_selection_);
    mutation_ = clone_if_present(rhs.mutation_);
    crossover_ = clone_if_present(rhs.crossover_);
    repair_ = clone_if_present(rhs.repair_);
}

void Repository::setup(const Configuration& config, const PrototypeManager& pm)
{
    auto new_algorithm_name = config.get_string_value("algorithm_name");

    auto new_evolution = make_required_component<Evolution>(
        "Evolution", config, pm, "Repository requires a compatible Evolution.");
    auto new_problem = make_required_component<Problem>(
        "Problem", config, pm, "Repository requires a compatible Problem.");
    auto new_statistics = make_required_component<Statistics>(
        "Statistics", config, pm, "Repository requires a compatible Statistics.");
    auto new_parameters = make_required_component<Parameters>(
        "Parameters", config, pm, "Repository requires a compatible Parameters.");

    auto new_initializer = make_required_component<Initializer>(
        "Initializer", config, pm, "Repository requires a compatible Initializer.");
    auto new_evaluator = make_required_component<Evaluator>(
        "Evaluator", config, pm, "Repository requires a compatible Evaluator.");

    auto new_population = make_required_component<Population>(
        "Population", config, pm, "Repository requires a compatible Population.");

    auto new_reproduction = make_required_component<Reproduction>(
        "Reproduction", config, pm, "Repository requires a compatible Reproduction.");
    auto new_environmental_selection = make_required_component<EnvironmentalSelection>(
        "EnvironmentalSelection", config, pm,
        "Repository requires a compatible EnvironmentalSelection.");
    auto new_mutation = make_required_component<Mutation>(
        "Mutation", config, pm, "Repository requires a compatible Mutation.");
    auto new_crossover = make_required_component<Crossover>(
        "Crossover", config, pm, "Repository requires a compatible Crossover.");
    auto new_repair = make_required_component<Repair>(
        "Repair", config, pm, "Repository requires a compatible Repair.");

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
    require_non_null<std::invalid_argument>(
        evolution, "Repository requires a non-null Evolution.");
    evolution_ = std::move(evolution);
}

void Repository::set_problem(std::shared_ptr<Problem> problem)
{
    require_non_null<std::invalid_argument>(
        problem, "Repository requires a non-null Problem.");
    problem_ = std::move(problem);
}

void Repository::set_statistics(std::shared_ptr<Statistics> statistics)
{
    require_non_null<std::invalid_argument>(
        statistics, "Repository requires a non-null Statistics.");
    statistics_ = std::move(statistics);
}

void Repository::set_parameters(std::shared_ptr<Parameters> parameters)
{
    require_non_null<std::invalid_argument>(
        parameters, "Repository requires a non-null Parameters.");
    parameters_ = std::move(parameters);
}

void Repository::set_initializer(std::shared_ptr<Initializer> initializer)
{
    require_non_null<std::invalid_argument>(
        initializer, "Repository requires a non-null Initializer.");
    initializer_ = std::move(initializer);
}

void Repository::set_evaluator(std::shared_ptr<Evaluator> evaluator)
{
    require_non_null<std::invalid_argument>(
        evaluator, "Repository requires a non-null Evaluator.");
    evaluator_ = std::move(evaluator);
}

void Repository::set_population(std::shared_ptr<Population> population)
{
    require_non_null<std::invalid_argument>(
        population, "Repository requires a non-null Population.");
    population_ = std::move(population);
    population_fitness_summary_.reset();
}

void Repository::set_reproduction(std::shared_ptr<Reproduction> reproduction)
{
    require_non_null<std::invalid_argument>(
        reproduction, "Repository requires a non-null Reproduction.");
    reproduction_ = std::move(reproduction);
}

void Repository::set_environmental_selection(
    std::shared_ptr<EnvironmentalSelection> environmental_selection)
{
    require_non_null<std::invalid_argument>(
        environmental_selection,
        "Repository requires a non-null EnvironmentalSelection.");
    environmental_selection_ = std::move(environmental_selection);
}

void Repository::set_mutation(std::shared_ptr<Mutation> mutation)
{
    require_non_null<std::invalid_argument>(
        mutation, "Repository requires a non-null Mutation.");
    mutation_ = std::move(mutation);
}

void Repository::set_crossover(std::shared_ptr<Crossover> crossover)
{
    require_non_null<std::invalid_argument>(
        crossover, "Repository requires a non-null Crossover.");
    crossover_ = std::move(crossover);
}

void Repository::set_repair(std::shared_ptr<Repair> repair)
{
    require_non_null<std::invalid_argument>(
        repair, "Repository requires a non-null Repair.");
    repair_ = std::move(repair);
}

void Repository::init(std::shared_ptr<Random> random)
{
    require_non_null<std::invalid_argument>(
        random, "Repository::init() requires a non-null Random.");

    auto self = weak_from_this().lock();
    require_non_null<std::logic_error>(
        self,
        "Repository::init() requires Repository to be managed by std::shared_ptr.");

    validate_components_for_init();

    population_fitness_summary_.reset();
    control_mechanisms_.clear();
    random_ = std::move(random);

    initialize_components(self);
}

void Repository::validate_components_for_init() const
{
    require_non_null<std::logic_error>(
        evolution_, "Repository::init() requires a non-null Evolution.");
    require_non_null<std::logic_error>(
        problem_, "Repository::init() requires a non-null Problem.");
    require_non_null<std::logic_error>(
        statistics_, "Repository::init() requires a non-null Statistics.");
    require_non_null<std::logic_error>(
        parameters_, "Repository::init() requires a non-null Parameters.");
    require_non_null<std::logic_error>(
        initializer_, "Repository::init() requires a non-null Initializer.");
    require_non_null<std::logic_error>(
        evaluator_, "Repository::init() requires a non-null Evaluator.");
    require_non_null<std::logic_error>(
        population_, "Repository::init() requires a non-null Population.");
    require_non_null<std::logic_error>(
        reproduction_, "Repository::init() requires a non-null Reproduction.");
    require_non_null<std::logic_error>(
        environmental_selection_,
        "Repository::init() requires a non-null EnvironmentalSelection.");
    require_non_null<std::logic_error>(
        mutation_, "Repository::init() requires a non-null Mutation.");
    require_non_null<std::logic_error>(
        crossover_, "Repository::init() requires a non-null Crossover.");
    require_non_null<std::logic_error>(
        repair_, "Repository::init() requires a non-null Repair.");
}

void Repository::initialize_components(const std::shared_ptr<Repository>& self)
{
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
    require_non_null<std::logic_error>(
        population_, "Repository population is null");

    PopulationFitnessSummary summary;
    const auto population_size = population_->population_size();
    summary.count = population_size;
    if (population_size == 0) {
        return summary;
    }

    const double first_fitness = population_->at(0)->fitness();
    double fitness_sum = 0.0;
    fitness_sum += first_fitness;
    double min_fitness = first_fitness;
    double max_fitness = first_fitness;

    for (std::size_t individual_index = 1;
         individual_index < population_size;
         ++individual_index) {
        const double current_fitness = population_->at(individual_index)->fitness();
        fitness_sum += current_fitness;
        if (min_fitness > current_fitness) {
            min_fitness = current_fitness;
        }
        if (max_fitness < current_fitness) {
            max_fitness = current_fitness;
        }
    }

    summary.min = min_fitness;
    summary.max = max_fitness;
    summary.average = fitness_sum / static_cast<double>(population_size);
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
    require_non_null<std::logic_error>(
        self,
        "Repository::consolidate_control_mechanisms() requires Repository "
        "to be managed by std::shared_ptr.");

    auto read_only_scope = enter_read_only_population_scope();
    const auto registered_mechanisms = control_mechanisms_;
    for (const auto& mechanism : registered_mechanisms) {
        if (mechanism) {
            mechanism->consolidate(self);
        }
    }
}

}
