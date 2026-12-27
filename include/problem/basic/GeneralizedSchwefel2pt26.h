#ifndef GENERALIZED_SCHWEFEL_2PT26_H
#define GENERALIZED_SCHWEFEL_2PT26_H

#include <memory>
#include <optional>
#include <string>
#include <cmath>
#include <stdexcept>
#include "Problem.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Individual.h"

namespace adef {

/**
@brief GeneralizedSchwefel2pt26 function.

@par The configuration
GeneralizedSchwefel2pt26 has no extra configurations.@n
It has fixed configurations:
- kind: min
- dimension_of_objective_space: 1
.
It has default configurations:
- dimension_of_decision_space: 30
- lower_bound_of_decision_space: -500.0
- upper_bound_of_decision_space: 500.0
- optimal_solution: -418.982887272433799807913601398 * dimension_of_decision_space
.
See setup() for the details.
*/
class GeneralizedSchwefel2pt26 : public Problem
{
public:

/// @copydoc Problem::Object
    using Object = typename Problem::Object;

    GeneralizedSchwefel2pt26() : Problem("Generalized Schwefel 2.26")
    {
        configure(30, -500.0, 500.0, std::nullopt);
    }
/**
@brief Construct a GeneralizedSchwefel2pt26 problem with configurable dimension,
       bounds, and optional optimum.
@param dim Decision-space dimension (must be > 0).
@param lb Uniform decision-space lower bound (finite, <= @p ub).
@param ub Uniform decision-space upper bound (finite, >= @p lb).
@param optimal Optional reference optimal objective value; when omitted
       (@c std::nullopt), computed dynamically as
       @c -418.982887272433799807913601398 * dim.
@exception std::invalid_argument if @p dim == 0 or bounds/optimum are invalid.
*/
    explicit GeneralizedSchwefel2pt26(
        unsigned int dim,
        Object lb = -500.0,
        Object ub = 500.0,
        std::optional<Object> optimal = std::nullopt) :
        Problem("Generalized Schwefel 2.26")
    {
        configure(dim, lb, ub, optimal);
    }
    GeneralizedSchwefel2pt26(const GeneralizedSchwefel2pt26& rhs) = default;

/**
@brief Set the decision-space dimension while preserving current bounds.

When no custom optimal solution has been explicitly configured, updates
optimal_solution() dynamically to @c -418.982887272433799807913601398 * dim.
@param dim Decision-space dimension (must be > 0).
@exception std::invalid_argument if @p dim == 0.
*/
    void set_dimension_of_decision_space(unsigned int dim)
    {
        if (dim == 0) {
            throw std::invalid_argument(
                "GeneralizedSchwefel2pt26 dimension_of_decision_space must be greater than 0.");
        }
        const Object lb = boundaries_of_decision_space_.empty()
                              ? -500.0
                              : boundaries_of_decision_space_.front().lower_bound_;
        const Object ub = boundaries_of_decision_space_.empty()
                              ? 500.0
                              : boundaries_of_decision_space_.front().upper_bound_;
        set_decision_space(dim, lb, ub);
        if (!has_custom_optimal_) {
            Problem::set_optimal_solution(kOptimalPerDimension * dim);
        }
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
@brief Set an explicit reference optimal solution value.
@param optimal Finite optimal objective value.
@exception std::invalid_argument if @p optimal is not finite.
*/
    void set_optimal_solution(Object optimal)
    {
        Problem::set_optimal_solution(optimal);
        has_custom_optimal_ = true;
    }

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<GeneralizedSchwefel2pt26> clone() const
    {
        return std::dynamic_pointer_cast<GeneralizedSchwefel2pt26>(clone_impl());
    }
/**
@brief Set up the internal states.

If GeneralizedSchwefel2pt26 has the following configuration:
- dimension_of_decision_space: 30
- lower_bound_of_decision_space: -500.0
- upper_bound_of_decision_space: 500.0
- optimal_solution: -12569.5
.
its configuration should be
- JSON configuration
@code
"Problem": {
    "classname" : "GeneralizedSchwefel2pt26",
    "dimension_of_decision_space" : 30,
    "lower_bound_of_decision_space" : -500.0,
    "upper_bound_of_decision_space" : 500.0,
    "optimal_solution" : -12569.5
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
                            -500.0 : lb_ds_config.get_value<Object>();

        auto ub_ds_config = config.get_config("upper_bound_of_decision_space");
        const auto ub_ds = ub_ds_config.is_null() ?
                            500.0 : ub_ds_config.get_value<Object>();

        auto optimal_config = config.get_config("optimal_solution");
        const std::optional<Object> parsed_optimal =
            optimal_config.is_null()
                ? std::nullopt
                : std::optional<Object>(optimal_config.get_value<Object>());

        configure(parsed_dim, lb_ds, ub_ds, parsed_optimal);
    }

    void evaluation_function(std::shared_ptr<Individual> individual) const override
    {
        Object sum = 0.0;
        for (unsigned int idx = 0; idx < dimension_of_decision_space_; ++idx) {
            Object ind_i = individual->variables(idx);
            sum -= ind_i * std::sin(std::sqrt(std::abs(ind_i)));
        }
        individual->objectives() = sum;
        individual->set_fitness_value(sum);
    }

private:

    static constexpr Object kOptimalPerDimension =
        -418.982887272433799807913601398;

    void configure(unsigned int dim,
                   Object lb,
                   Object ub,
                   std::optional<Object> optimal)
    {
        if (dim == 0) {
            throw std::invalid_argument(
                "GeneralizedSchwefel2pt26 dimension_of_decision_space must be greater than 0.");
        }
        const Object resolved_optimal =
            optimal.has_value() ? *optimal : (kOptimalPerDimension * dim);
        if (!std::isfinite(resolved_optimal)) {
            throw std::invalid_argument(
                "GeneralizedSchwefel2pt26 optimal_solution must be finite.");
        }
        set_decision_space(dim, lb, ub);
        set_problem_kind(MIN);
        dimension_of_objective_space_ = 1;
        Problem::set_optimal_solution(resolved_optimal);
        has_custom_optimal_ = optimal.has_value();
    }

    bool has_custom_optimal_ = false;

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<GeneralizedSchwefel2pt26>(*this);
    }
};

}

#endif
