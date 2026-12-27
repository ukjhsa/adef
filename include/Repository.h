#ifndef EVOLUTIONSTATE_H
#define EVOLUTIONSTATE_H

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "Prototype.h"

namespace adef {

struct PopulationFitnessSummary
{
    std::size_t count = 0;
    double min = 0.0;
    double max = 0.0;
    double average = 0.0;
};

class Configuration;
class PrototypeManager;
class Evolution;
class Problem;
class Statistics;
class Parameters;
class Initializer;
class Evaluator;
class Population;
class Reproduction;
class EnvironmentalSelection;
class Mutation;
class Crossover;
class Repair;
class Random;
class BaseControlMechanism;

/**
@brief Central container owning all evolutionary components and run state.

JSON keys: @c "algorithm_name" (string), @c "Evolution", @c "Problem",
@c "Statistics", @c "Parameters", @c "Initializer", @c "Evaluator",
@c "Population", @c "Reproduction", @c "EnvironmentalSelection",
@c "Mutation", @c "Crossover", and @c "Repair".
*/
class Repository :
    public Prototype, public std::enable_shared_from_this<Repository>
{
public:

    /// Re-entrant RAII guard caching population_fitness_summary() until the outermost scope exits.
    class ReadOnlyPopulationScope
    {
    public:
        explicit ReadOnlyPopulationScope(Repository* repos) noexcept;
        explicit ReadOnlyPopulationScope(const std::shared_ptr<Repository>& repos) noexcept;
        ~ReadOnlyPopulationScope() noexcept;

        ReadOnlyPopulationScope(const ReadOnlyPopulationScope&) = delete;
        ReadOnlyPopulationScope& operator=(const ReadOnlyPopulationScope&) = delete;
        ReadOnlyPopulationScope(ReadOnlyPopulationScope&& other) noexcept;
        ReadOnlyPopulationScope& operator=(ReadOnlyPopulationScope&& other) = delete;

    private:
        std::shared_ptr<Repository> owner_;
        Repository* repos_;
    };

    /**
    @brief Direct C++ construction configuration.

    Non-null components are stored without cloning. @c statistics,
    @c parameters, @c initializer, and @c evaluator default to fresh instances
    when null; all other 8 strategic slots are required.
    */
    struct Config
    {
        std::string algorithm_name = "algorithm";
        std::shared_ptr<Evolution> evolution;
        std::shared_ptr<Problem> problem;
        std::shared_ptr<Statistics> statistics;
        std::shared_ptr<Parameters> parameters;
        std::shared_ptr<Initializer> initializer;
        std::shared_ptr<Evaluator> evaluator;
        std::shared_ptr<Population> population;
        std::shared_ptr<Reproduction> reproduction;
        std::shared_ptr<EnvironmentalSelection> environmental_selection;
        std::shared_ptr<Mutation> mutation;
        std::shared_ptr<Crossover> crossover;
        std::shared_ptr<Repair> repair;
    };

    Repository();
    /// @exception std::invalid_argument if any required strategic slot in @p config is null.
    explicit Repository(Config config);
    Repository(const Repository& rhs);
    virtual ~Repository() = default;
    Repository& operator=(const Repository& rhs) = delete;

    std::shared_ptr<Repository> clone() const
    {
        return std::dynamic_pointer_cast<Repository>(clone_impl());
    }

    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override;

    /**
    @brief Initialize all components and create offspring from population.
    @exception std::invalid_argument if @p random is null.
    @exception std::logic_error if not managed by @c std::shared_ptr or any of the 12 component slots is null.
    */
    virtual void init(std::shared_ptr<Random> random);

    void set_algorithm_name(std::string algorithm_name);
    const std::string& algorithm_name() const { return algorithm_name_; }

    std::shared_ptr<Random> random() { return random_; }
    std::shared_ptr<const Random> random() const { return random_; }

    /**
    @name Component setters
    Store pointers directly without cloning; throw @c std::invalid_argument on null while preserving prior state.
    */
    ///@{
    void set_evolution(std::shared_ptr<Evolution> evolution);
    void set_problem(std::shared_ptr<Problem> problem);
    void set_statistics(std::shared_ptr<Statistics> statistics);
    void set_parameters(std::shared_ptr<Parameters> parameters);
    void set_initializer(std::shared_ptr<Initializer> initializer);
    void set_evaluator(std::shared_ptr<Evaluator> evaluator);
    void set_population(std::shared_ptr<Population> population);
    void set_reproduction(std::shared_ptr<Reproduction> reproduction);
    void set_environmental_selection(
        std::shared_ptr<EnvironmentalSelection> environmental_selection);
    void set_mutation(std::shared_ptr<Mutation> mutation);
    void set_crossover(std::shared_ptr<Crossover> crossover);
    void set_repair(std::shared_ptr<Repair> repair);
    ///@}

    std::shared_ptr<Evolution> evolution() { return evolution_; }
    std::shared_ptr<const Evolution> evolution() const { return evolution_; }

    std::shared_ptr<Problem> problem() { return problem_; }
    std::shared_ptr<const Problem> problem() const { return problem_; }
    std::shared_ptr<Statistics> statistics() { return statistics_; }
    std::shared_ptr<const Statistics> statistics() const { return statistics_; }
    std::shared_ptr<Parameters> parameters() { return parameters_; }
    std::shared_ptr<const Parameters> parameters() const { return parameters_; }

    std::shared_ptr<Initializer> initializer() { return initializer_; }
    std::shared_ptr<const Initializer> initializer() const {
        return initializer_; }
    std::shared_ptr<Evaluator> evaluator() { return evaluator_; }
    std::shared_ptr<const Evaluator> evaluator() const { return evaluator_; }

    std::shared_ptr<Population> population() { return population_; }
    std::shared_ptr<const Population> population() const { return population_; }
    std::shared_ptr<Population> offspring() { return offspring_; }
    std::shared_ptr<const Population> offspring() const { return offspring_; }

    std::shared_ptr<Reproduction> reproduction() { return reproduction_; }
    std::shared_ptr<const Reproduction> reproduction() const {
        return reproduction_; }
    std::shared_ptr<EnvironmentalSelection> environmental_selection() {
        return environmental_selection_; }
    std::shared_ptr<const EnvironmentalSelection>
        environmental_selection() const { return environmental_selection_; }
    std::shared_ptr<Mutation> mutation() { return mutation_; }
    std::shared_ptr<const Mutation> mutation() const { return mutation_; }
    std::shared_ptr<Crossover> crossover() { return crossover_; }
    std::shared_ptr<const Crossover> crossover() const { return crossover_; }
    std::shared_ptr<Repair> repair() { return repair_; }
    std::shared_ptr<const Repair> repair() const { return repair_; }

    ReadOnlyPopulationScope enter_read_only_population_scope() noexcept;
    bool has_read_only_population_scope() const noexcept
    {
        return read_only_population_scope_depth_ > 0;
    }

    /// Computes lazily and caches inside an active ReadOnlyPopulationScope; computes uncached otherwise.
    /// @exception std::logic_error if population is null.
    PopulationFitnessSummary population_fitness_summary() const;

    /// Registers a ControlMechanism for post-selection consolidation (ignores null/duplicates; cleared on init(), not copied by clone()).
    void register_control_mechanism(std::shared_ptr<BaseControlMechanism> mechanism);

    const std::vector<std::shared_ptr<BaseControlMechanism>>&
        control_mechanisms() const noexcept
    {
        return control_mechanisms_;
    }

    /// Consolidates all registered ControlMechanisms inside a ReadOnlyPopulationScope.
    /// @exception std::logic_error if not managed by @c std::shared_ptr.
    void consolidate_control_mechanisms();

protected:

    std::string algorithm_name_;
    std::shared_ptr<Random> random_;

    std::shared_ptr<Evolution> evolution_;
    std::shared_ptr<Problem> problem_;
    std::shared_ptr<Statistics> statistics_;
    std::shared_ptr<Parameters> parameters_;
    std::shared_ptr<Initializer> initializer_;
    std::shared_ptr<Evaluator> evaluator_;
    std::shared_ptr<Population> population_;
    std::shared_ptr<Population> offspring_;
    std::shared_ptr<Reproduction> reproduction_;
    std::shared_ptr<EnvironmentalSelection> environmental_selection_;
    std::shared_ptr<Mutation> mutation_;
    std::shared_ptr<Crossover> crossover_;
    std::shared_ptr<Repair> repair_;

private:

    friend class ReadOnlyPopulationScope;

    void validate_components_for_init() const;
    void initialize_components(const std::shared_ptr<Repository>& self);
    void exit_read_only_population_scope() noexcept;
    PopulationFitnessSummary compute_population_fitness_summary() const;

    std::size_t read_only_population_scope_depth_;
    mutable std::optional<PopulationFitnessSummary> population_fitness_summary_;
    std::vector<std::shared_ptr<BaseControlMechanism>> control_mechanisms_;

    virtual std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<Repository>(*this);
    }
};

}

#endif
