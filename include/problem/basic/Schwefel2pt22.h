#ifndef SCHWEFEL_2PT22_H
#define SCHWEFEL_2PT22_H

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
@brief Schwefel 2.22 minimization benchmark problem (1 objective).

Defaults: dimension = 30, bounds = [-10.0, 10.0], optimal_solution = 0.0.
JSON keys (all optional): @c dimension_of_decision_space,
@c lower_bound_of_decision_space, @c upper_bound_of_decision_space,
@c optimal_solution.
*/
class Schwefel2pt22 : public Problem
{
private:

    static constexpr unsigned int kDefaultDimension = 30;
    static constexpr Problem::Object kDefaultLowerBound = -10.0;
    static constexpr Problem::Object kDefaultUpperBound = 10.0;
    static constexpr Problem::Object kDefaultOptimalSolution = 0.0;
    static constexpr unsigned int kObjectiveDimension = 1;

public:

    using Object = typename Problem::Object;

    Schwefel2pt22() : Problem("Schwefel 2.22")
    {
        configure(kDefaultDimension,
                  kDefaultLowerBound,
                  kDefaultUpperBound,
                  kDefaultOptimalSolution);
    }

    /// @exception std::invalid_argument if @p dim == 0, bounds are non-finite/inverted, or @p optimal is non-finite.
    explicit Schwefel2pt22(unsigned int dim,
                           Object lb = kDefaultLowerBound,
                           Object ub = kDefaultUpperBound,
                           Object optimal = kDefaultOptimalSolution) : Problem("Schwefel 2.22")
    {
        configure(dim, lb, ub, optimal);
    }
    Schwefel2pt22(const Schwefel2pt22& rhs) = default;

    /// Preserves current bounds (falling back to defaults if empty).
    /// @exception std::invalid_argument if @p dim == 0.
    void set_dimension_of_decision_space(unsigned int dim)
    {
        if (dim == 0) {
            throw std::invalid_argument(
                "Schwefel2pt22 dimension_of_decision_space must be greater than 0.");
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

    std::shared_ptr<Schwefel2pt22> clone() const
    {
        return std::dynamic_pointer_cast<Schwefel2pt22>(clone_impl());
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
        Object abs_sum = 0.0;
        Object abs_product = 1.0;
        for (unsigned int dimension = 0; dimension < dimension_of_decision_space_; ++dimension) {
            const Object abs_value = std::fabs(individual->variables(dimension));
            abs_sum += abs_value;
            abs_product *= abs_value;
        }
        const Object objective = abs_sum + abs_product;
        individual->objectives() = objective;
        individual->set_fitness_value(objective);
    }

private:

    void configure(unsigned int dimension, Object lower_bound, Object upper_bound, Object optimal)
    {
        if (dimension == 0) {
            throw std::invalid_argument(
                "Schwefel2pt22 dimension_of_decision_space must be greater than 0.");
        }
        if (!std::isfinite(optimal)) {
            throw std::invalid_argument("Schwefel2pt22 optimal_solution must be finite.");
        }
        set_decision_space(dimension, lower_bound, upper_bound);
        set_problem_kind(MIN);
        dimension_of_objective_space_ = kObjectiveDimension;
        Problem::set_optimal_solution(optimal);
    }

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<Schwefel2pt22>(*this);
    }
};

}

#endif
