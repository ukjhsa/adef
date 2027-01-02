#ifndef PROBLEM_H
#define PROBLEM_H

#include <memory>
#include <string>
#include <vector>
#include <cstddef>
#include "Prototype.h"
#include "EvolutionaryState.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;
class Individual;
class Random;

/**
@brief Abstract base class for continuous optimization problems.

Optional JSON keys: `"kind"` (`"min"` | `"max"`, default `"min"`),
`"dimension_of_decision_space"` (uint), `"lower_bound_of_decision_space"` (double),
`"upper_bound_of_decision_space"` (double), `"dimension_of_objective_space"` (uint),
`"lower_bound_of_objective_space"` (double), `"upper_bound_of_objective_space"` (double),
`"optimal_solution"` (double).
*/
class Problem : public Prototype, public EvolutionaryState
{
public:

    using Object = double;

    enum ProblemKind : int
    {
        MIN,
        MAX
    };

    struct Boundary
    {
        Boundary() = default;
        Boundary(Object lb, Object ub) : lower_bound_(lb), upper_bound_(ub) {}
        Boundary(const Boundary& rhs) = default;
        Boundary& operator=(const Boundary& rhs) = default;
        Object lower_bound_ = 0.0;
        Object upper_bound_ = 0.0;
    };

    Problem(const std::string& name);
    Problem(const Problem& rhs) = default;
    virtual ~Problem() = default;
    Problem& operator=(const Problem& rhs) = delete;

    std::shared_ptr<Problem> clone() const
    {
        return std::dynamic_pointer_cast<Problem>(clone_impl());
    }

    /// @exception std::domain_error if `"kind"` is invalid.
    /// @exception std::invalid_argument if bounds or `"optimal_solution"` are non-finite or inverted.
    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override;

    virtual void init(std::shared_ptr<Repository> repos) override;

    void evaluate(std::shared_ptr<Individual> individual) const;

    virtual void evaluation_function(std::shared_ptr<Individual> individual) const = 0;

    const std::string& name() const { return name_; }
    ProblemKind problem_type() const { return problem_kind_; }

    /// @exception std::domain_error if @p kind is not MIN or MAX.
    static bool is_better(ProblemKind kind, Object lhs, Object rhs);
    /// @exception std::domain_error if @p kind is not MIN or MAX.
    static bool is_better_or_equal(ProblemKind kind, Object lhs, Object rhs);
    /// Signed improvement of @p offspring_fitness over @p parent_fitness (positive means improved).
    /// @exception std::domain_error if @p kind is not MIN or MAX.
    static Object improvement(ProblemKind kind,
                              Object parent_fitness,
                              Object offspring_fitness);
    /// Finite worst-case sentinel (`max()` for MIN, `lowest()` for MAX).
    /// @exception std::domain_error if @p kind is not MIN or MAX.
    static Object worst_fitness(ProblemKind kind);
    /// Return whether @p fitness reaches or surpasses @p optimal within @p success_error.
    /// @exception std::domain_error if @p kind is not MIN or MAX.
    static bool is_optimal_reached(ProblemKind kind,
                                   Object fitness,
                                   Object optimal,
                                   Object success_error);
    /// Non-negative error to @p optimal (`0.0` when is_optimal_reached() holds).
    /// @exception std::domain_error if @p kind is not MIN or MAX.
    static Object error_to_optimal(ProblemKind kind,
                                   Object fitness,
                                   Object optimal,
                                   Object success_error);

    bool is_better(Object lhs, Object rhs) const
    {
        return is_better(problem_kind_, lhs, rhs);
    }
    bool is_better_or_equal(Object lhs, Object rhs) const
    {
        return is_better_or_equal(problem_kind_, lhs, rhs);
    }
    Object improvement(Object parent_fitness, Object offspring_fitness) const
    {
        return improvement(problem_kind_, parent_fitness, offspring_fitness);
    }
    Object worst_fitness() const
    {
        return worst_fitness(problem_kind_);
    }
    bool is_optimal_reached(Object fitness, Object success_error) const
    {
        return is_optimal_reached(problem_kind_,
                                  fitness,
                                  optimal_solution_,
                                  success_error);
    }
    Object error_to_optimal(Object fitness, Object success_error) const
    {
        return error_to_optimal(problem_kind_,
                                fitness,
                                optimal_solution_,
                                success_error);
    }

    unsigned int dimension_of_decision_space() const
    {
        return dimension_of_decision_space_;
    }
    Object lower_bound_of_decision_space(std::size_t dimension) const;
    Object upper_bound_of_decision_space(std::size_t dimension) const;

    unsigned int dimension_of_objective_space() const
    {
        return dimension_of_objective_space_;
    }
    Object lower_bound_of_objective_space(std::size_t dimension) const;
    Object upper_bound_of_objective_space(std::size_t dimension) const;
    Object optimal_solution() const { return optimal_solution_; }

protected:

    void set_problem_kind(ProblemKind kind);
    void set_decision_space(unsigned int dimension,
                            Object lower_bound,
                            Object upper_bound);
    void set_decision_space(std::vector<Boundary> boundaries);
    void set_objective_space(unsigned int dimension,
                             Object lower_bound,
                             Object upper_bound);
    void set_objective_space(std::vector<Boundary> boundaries);
    void set_optimal_solution(Object optimal);

protected:

    std::shared_ptr<Random> random_;

    std::string name_;
    ProblemKind problem_kind_;
    unsigned int dimension_of_decision_space_;
    std::vector<Boundary> boundaries_of_decision_space_;
    unsigned int dimension_of_objective_space_;
    std::vector<Boundary> boundaries_of_objective_space_;
    Object optimal_solution_;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override = 0;
};

}

#endif
