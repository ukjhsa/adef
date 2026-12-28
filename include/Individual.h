#ifndef INDIVIDUAL_H
#define INDIVIDUAL_H

#include <memory>
#include <vector>
#include <ostream>
#include <cstddef>
#include "Prototype.h"
#include "EvolutionaryState.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;
class Problem;

/// Candidate solution storing decision variables, objective values, and fitness.
class Individual : public Prototype, public EvolutionaryState
{
public:

    using VariableType = double;
    using ObjectiveType = double;

    Individual() = default;
    /// Construct with zero-initialized decision variables and objective values.
    explicit Individual(std::size_t dim_var,
                        std::size_t dim_obj = 1,
                        double fitness = 0.0);
    /// Construct with explicit decision variables and optional objective values.
    /// Single-objective Problem::evaluate() writes objectives(0), so pass e.g. `{0.0}`
    /// or call resize_objectives(1) when evaluating directly without init().
    explicit Individual(std::vector<VariableType> variables,
                        std::vector<ObjectiveType> objectives = {},
                        double fitness = 0.0);
    Individual(const Individual& rhs) = default;
    virtual ~Individual() = default;

    std::shared_ptr<Individual> clone() const
    {
        return std::dynamic_pointer_cast<Individual>(clone_impl());
    }

    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override;

    virtual void init(std::shared_ptr<Repository> repos) override;

    /// Return a new Individual with matching dimensions, zeroed values, and fitness 0.0.
    std::shared_ptr<Individual> empty_clone() const;

    virtual bool is_valid(std::shared_ptr<const Problem> problem) const;
    virtual bool is_valid(std::size_t dimension,
                          std::shared_ptr<const Problem> problem) const;
    void replace(std::shared_ptr<const Individual> rhs);

    std::size_t dimension_of_variable() const { return variables_.size(); }
    void resize_variables(std::size_t size);
    void set_variables(std::vector<VariableType> variables);
    VariableType& variables(std::size_t index = 0);
    const VariableType& variables(std::size_t index = 0) const;

    std::size_t dimension_of_objective() const { return objectives_.size(); }
    void resize_objectives(std::size_t size);
    void set_objectives(std::vector<ObjectiveType> objectives);
    ObjectiveType& objectives(std::size_t index = 0);
    const ObjectiveType& objectives(std::size_t index = 0) const;

    void set_fitness_value(double fitness) { fitness_ = fitness; }
    double fitness() const { return fitness_; }

    Individual& operator=(const Individual& rhs);
    /// Add decision variables element-wise (objectives and fitness are unchanged).
    /// @exception std::logic_error if variable dimensions differ.
    Individual& operator+=(const Individual& rhs);
    /// Subtract decision variables element-wise (objectives and fitness are unchanged).
    /// @exception std::logic_error if variable dimensions differ.
    Individual& operator-=(const Individual& rhs);

    void print(std::ostream& os) const;

protected:

    std::vector<VariableType> variables_;
    std::vector<ObjectiveType> objectives_;
    double fitness_ = 0.0;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<Individual>(*this);
    }
};

/// Add decision variables element-wise (objectives and fitness copy @p lhs).
/// @exception std::logic_error if variable dimensions differ.
Individual operator+(const Individual& lhs, const Individual& rhs);
/// Subtract decision variables element-wise (objectives and fitness copy @p lhs).
/// @exception std::logic_error if variable dimensions differ.
Individual operator-(const Individual& lhs, const Individual& rhs);
/// Scale decision variables only (objectives and fitness copy @p lhs).
Individual operator*(const Individual& lhs, double value);
/// Scale decision variables only (objectives and fitness copy @p rhs).
Individual operator*(double value, const Individual& rhs);

}

#endif
