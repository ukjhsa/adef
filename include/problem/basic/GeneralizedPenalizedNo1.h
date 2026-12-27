#ifndef GENERALIZED_PENALIZED_NO1_H
#define GENERALIZED_PENALIZED_NO1_H

#include <memory>
#include <string>
#include <cmath>
#include <stdexcept>
#include "Problem.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Individual.h"
#include "util/math_tool.h"

namespace adef {

/**
@brief GeneralizedPenalizedNo1 function.

@par The configuration
GeneralizedPenalizedNo1 has no extra configurations.@n
It has fixed configurations:
- kind: min
- dimension_of_objective_space: 1
.
It has default configurations:
- dimension_of_decision_space: 30
- lower_bound_of_decision_space: -50.0
- upper_bound_of_decision_space: 50.0
- optimal_solution: 0.0
.
See setup() for the details.
*/
class GeneralizedPenalizedNo1 : public Problem
{
public:

/// @copydoc Problem::Object
    using Object = typename Problem::Object;

    GeneralizedPenalizedNo1() : Problem("Generalized Penalized No.1")
    {
        configure(30, -50.0, 50.0, 0.0);
    }
/**
@brief Construct a GeneralizedPenalizedNo1 problem with configurable dimension, bounds, and optimum.
@param dim Decision-space dimension (must be > 0).
@param lb Uniform decision-space lower bound (finite, <= @p ub).
@param ub Uniform decision-space upper bound (finite, >= @p lb).
@param optimal Reference optimal objective value (finite).
@exception std::invalid_argument if @p dim == 0 or bounds/optimum are invalid.
*/
    explicit GeneralizedPenalizedNo1(unsigned int dim,
                                     Object lb = -50.0,
                                     Object ub = 50.0,
                                     Object optimal = 0.0) :
        Problem("Generalized Penalized No.1")
    {
        configure(dim, lb, ub, optimal);
    }
    GeneralizedPenalizedNo1(const GeneralizedPenalizedNo1& rhs) = default;

/**
@brief Set the decision-space dimension while preserving current bounds.
@param dim Decision-space dimension (must be > 0).
@exception std::invalid_argument if @p dim == 0.
*/
    void set_dimension_of_decision_space(unsigned int dim)
    {
        if (dim == 0) {
            throw std::invalid_argument(
                "GeneralizedPenalizedNo1 dimension_of_decision_space must be greater than 0.");
        }
        const Object lb = boundaries_of_decision_space_.empty()
                              ? -50.0
                              : boundaries_of_decision_space_.front().lower_bound_;
        const Object ub = boundaries_of_decision_space_.empty()
                              ? 50.0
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
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<GeneralizedPenalizedNo1> clone() const
    {
        return std::dynamic_pointer_cast<GeneralizedPenalizedNo1>(clone_impl());
    }
/**
@brief Set up the internal states.

If GeneralizedPenalizedNo1 has the following configuration:
- dimension_of_decision_space: 30
- lower_bound_of_decision_space: -50.0
- upper_bound_of_decision_space: 50.0
- optimal_solution: 0.0
.
its configuration should be
- JSON configuration
@code
"Problem": {
    "classname" : "GeneralizedPenalizedNo1",
    "dimension_of_decision_space" : 30,
    "lower_bound_of_decision_space" : -50.0,
    "upper_bound_of_decision_space" : 50.0,
    "optimal_solution" : 0.0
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
                            -50.0 : lb_ds_config.get_value<Object>();

        auto ub_ds_config = config.get_config("upper_bound_of_decision_space");
        const auto ub_ds = ub_ds_config.is_null() ?
                            50.0 : ub_ds_config.get_value<Object>();

        auto optimal_config = config.get_config("optimal_solution");
        const auto parsed_optimal = optimal_config.is_null() ?
                                0.0 : optimal_config.get_value<Object>();

        configure(parsed_dim, lb_ds, ub_ds, parsed_optimal);
    }

    void evaluation_function(std::shared_ptr<Individual> individual) const override
    {
        Object inner = 0.0, outer = 0.0;

        Object temp_sin = std::sin(pi() * y(individual->variables(0)));
        inner += 10.0 * temp_sin * temp_sin;
        for (unsigned int idx = 0; idx < dimension_of_decision_space_ - 1; ++idx) {
            Object temp = y(individual->variables(idx)) - 1;
            Object temp_sin = std::sin(pi() * y(individual->variables(idx+1)));
            inner += temp * temp * (1.0 + 10.0 * temp_sin * temp_sin);
        }

        Object temp = y(individual->variables(dimension_of_decision_space_ - 1)) - 1;
        inner += temp * temp;

        for (unsigned int idx = 0; idx < dimension_of_decision_space_; ++idx) {
            outer += u(individual->variables(idx), 10, 100, 4);
        }

        Object sum = pi() * inner / dimension_of_decision_space_ + outer;

        individual->objectives() = sum;
        individual->set_fitness_value(sum);
    }

private:

    double y(double x) const
    {
        return 1.0 + (x + 1.0) / 4.0;
    }

    double u(double x, double a, double k, double m) const
    {
        if (x > a) {
            return k * std::pow(x - a, m);
        }
        else if (x < 0.0 - a) {
            return k * std::pow(0.0 - x - a, m);
        }
        else {
            return 0.0;
        }
    }

private:

    void configure(unsigned int dim, Object lb, Object ub, Object optimal)
    {
        if (dim == 0) {
            throw std::invalid_argument(
                "GeneralizedPenalizedNo1 dimension_of_decision_space must be greater than 0.");
        }
        if (!std::isfinite(optimal)) {
            throw std::invalid_argument(
                "GeneralizedPenalizedNo1 optimal_solution must be finite.");
        }
        set_decision_space(dim, lb, ub);
        set_problem_kind(MIN);
        dimension_of_objective_space_ = 1;
        Problem::set_optimal_solution(optimal);
    }

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<GeneralizedPenalizedNo1>(*this);
    }
};

}

#endif
