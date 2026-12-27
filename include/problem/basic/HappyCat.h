#ifndef HAPPYCAT_H
#define HAPPYCAT_H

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
@brief HappyCat minimization benchmark problem (1 objective).

Defaults: dimension = 30, bounds = [-100.0, 100.0], optimal_solution = 0.0,
alpha = 0.125.
JSON keys (all optional): @c dimension_of_decision_space,
@c lower_bound_of_decision_space, @c upper_bound_of_decision_space,
@c optimal_solution, @c alpha.
*/
class HappyCat : public Problem
{
private:

    static constexpr unsigned int kDefaultDimension = 30;
    static constexpr Problem::Object kDefaultLowerBound = -100.0;
    static constexpr Problem::Object kDefaultUpperBound = 100.0;
    static constexpr Problem::Object kDefaultOptimalSolution = 0.0;
    static constexpr Problem::Object kDefaultAlpha = 0.125;
    static constexpr unsigned int kObjectiveDimension = 1;
    static constexpr Problem::Object kExponentScale = 2.0;
    static constexpr Problem::Object kQuadraticWeight = 0.5;
    static constexpr Problem::Object kConstantOffset = 0.5;

public:

    using Object = typename Problem::Object;

    HappyCat() : Problem("HappyCat")
    {
        configure(kDefaultDimension,
                  kDefaultLowerBound,
                  kDefaultUpperBound,
                  kDefaultOptimalSolution,
                  kDefaultAlpha);
    }

    /// @exception std::invalid_argument if @p dim == 0, bounds are non-finite/inverted, or @p optimal / @p alpha is non-finite.
    explicit HappyCat(unsigned int dim,
                      Object lb = kDefaultLowerBound,
                      Object ub = kDefaultUpperBound,
                      Object optimal = kDefaultOptimalSolution,
                      Object alpha = kDefaultAlpha) : Problem("HappyCat")
    {
        configure(dim, lb, ub, optimal, alpha);
    }
    HappyCat(const HappyCat& rhs) = default;

    /// Preserves current bounds (falling back to defaults if empty).
    /// @exception std::invalid_argument if @p dim == 0.
    void set_dimension_of_decision_space(unsigned int dim)
    {
        if (dim == 0) {
            throw std::invalid_argument(
                "HappyCat dimension_of_decision_space must be greater than 0.");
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

    /// @exception std::invalid_argument if @p alpha is not finite.
    void set_alpha(Object alpha)
    {
        if (!std::isfinite(alpha)) {
            throw std::invalid_argument("HappyCat alpha must be finite.");
        }
        alpha_ = alpha;
    }

    Object alpha() const noexcept { return alpha_; }

    std::shared_ptr<HappyCat> clone() const
    {
        return std::dynamic_pointer_cast<HappyCat>(clone_impl());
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

        const auto alpha_config = config.get_config("alpha");
        const Object alpha = alpha_config.is_null()
                                 ? kDefaultAlpha
                                 : alpha_config.get_value<Object>();

        configure(dimension, lower_bound, upper_bound, optimal, alpha);
    }

    void evaluation_function(std::shared_ptr<Individual> individual) const override
    {
        const CoordinateSums sums = compute_coordinate_sums(*individual);
        const Object power_term =
            std::pow(sums.squared_sum - dimension_of_decision_space_, kExponentScale * alpha_);
        const Object averaged_term =
            (kQuadraticWeight * sums.squared_sum + sums.linear_sum) / dimension_of_decision_space_;
        const Object objective = power_term + averaged_term + kConstantOffset;

        individual->objectives() = objective;
        individual->set_fitness_value(objective);
    }

private:

    struct CoordinateSums
    {
        Object linear_sum;
        Object squared_sum;
    };

    CoordinateSums compute_coordinate_sums(const Individual& individual) const
    {
        Object linear_sum = 0.0;
        Object squared_sum = 0.0;
        for (unsigned int dimension = 0; dimension < dimension_of_decision_space_; ++dimension) {
            const Object variable = individual.variables(dimension);
            linear_sum += variable;
            squared_sum += variable * variable;
        }
        return { linear_sum, squared_sum };
    }

    void configure(unsigned int dimension,
                   Object lower_bound,
                   Object upper_bound,
                   Object optimal,
                   Object alpha)
    {
        if (dimension == 0) {
            throw std::invalid_argument(
                "HappyCat dimension_of_decision_space must be greater than 0.");
        }
        if (!std::isfinite(optimal)) {
            throw std::invalid_argument("HappyCat optimal_solution must be finite.");
        }
        if (!std::isfinite(alpha)) {
            throw std::invalid_argument("HappyCat alpha must be finite.");
        }
        set_decision_space(dimension, lower_bound, upper_bound);
        set_problem_kind(MIN);
        dimension_of_objective_space_ = kObjectiveDimension;
        Problem::set_optimal_solution(optimal);
        alpha_ = alpha;
    }

    Object alpha_ = kDefaultAlpha;

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<HappyCat>(*this);
    }
};

}

#endif
