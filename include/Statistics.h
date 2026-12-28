#ifndef STATISTICS_H
#define STATISTICS_H

#include <memory>
#include <vector>
#include <map>
#include <string>
#include "Prototype.h"
#include "EvolutionaryState.h"
#include "Problem.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;
class Population;

/**
@brief Collects per-generation fitness, FE count, and parameter statistics.

JSON keys: @c "item" (array of distinct @c "parents", @c "offspring", @c "f",
@c "cr") and optional @c "success_error" (non-negative finite double, default
@c 0.00001).
*/
class Statistics : public Prototype, public EvolutionaryState
{
public:

    enum class Item {
        parents,
        offspring,
        cr,
        f
    };

    template<typename T>
    using GenerationList = std::vector<T>;
    using AllIndividualsValueList = std::vector<double>;

    Statistics();
    /// @exception std::invalid_argument if @p items has invalid/duplicate entries or @p success_error is negative or non-finite.
    explicit Statistics(std::vector<Item> items, double success_error = 0.00001);
    Statistics(const Statistics& rhs) = default;
    virtual ~Statistics() = default;
    Statistics& operator=(const Statistics& rhs) = delete;

    std::shared_ptr<Statistics> clone() const
    {
        return std::dynamic_pointer_cast<Statistics>(clone_impl());
    }

    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override;

    /// Replaces tracked items and resets runtime statistics.
    /// @exception std::invalid_argument on invalid/duplicate items (preserves prior state).
    void set_items(std::vector<Item> items);
    /// Updates success tolerance and resets runtime statistics.
    /// @exception std::invalid_argument if negative or non-finite (preserves prior state).
    void set_success_error(double success_error);

    std::vector<Item> items() const;
    double success_error() const noexcept { return success_error_; }

    virtual void init(std::shared_ptr<Repository> repos) override;

    virtual void take_statistics(std::shared_ptr<const Repository> repos);
    virtual void post_reproduction_statistic(std::shared_ptr<const Repository> repos);

    void store_statistics_all_individuals(Item item,
                                          const AllIndividualsValueList& values);

    virtual void output_statistics(const std::string& prefix) const;

    /// Returns true if at least one fitness was recorded and best_fitness_so_far() reached optimal_solution() within success_error().
    /// @exception std::invalid_argument if @p repos or repos->problem() is null.
    bool is_evolve_success(std::shared_ptr<const Repository> repos) const;

    /// Returns 0.0 when is_evolve_success() holds; otherwise returns non-negative distance to optimal_solution().
    /// @exception std::invalid_argument if @p repos or repos->problem() is null.
    double evolve_error(std::shared_ptr<const Repository> repos) const;

    const GenerationList<double>& best_fitness() const
    {
        return best_fitness_;
    }

    double best_fitness_so_far() const
    {
        return best_fitness_so_far_;
    }

    void increase_number_of_fitness_evaluations()
    {
        ++number_of_fitness_evaluations_;
    }

    unsigned int number_of_fitness_evaluations() const
    {
        return number_of_fitness_evaluations_;
    }

protected:

    void output_all_statistical_items(const std::string& prefix) const;
    void output_best_fitness(const std::string& prefix) const;
    void output_statistical_items(const std::string& file_name,
                                  const GenerationList<AllIndividualsValueList>& data) const;

    void take_statistics_population(Item item,
                                    std::shared_ptr<const Population> population);
    void update_best_fitness_so_far(double fitness);

protected:

    double success_error_;

    std::map<Item, std::string> map_item_to_name_;
    std::vector<std::string> names_of_items_;

    std::map<Item,
             GenerationList<AllIndividualsValueList>
             > statistics_all_individuals_;

    GenerationList<double> best_fitness_;
    double best_fitness_so_far_;
    Problem::ProblemKind problem_kind_;
    bool has_best_fitness_so_far_;
    unsigned int number_of_fitness_evaluations_;

private:

    std::vector<std::string> convert_and_validate_items(
        const std::vector<Item>& items) const;
    void reset_runtime_statistics();

    virtual std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<Statistics>(*this);
    }
};

}

#endif

