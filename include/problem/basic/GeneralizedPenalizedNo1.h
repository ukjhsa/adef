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
@brief Generalized Penalized No.1 minimization benchmark problem (1 objective).

Defaults: dimension = 30, bounds = [-50.0, 50.0], optimal_solution = 0.0.
JSON keys (all optional): @c dimension_of_decision_space,
@c lower_bound_of_decision_space, @c upper_bound_of_decision_space,
@c optimal_solution.
*/
class GeneralizedPenalizedNo1 : public Problem
{
private:

    static constexpr unsigned int kDefaultDimension = 30;
    static constexpr Problem::Object kDefaultLowerBound = -50.0;
    static constexpr Problem::Object kDefaultUpperBound = 50.0;
    static constexpr Problem::Object kDefaultOptimalSolution = 0.0;
    static constexpr unsigned int kObjectiveDimension = 1;
    static constexpr Problem::Object kTransformDivisor = 4.0;
    static constexpr Problem::Object kSineTermWeight = 10.0;
    static constexpr Problem::Object kPenaltyThreshold = 10.0;
    static constexpr Problem::Object kPenaltyMultiplier = 100.0;
    static constexpr Problem::Object kPenaltyExponent = 4.0;

public:

    using Object = typename Problem::Object;

    GeneralizedPenalizedNo1() : Problem("Generalized Penalized No.1")
    {
        configure(kDefaultDimension,
                  kDefaultLowerBound,
                  kDefaultUpperBound,
                  kDefaultOptimalSolution);
    }

    /// @exception std::invalid_argument if @p dim == 0, bounds are non-finite/inverted, or @p optimal is non-finite.
    explicit GeneralizedPenalizedNo1(unsigned int dim,
                                     Object lb = kDefaultLowerBound,
                                     Object ub = kDefaultUpperBound,
                                     Object optimal = kDefaultOptimalSolution) :
        Problem("Generalized Penalized No.1")
    {
        configure(dim, lb, ub, optimal);
    }
    GeneralizedPenalizedNo1(const GeneralizedPenalizedNo1& rhs) = default;

    /// Preserves current bounds (falling back to defaults if empty).
    /// @exception std::invalid_argument if @p dim == 0.
    void set_dimension_of_decision_space(unsigned int dim)
    {
        if (dim == 0) {
            throw std::invalid_argument(
                "GeneralizedPenalizedNo1 dimension_of_decision_space must be greater than 0.");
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

    std::shared_ptr<GeneralizedPenalizedNo1> clone() const
    {
        return std::dynamic_pointer_cast<GeneralizedPenalizedNo1>(clone_impl());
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
        const Object periodic_term = compute_periodic_term(*individual);
        const Object penalty_sum = compute_penalty_sum(*individual);
        const Object objective = pi() * periodic_term / dimension_of_decision_space_ + penalty_sum;

        individual->objectives() = objective;
        individual->set_fitness_value(objective);
    }

private:

    static Object transformed_variable(Object variable)
    {
        return 1.0 + (variable + 1.0) / kTransformDivisor;
    }

    static Object boundary_penalty(Object variable,
                                   Object threshold,
                                   Object multiplier,
                                   Object exponent)
    {
        if (variable > threshold) {
            return multiplier * std::pow(variable - threshold, exponent);
        }
        if (variable < 0.0 - threshold) {
            return multiplier * std::pow(0.0 - variable - threshold, exponent);
        }
        return 0.0;
    }

    Object compute_periodic_term(const Individual& individual) const
    {
        Object periodic_sum = 0.0;

        const Object initial_sine = std::sin(pi() * transformed_variable(individual.variables(0)));
        periodic_sum += kSineTermWeight * initial_sine * initial_sine;
        for (unsigned int dimension = 0; dimension < dimension_of_decision_space_ - 1; ++dimension) {
            const Object shifted_variable =
                transformed_variable(individual.variables(dimension)) - 1.0;
            const Object next_sine =
                std::sin(pi() * transformed_variable(individual.variables(dimension + 1)));
            periodic_sum += shifted_variable * shifted_variable *
                            (1.0 + kSineTermWeight * next_sine * next_sine);
        }

        const Object terminal_shifted =
            transformed_variable(individual.variables(dimension_of_decision_space_ - 1)) - 1.0;
        periodic_sum += terminal_shifted * terminal_shifted;
        return periodic_sum;
    }

    Object compute_penalty_sum(const Individual& individual) const
    {
        Object penalty_sum = 0.0;
        for (unsigned int dimension = 0; dimension < dimension_of_decision_space_; ++dimension) {
            penalty_sum += boundary_penalty(individual.variables(dimension),
                                            kPenaltyThreshold,
                                            kPenaltyMultiplier,
                                            kPenaltyExponent);
        }
        return penalty_sum;
    }

    void configure(unsigned int dimension, Object lower_bound, Object upper_bound, Object optimal)
    {
        if (dimension == 0) {
            throw std::invalid_argument(
                "GeneralizedPenalizedNo1 dimension_of_decision_space must be greater than 0.");
        }
        if (!std::isfinite(optimal)) {
            throw std::invalid_argument(
                "GeneralizedPenalizedNo1 optimal_solution must be finite.");
        }
        set_decision_space(dimension, lower_bound, upper_bound);
        set_problem_kind(MIN);
        dimension_of_objective_space_ = kObjectiveDimension;
        Problem::set_optimal_solution(optimal);
    }

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<GeneralizedPenalizedNo1>(*this);
    }
};

}

#endif
