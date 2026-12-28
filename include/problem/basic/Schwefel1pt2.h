#ifndef SCHWEFEL_1PT2_H
#define SCHWEFEL_1PT2_H

#include <memory>
#include <string>
#include <cmath>
#include <stdexcept>
#include "Problem.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Individual.h"

namespace adef {

/**
@brief Schwefel 1.2 minimization benchmark problem (1 objective).

Defaults: dimension = 30, bounds = [-100.0, 100.0], optimal_solution = 0.0.
JSON keys (all optional): @c dimension_of_decision_space,
@c lower_bound_of_decision_space, @c upper_bound_of_decision_space,
@c optimal_solution.
*/
class Schwefel1pt2 : public Problem
{
private:

    static constexpr unsigned int kDefaultDimension = 30;
    static constexpr Problem::Object kDefaultLowerBound = -100.0;
    static constexpr Problem::Object kDefaultUpperBound = 100.0;
    static constexpr Problem::Object kDefaultOptimalSolution = 0.0;
    static constexpr unsigned int kObjectiveDimension = 1;

public:

    using Object = typename Problem::Object;

    Schwefel1pt2() : Problem("Schwefel 1.2")
    {
        configure(kDefaultDimension,
                  kDefaultLowerBound,
                  kDefaultUpperBound,
                  kDefaultOptimalSolution);
    }

    /// @exception std::invalid_argument if @p dim == 0, bounds are non-finite/inverted, or @p optimal is non-finite.
    explicit Schwefel1pt2(unsigned int dim,
                          Object lb = kDefaultLowerBound,
                          Object ub = kDefaultUpperBound,
                          Object optimal = kDefaultOptimalSolution) : Problem("Schwefel 1.2")
    {
        configure(dim, lb, ub, optimal);
    }
    Schwefel1pt2(const Schwefel1pt2& rhs) = default;

    /// Preserves current bounds (falling back to defaults if empty).
    /// @exception std::invalid_argument if @p dim == 0.
    void set_dimension_of_decision_space(unsigned int dim)
    {
        if (dim == 0) {
            throw std::invalid_argument(
                "Schwefel1pt2 dimension_of_decision_space must be greater than 0.");
        }
        const Object lower_bound = boundaries_of_decision_space_.empty()
                                       ? kDefaultLowerBound
                                       : boundaries_of_decision_space_.front().lower_bound_;
        const Object upper_bound = boundaries_of_decision_space_.empty()
                                       ? kDefaultUpperBound
                                       : boundaries_of_decision_space_.front().upper_bound_;
        set_decision_space(dim, lower_bound, upper_bound);
    }

    /// @exception std::invalid_argument if bounds are non-finite or inverted.
    void set_decision_space_bounds(Object lower_bound, Object upper_bound)
    {
        set_decision_space(dimension_of_decision_space_, lower_bound, upper_bound);
    }

    /// @exception std::invalid_argument if @p optimal is not finite.
    void set_optimal_solution(Object optimal)
    {
        Problem::set_optimal_solution(optimal);
    }

    std::shared_ptr<Schwefel1pt2> clone() const
    {
        return std::dynamic_pointer_cast<Schwefel1pt2>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        (void)pm;

        const auto dimension_config = config.get_config("dimension_of_decision_space");
        const unsigned int dimension = dimension_config.is_null()
                                           ? kDefaultDimension
                                           : dimension_config.get_uint_value();

        const auto lower_bound_config = config.get_config("lower_bound_of_decision_space");
        const Object lower_bound = lower_bound_config.is_null()
                                       ? kDefaultLowerBound
                                       : lower_bound_config.get_value<Object>();

        const auto upper_bound_config = config.get_config("upper_bound_of_decision_space");
        const Object upper_bound = upper_bound_config.is_null()
                                       ? kDefaultUpperBound
                                       : upper_bound_config.get_value<Object>();

        const auto optimal_config = config.get_config("optimal_solution");
        const Object optimal = optimal_config.is_null()
                                   ? kDefaultOptimalSolution
                                   : optimal_config.get_value<Object>();

        configure(dimension, lower_bound, upper_bound, optimal);
    }

    void evaluation_function(std::shared_ptr<Individual> individual) const override
    {
        Object objective = 0.0;
        for (unsigned int dimension = 0; dimension < dimension_of_decision_space_; ++dimension) {
            const Object cumulative_sum = prefix_sum(*individual, dimension);
            objective += cumulative_sum * cumulative_sum;
        }
        individual->objectives() = objective;
        individual->set_fitness_value(objective);
    }

private:

    static Object prefix_sum(const Individual& individual, unsigned int last_dimension)
    {
        Object sum = 0.0;
        for (unsigned int dimension = 0; dimension <= last_dimension; ++dimension) {
            sum += individual.variables(dimension);
        }
        return sum;
    }

    void configure(unsigned int dimension, Object lower_bound, Object upper_bound, Object optimal)
    {
        if (dimension == 0) {
            throw std::invalid_argument(
                "Schwefel1pt2 dimension_of_decision_space must be greater than 0.");
        }
        if (!std::isfinite(optimal)) {
            throw std::invalid_argument("Schwefel1pt2 optimal_solution must be finite.");
        }
        set_decision_space(dimension, lower_bound, upper_bound);
        set_problem_kind(MIN);
        dimension_of_objective_space_ = kObjectiveDimension;
        Problem::set_optimal_solution(optimal);
    }

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<Schwefel1pt2>(*this);
    }
};

}

#endif
