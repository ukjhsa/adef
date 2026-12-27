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
@brief HappyCat function.

@par The configuration
HappyCat has extra configurations:
- member (optional)
    - name: "alpha"
    - value: @c double
.
It has fixed configurations:
- kind: min
- dimension_of_objective_space: 1
.
It has default configurations:
- dimension_of_decision_space: 30
- lower_bound_of_decision_space: -100.0
- upper_bound_of_decision_space: 100.0
- optimal_solution: 0.0
- alpha: 0.125
.
See setup() for the details.

@sa HGBat
*/
class HappyCat : public Problem
{
public:

/// @copydoc Problem::Object
    using Object = typename Problem::Object;

    HappyCat() : Problem("HappyCat")
    {
        configure(30, -100.0, 100.0, 0.0, 0.125);
    }
/**
@brief Construct a HappyCat problem with configurable dimension, bounds, optimum, and alpha.
@param dim Decision-space dimension (must be > 0).
@param lb Uniform decision-space lower bound (finite, <= @p ub).
@param ub Uniform decision-space upper bound (finite, >= @p lb).
@param optimal Reference optimal objective value (finite).
@param alpha Exponent parameter (finite, default 0.125).
@exception std::invalid_argument if @p dim == 0 or bounds/optimum/alpha are invalid.
*/
    explicit HappyCat(unsigned int dim,
                      Object lb = -100.0,
                      Object ub = 100.0,
                      Object optimal = 0.0,
                      Object alpha = 0.125) : Problem("HappyCat")
    {
        configure(dim, lb, ub, optimal, alpha);
    }
    HappyCat(const HappyCat& rhs) = default;

/**
@brief Set the decision-space dimension while preserving current bounds.
@param dim Decision-space dimension (must be > 0).
@exception std::invalid_argument if @p dim == 0.
*/
    void set_dimension_of_decision_space(unsigned int dim)
    {
        if (dim == 0) {
            throw std::invalid_argument(
                "HappyCat dimension_of_decision_space must be greater than 0.");
        }
        const Object lb = boundaries_of_decision_space_.empty()
                              ? -100.0
                              : boundaries_of_decision_space_.front().lower_bound_;
        const Object ub = boundaries_of_decision_space_.empty()
                              ? 100.0
                              : boundaries_of_decision_space_.front().upper_bound_;
        set_decision_space(dim, lb, ub);
    }
/**
@brief Set uniform decision-space bounds while preserving current dimension.
@param lower_bound Uniform lower bound (finite, <= @p upper_bound).
@param upper_bound Uniform upper bound (finite, >= @p lower_bound).
@exception std::invalid_argument if bounds are non-finite or inverted.
*/
    void set_decision_space_bounds(Object lower_bound, Object upper_bound)
    {
        set_decision_space(dimension_of_decision_space_, lower_bound, upper_bound);
    }
/**
@brief Set the reference optimal solution value.
@param optimal Finite optimal objective value.
@exception std::invalid_argument if @p optimal is not finite.
*/
    void set_optimal_solution(Object optimal)
    {
        Problem::set_optimal_solution(optimal);
    }
/**
@brief Set the @c alpha exponent parameter.
@param alpha Finite exponent value.
@exception std::invalid_argument if @p alpha is not finite.
*/
    void set_alpha(Object alpha)
    {
        if (!std::isfinite(alpha)) {
            throw std::invalid_argument("HappyCat alpha must be finite.");
        }
        alpha_ = alpha;
    }
/**
@brief Return the @c alpha exponent parameter.
*/
    Object alpha() const noexcept { return alpha_; }

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<HappyCat> clone() const
    {
        return std::dynamic_pointer_cast<HappyCat>(clone_impl());
    }
/**
@brief Set up the internal states.

If HappyCat has the following configuration:
- dimension_of_decision_space: 30
- lower_bound_of_decision_space: -100.0
- upper_bound_of_decision_space: 100.0
- optimal_solution: 0.0
- alpha: 0.125
.
its configuration should be
- JSON configuration
@code
"Problem": {
    "classname" : "HappyCat",
    "dimension_of_decision_space" : 30,
    "lower_bound_of_decision_space" : -100.0,
    "upper_bound_of_decision_space" : 100.0,
    "optimal_solution" : 0.0,
    "alpha" : 0.125
}
@endcode
.
*/
    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        (void)pm;

        auto dim_ds_config = config.get_config("dimension_of_decision_space");
        const unsigned int parsed_dim = dim_ds_config.is_null() ?
                                        30 : dim_ds_config.get_uint_value();

        auto lb_ds_config = config.get_config("lower_bound_of_decision_space");
        const auto lb_ds = lb_ds_config.is_null() ?
                            -100.0 : lb_ds_config.get_value<Object>();

        auto ub_ds_config = config.get_config("upper_bound_of_decision_space");
        const auto ub_ds = ub_ds_config.is_null() ?
                            100.0 : ub_ds_config.get_value<Object>();

        auto optimal_config = config.get_config("optimal_solution");
        const auto parsed_optimal = optimal_config.is_null() ?
                                0.0 : optimal_config.get_value<Object>();

        auto alpha_config = config.get_config("alpha");
        const auto parsed_alpha = alpha_config.is_null() ?
                                0.125 : alpha_config.get_value<Object>();

        configure(parsed_dim, lb_ds, ub_ds, parsed_optimal, parsed_alpha);
    }

    void evaluation_function(std::shared_ptr<Individual> individual) const override
    {
        Object sum = 0.0, sum_square = 0.0;
        for (unsigned int idx = 0; idx < dimension_of_decision_space_; ++idx) {
            Object ind_i = individual->variables(idx);

            sum += ind_i;
            sum_square += ind_i * ind_i;
        }
        Object result = std::pow(sum_square - dimension_of_decision_space_,
                                 2 * alpha_) +
                        (0.5*sum_square + sum) / dimension_of_decision_space_ +
                        0.5;

        individual->objectives() = result;
        individual->set_fitness_value(result);
    }

private:

    void configure(unsigned int dim,
                   Object lb,
                   Object ub,
                   Object optimal,
                   Object alpha)
    {
        if (dim == 0) {
            throw std::invalid_argument(
                "HappyCat dimension_of_decision_space must be greater than 0.");
        }
        if (!std::isfinite(optimal)) {
            throw std::invalid_argument("HappyCat optimal_solution must be finite.");
        }
        if (!std::isfinite(alpha)) {
            throw std::invalid_argument("HappyCat alpha must be finite.");
        }
        set_decision_space(dim, lb, ub);
        set_problem_kind(MIN);
        dimension_of_objective_space_ = 1;
        Problem::set_optimal_solution(optimal);
        alpha_ = alpha;
    }

    Object alpha_ = 0.125;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<HappyCat>(*this);
    }
};

}

#endif // HAPPYCAT_H
