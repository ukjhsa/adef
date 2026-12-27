#ifndef SIX_HUMP_CAMEL_BACK_H
#define SIX_HUMP_CAMEL_BACK_H

#include <memory>
#include <string>
#include "Problem.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Individual.h"

namespace adef {

/**
@brief Six-Hump Camel-Back minimization benchmark problem (1 objective).

Fixed: dimension = 2, bounds = [-5.0, 5.0],
optimal_solution = -1.031628453489877. No configurable JSON keys.
*/
class SixHumpCamelBack : public Problem
{
public:

    using Object = typename Problem::Object;

    SixHumpCamelBack() : Problem("Six-Hump Camel-Back")
    {
        configure_defaults();
    }
    SixHumpCamelBack(const SixHumpCamelBack& rhs) = default;

    std::shared_ptr<SixHumpCamelBack> clone() const
    {
        return std::dynamic_pointer_cast<SixHumpCamelBack>(clone_impl());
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

        const Object objective =
            kFirstQuadraticCoeff * first_variable * first_variable -
            kFirstQuarticCoeff * first_variable * first_variable * first_variable * first_variable +
            first_variable * first_variable * first_variable * first_variable * first_variable *
                first_variable / kFirstSexticDivisor +
            first_variable * second_variable -
            kSecondQuadraticCoeff * second_variable * second_variable +
            kSecondQuarticCoeff * second_variable * second_variable * second_variable *
                second_variable;

        individual->objectives() = objective;
        individual->set_fitness_value(objective);
    }

private:

    static constexpr unsigned int kDimension = 2;
    static constexpr Object kLowerBound = -5.0;
    static constexpr Object kUpperBound = 5.0;
    static constexpr Object kOptimalSolution = -1.031628453489877;
    static constexpr unsigned int kObjectiveDimension = 1;
    static constexpr Object kFirstQuadraticCoeff = 4.0;
    static constexpr Object kFirstQuarticCoeff = 2.1;
    static constexpr Object kFirstSexticDivisor = 3.0;
    static constexpr Object kSecondQuadraticCoeff = 4.0;
    static constexpr Object kSecondQuarticCoeff = 4.0;

    void configure_defaults()
    {
        set_decision_space(kDimension, kLowerBound, kUpperBound);
        set_problem_kind(MIN);
        dimension_of_objective_space_ = kObjectiveDimension;
        set_optimal_solution(kOptimalSolution);
    }

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<SixHumpCamelBack>(*this);
    }
};

}

#endif
