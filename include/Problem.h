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
@brief Problem is the abstract base class of all problems to solve.

The problem can be a test function or a real application on real number space.

@par The configuration
Problem has extra configurations:
- member (optional)
    - name: "kind"
    - value: "min" or "max"
- member (optional)
    - name: "dimension_of_decision_space"
    - value: <tt>unsigned int</tt>
- member (optional)
    - name: "lower_bound_of_decision_space"
    - value: @c double
- member (optional)
    - name: "upper_bound_of_decision_space"
    - value: @c double
- member (optional)
    - name: "dimension_of_objective_space"
    - value: <tt>unsigned int</tt>
- member (optional)
    - name: "lower_bound_of_objective_space"
    - value: @c double
- member (optional)
    - name: "upper_bound_of_objective_space"
    - value: @c double
- member (optional)
    - name: "optimal_solution"
    - value: @c double
.
See setup() for the details.
*/
class Problem : public Prototype, public EvolutionaryState
{
public:

/// The type of the value what this problem deals with.
    using Object = double;

/// The kinds of problems.
    enum ProblemKind
    {
        MIN,  ///< The minimization problem
        MAX   ///< The maximization problem
    };

/// Boundary encapsulates the lower bound and upper bound of a dimension.
    struct Boundary
    {
        Boundary() = default;
        Boundary(Object lb, Object ub) : lower_bound_(lb), upper_bound_(ub) {}
        Boundary(const Boundary& rhs) = default;
        Boundary& operator=(const Boundary& rhs) = default;
        Object lower_bound_ = 0.0;  ///< The lower bound
        Object upper_bound_ = 0.0;  ///< The upper bound
    };

/**
@brief Construct a Problem with the name.
*/
    Problem(const std::string& name);
    Problem(const Problem& rhs) = default;
    virtual ~Problem() = default;
    Problem& operator=(const Problem& rhs) = delete;

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<Problem> clone() const
    {
        return std::dynamic_pointer_cast<Problem>(clone_impl());
    }
/**
@brief Set up the internal states.

If @em Class is derived from Problem and has the following configuration:
- kind: min
- dimension_of_decision_space: 30
- lower_bound_of_decision_space: -100
- upper_bound_of_decision_space: 100
- dimension_of_objective_space: 1
- optimal_solution: 0
.
its configuration should be
- JSON configuration
@code
"Problem": {
    "classname" : "Class",
    "kind" : "min",
    "dimension_of_decision_space" : 30,
    "lower_bound_of_decision_space" : -100,
    "upper_bound_of_decision_space" : 100,
    "dimension_of_objective_space" : 1,
    "optimal_solution" : 0
}
@endcode
.
*/
    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override;

    virtual void init(std::shared_ptr<Repository> repos) override;

/**
@brief Evaluate the individual.
@param individual The individual to be evaluated.

Evaluate the individual and increase the Problem::number_of_fitness_evaluations.
@sa evaluation_function()
*/
    void evaluate(std::shared_ptr<Individual> individual) const;

/**
@brief Evaluate the individual by the given function.
@param individual The individual to be evaluated.
*/
    virtual void evaluation_function(std::shared_ptr<Individual> individual) const = 0;

/**
@brief Return the name of the problem.
*/
    const std::string& name() const { return name_; }
/**
@brief Return the kinds of the problem.
*/
    ProblemKind problem_type() const { return problem_kind_; }

/**
@name optimization direction helpers
*/
///@{
/**
@brief Return whether @p lhs is strictly better than @p rhs for @p kind.
@exception std::domain_error if @p kind is not MIN or MAX.
*/
    static bool is_better(ProblemKind kind, Object lhs, Object rhs);
/**
@brief Return whether @p lhs is better than or equal to @p rhs for @p kind.
@exception std::domain_error if @p kind is not MIN or MAX.
*/
    static bool is_better_or_equal(ProblemKind kind, Object lhs, Object rhs);
/**
@brief Return signed improvement of @p offspring_fitness over @p parent_fitness for @p kind.

Positive when offspring improves over parent, zero on tie, and negative when worse.
@exception std::domain_error if @p kind is not MIN or MAX.
*/
    static Object improvement(ProblemKind kind,
                              Object parent_fitness,
                              Object offspring_fitness);
/**
@brief Return the initial worst finite fitness sentinel for @p kind.

Returns @c std::numeric_limits<Object>::max() for MIN and
@c std::numeric_limits<Object>::lowest() for MAX.
@exception std::domain_error if @p kind is not MIN or MAX.
*/
    static Object worst_fitness(ProblemKind kind);
/**
@brief Return whether @p fitness has reached or surpassed @p optimal within @p success_error for @p kind.
@exception std::domain_error if @p kind is not MIN or MAX.
*/
    static bool is_optimal_reached(ProblemKind kind,
                                   Object fitness,
                                   Object optimal,
                                   Object success_error);
/**
@brief Return the non-negative error between @p fitness and @p optimal for @p kind.

Returns @c 0.0 when is_optimal_reached() holds; otherwise returns
@p fitness - @p optimal for MIN and @p optimal - @p fitness for MAX.
@exception std::domain_error if @p kind is not MIN or MAX.
*/
    static Object error_to_optimal(ProblemKind kind,
                                   Object fitness,
                                   Object optimal,
                                   Object success_error);

/**
@brief Return whether @p lhs is strictly better than @p rhs for this problem.
*/
    bool is_better(Object lhs, Object rhs) const
    {
        return is_better(problem_kind_, lhs, rhs);
    }
/**
@brief Return whether @p lhs is better than or equal to @p rhs for this problem.
*/
    bool is_better_or_equal(Object lhs, Object rhs) const
    {
        return is_better_or_equal(problem_kind_, lhs, rhs);
    }
/**
@brief Return signed improvement of @p offspring_fitness over @p parent_fitness for this problem.
*/
    Object improvement(Object parent_fitness, Object offspring_fitness) const
    {
        return improvement(problem_kind_, parent_fitness, offspring_fitness);
    }
/**
@brief Return the initial worst finite fitness sentinel for this problem.
*/
    Object worst_fitness() const
    {
        return worst_fitness(problem_kind_);
    }
/**
@brief Return whether @p fitness has reached or surpassed optimal_solution() within @p success_error.
*/
    bool is_optimal_reached(Object fitness, Object success_error) const
    {
        return is_optimal_reached(problem_kind_,
                                  fitness,
                                  optimal_solution_,
                                  success_error);
    }
/**
@brief Return the non-negative error between @p fitness and optimal_solution().
*/
    Object error_to_optimal(Object fitness, Object success_error) const
    {
        return error_to_optimal(problem_kind_,
                                fitness,
                                optimal_solution_,
                                success_error);
    }
///@}

/**
@name decision space access
*/
///@{
/**
@brief Return the dimension of decision space.
*/
    unsigned int dimension_of_decision_space() const
    {
        return dimension_of_decision_space_;
    }
/**
@brief Return the lower bound of decision space with specific dimension.
@param dimension The specific dimension of decision space.
*/
    Object lower_bound_of_decision_space(std::size_t dimension) const;
/**
@brief Return the upper bound of decision space with specific dimension.
@param dimension The specific dimension of decision space.
*/
    Object upper_bound_of_decision_space(std::size_t dimension) const;
///@}
/**
@name objective space access
*/
///@{
/**
@brief Return the dimension of objective space.
*/
    unsigned int dimension_of_objective_space() const
    {
        return dimension_of_objective_space_;
    }
/**
@brief Return the lower bound of objective space with specific dimension.
@param dimension The specific dimension of objective space.
*/
    Object lower_bound_of_objective_space(std::size_t dimension) const;
/**
@brief Return the upper bound of objective space with specific dimension.
@param dimension The specific dimension of objective space.
*/
    Object upper_bound_of_objective_space(std::size_t dimension) const;
/**
@brief Return the optimal value of the objective space.
*/
    Object optimal_solution() const { return optimal_solution_; }
///@}

protected:

/**
@name subclass configuration helpers
Protected helpers for configuring custom C++ Problem subclasses atomically.
*/
///@{
/**
@brief Set the optimization direction (Problem::MIN or Problem::MAX).
@param kind The optimization direction.
@exception std::domain_error if @p kind is not MIN or MAX.
*/
    void set_problem_kind(ProblemKind kind);
/**
@brief Configure uniform decision-space boundaries across all dimensions.
@param dimension Number of decision variables.
@param lower_bound Uniform lower bound (must be finite and <= @p upper_bound).
@param upper_bound Uniform upper bound (must be finite and >= @p lower_bound).
@exception std::invalid_argument if bounds are non-finite or inverted.
*/
    void set_decision_space(unsigned int dimension,
                            Object lower_bound,
                            Object upper_bound);
/**
@brief Configure per-dimension decision-space boundaries.
@param boundaries Per-dimension boundaries (size becomes the decision dimension).
@exception std::invalid_argument if any boundary is non-finite, inverted, or
           the size exceeds unsigned int capacity.
*/
    void set_decision_space(std::vector<Boundary> boundaries);
/**
@brief Configure uniform objective-space boundaries across all dimensions.
@param dimension Number of objectives.
@param lower_bound Uniform lower bound (must be finite and <= @p upper_bound).
@param upper_bound Uniform upper bound (must be finite and >= @p lower_bound).
@exception std::invalid_argument if bounds are non-finite or inverted.
*/
    void set_objective_space(unsigned int dimension,
                             Object lower_bound,
                             Object upper_bound);
/**
@brief Configure per-dimension objective-space boundaries.
@param boundaries Per-dimension boundaries (size becomes the objective dimension).
@exception std::invalid_argument if any boundary is non-finite, inverted, or
           the size exceeds unsigned int capacity.
*/
    void set_objective_space(std::vector<Boundary> boundaries);
/**
@brief Set the reference optimal solution value in objective space.
@param optimal The finite optimal objective value.
@exception std::invalid_argument if @p optimal is not finite.
*/
    void set_optimal_solution(Object optimal);
///@}

protected:

    std::shared_ptr<Random> random_;

/// The name of the problem.
    std::string name_;
/// The kinds of the problem.
    ProblemKind problem_kind_;
/// The dimension of decision space.
    unsigned int dimension_of_decision_space_;
/// The boundaries of the decision space in each dimension.
    std::vector<Boundary> boundaries_of_decision_space_;
/// The dimension of objective space.
    unsigned int dimension_of_objective_space_;
/// The boundaries of the objective space in each dimension.
    std::vector<Boundary> boundaries_of_objective_space_;
/// The optimal solution of the objective space if it exists.
    Object optimal_solution_;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override = 0;
};

}

#endif
