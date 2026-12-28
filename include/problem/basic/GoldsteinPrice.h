#ifndef GOLDSTEIN_PRICE_H
#define GOLDSTEIN_PRICE_H

#include <memory>
#include <string>
#include "Problem.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Individual.h"

namespace adef {

/**
@brief Goldstein-Price minimization benchmark problem (1 objective).

Fixed: dimension = 2, bounds = [-2.0, 2.0], optimal_solution = 3.0.
No configurable JSON keys.
*/
class GoldsteinPrice : public Problem
{
public:

    using Object = typename Problem::Object;

    GoldsteinPrice() : Problem("Goldstein-Price")
    {
        configure_defaults();
    }
    GoldsteinPrice(const GoldsteinPrice& rhs) = default;

    std::shared_ptr<GoldsteinPrice> clone() const
    {
        return std::dynamic_pointer_cast<GoldsteinPrice>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        (void)config;
        (void)pm;
        configure_defaults();
    }

    void evaluation_function(std::shared_ptr<Individual> individual) const override
    {
        const Object first_variable = individual->variables(0);
        const Object second_variable = individual->variables(1);

        const Object objective = first_polynomial_factor(first_variable, second_variable) *
                                 second_polynomial_factor(first_variable, second_variable);

        individual->objectives() = objective;
        individual->set_fitness_value(objective);
    }

private:

    static constexpr unsigned int kDimension = 2;
    static constexpr Object kLowerBound = -2.0;
    static constexpr Object kUpperBound = 2.0;
    static constexpr Object kOptimalSolution = 3.0;
    static constexpr unsigned int kObjectiveDimension = 1;

    static Object first_polynomial_factor(Object first_variable, Object second_variable)
    {
        const Object linear_term = first_variable + second_variable + 1.0;
        const Object quadratic_term = 19.0 -
                                      14.0 * first_variable +
                                      3.0 * first_variable * first_variable -
                                      14.0 * second_variable +
                                      6.0 * first_variable * second_variable +
                                      3.0 * second_variable * second_variable;
        return 1.0 + linear_term * linear_term * quadratic_term;
    }

    static Object second_polynomial_factor(Object first_variable, Object second_variable)
    {
        const Object linear_term = 2.0 * first_variable - 3.0 * second_variable;
        const Object quadratic_term = 18.0 -
                                      32.0 * first_variable +
                                      12.0 * first_variable * first_variable +
                                      48.0 * second_variable -
                                      36.0 * first_variable * second_variable +
                                      27.0 * second_variable * second_variable;
        return 30.0 + linear_term * linear_term * quadratic_term;
    }

    void configure_defaults()
    {
        set_decision_space(kDimension, kLowerBound, kUpperBound);
        set_problem_kind(MIN);
        dimension_of_objective_space_ = kObjectiveDimension;
        set_optimal_solution(kOptimalSolution);
    }

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<GoldsteinPrice>(*this);
    }
};

}

#endif
