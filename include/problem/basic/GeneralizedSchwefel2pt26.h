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
@brief Generalized Schwefel 2.26 minimization benchmark problem (1 objective).

Defaults: dimension = 30, bounds = [-500.0, 500.0],
optimal_solution = -418.982887272433799807913601398 * dimension.
JSON keys (all optional): @c dimension_of_decision_space,
@c lower_bound_of_decision_space, @c upper_bound_of_decision_space,
@c optimal_solution.
*/
class GeneralizedSchwefel2pt26 : public Problem
{
private:

    static constexpr unsigned int kDefaultDimension = 30;
    static constexpr Problem::Object kDefaultLowerBound = -500.0;
    static constexpr Problem::Object kDefaultUpperBound = 500.0;
    static constexpr unsigned int kObjectiveDimension = 1;
    static constexpr Problem::Object kOptimalPerDimension =
        -418.982887272433799807913601398;

public:

    using Object = typename Problem::Object;

    GeneralizedSchwefel2pt26() : Problem("Generalized Schwefel 2.26")
    {
        configure(kDefaultDimension, kDefaultLowerBound, kDefaultUpperBound, std::nullopt);
    }

    /// When @p optimal is @c std::nullopt, optimal_solution() scales dynamically with @p dim.
    /// @exception std::invalid_argument if @p dim == 0, bounds are non-finite/inverted, or resolved optimum is non-finite.
    explicit GeneralizedSchwefel2pt26(
        unsigned int dim,
        Object lb = kDefaultLowerBound,
        Object ub = kDefaultUpperBound,
        std::optional<Object> optimal = std::nullopt) :
        Problem("Generalized Schwefel 2.26")
    {
        configure(dim, lb, ub, optimal);
    }
    GeneralizedSchwefel2pt26(const GeneralizedSchwefel2pt26& rhs) = default;

    /// Preserves current bounds and updates optimal_solution() dynamically unless a custom optimum was set.
    /// @exception std::invalid_argument if @p dim == 0.
    void set_dimension_of_decision_space(unsigned int dim)
    {
        if (dim == 0) {
            throw std::invalid_argument(
                "GeneralizedSchwefel2pt26 dimension_of_decision_space must be greater than 0.");
        }
        const Object lower_bound = boundaries_of_decision_space_.empty()
                                       ? kDefaultLowerBound
                                       : boundaries_of_decision_space_.front().lower_bound_;
        const Object upper_bound = boundaries_of_decision_space_.empty()
                                       ? kDefaultUpperBound
                                       : boundaries_of_decision_space_.front().upper_bound_;
        set_decision_space(dim, lower_bound, upper_bound);
        if (!has_custom_optimal_) {
            Problem::set_optimal_solution(kOptimalPerDimension * dim);
        }
    }

    /// @exception std::invalid_argument if bounds are non-finite or inverted.
    void set_decision_space_bounds(Object lower_bound, Object upper_bound)
    {
        set_decision_space(dimension_of_decision_space_, lower_bound, upper_bound);
    }

    /// Disables dynamic optimal_solution() scaling on subsequent dimension changes.
    /// @exception std::invalid_argument if @p optimal is not finite.
    void set_optimal_solution(Object optimal)
    {
        Problem::set_optimal_solution(optimal);
        has_custom_optimal_ = true;
    }

    std::shared_ptr<GeneralizedSchwefel2pt26> clone() const
    {
        return std::dynamic_pointer_cast<GeneralizedSchwefel2pt26>(clone_impl());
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
        const std::optional<Object> optimal =
            optimal_config.is_null()
                ? std::nullopt
                : std::optional<Object>(optimal_config.get_value<Object>());

        configure(dimension, lower_bound, upper_bound, optimal);
    }

    void evaluation_function(std::shared_ptr<Individual> individual) const override
    {
        Object objective = 0.0;
        for (unsigned int dimension = 0; dimension < dimension_of_decision_space_; ++dimension) {
            const Object variable = individual->variables(dimension);
            objective -= variable * std::sin(std::sqrt(std::abs(variable)));
        }
        individual->objectives() = objective;
        individual->set_fitness_value(objective);
    }

private:

    void configure(unsigned int dimension,
                   Object lower_bound,
                   Object upper_bound,
                   std::optional<Object> optimal)
    {
        if (dimension == 0) {
            throw std::invalid_argument(
                "GeneralizedSchwefel2pt26 dimension_of_decision_space must be greater than 0.");
        }
        const Object resolved_optimal =
            optimal.has_value() ? *optimal : (kOptimalPerDimension * dimension);
        if (!std::isfinite(resolved_optimal)) {
            throw std::invalid_argument(
                "GeneralizedSchwefel2pt26 optimal_solution must be finite.");
        }
        set_decision_space(dimension, lower_bound, upper_bound);
        set_problem_kind(MIN);
        dimension_of_objective_space_ = kObjectiveDimension;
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
