#ifndef KOWALIK_H
#define KOWALIK_H

#include <memory>
#include <string>
#include <array>
#include "Problem.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Individual.h"

namespace adef {

/**
@brief Kowalik minimization benchmark problem (1 objective).

Fixed: dimension = 4, bounds = [-5.0, 5.0], optimal_solution = 0.0003075.
No configurable JSON keys.
*/
class Kowalik : public Problem
{
public:

    using Object = typename Problem::Object;

    Kowalik() : Problem("Kowalik")
    {
        configure_defaults();
    }
    Kowalik(const Kowalik& rhs) = default;

    std::shared_ptr<Kowalik> clone() const
    {
        return std::dynamic_pointer_cast<Kowalik>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        (void)config;
        (void)pm;
        configure_defaults();
    }

    void evaluation_function(std::shared_ptr<Individual> individual) const override
    {
        Object objective = 0.0;
        for (unsigned int sample = 0; sample < kSampleCount; ++sample) {
            const Object residual = sample_residual(
                *individual, kTargetValues[sample], kReciprocalInputs[sample]);
            objective += residual * residual;
        }
        individual->objectives() = objective;
        individual->set_fitness_value(objective);
    }

private:

    static constexpr unsigned int kDimension = 4;
    static constexpr Object kLowerBound = -5.0;
    static constexpr Object kUpperBound = 5.0;
    static constexpr Object kOptimalSolution = 0.0003075;
    static constexpr unsigned int kObjectiveDimension = 1;
    static constexpr unsigned int kSampleCount = 11;

    static constexpr std::array<Object, kSampleCount> kTargetValues = {{
        0.1957, 0.1947, 0.1735, 0.16, 0.0844, 0.0627,
        0.0456, 0.0342, 0.0323, 0.0235, 0.0246
    }};

    static constexpr std::array<Object, kSampleCount> kReciprocalInputs = {{
        1.0 / 0.25, 1.0 / 0.5, 1.0 / 1.0, 1.0 / 2.0, 1.0 / 4.0, 1.0 / 6.0,
        1.0 / 8.0, 1.0 / 10.0, 1.0 / 12.0, 1.0 / 14.0, 1.0 / 16.0
    }};

    static Object sample_residual(const Individual& individual,
                                  Object target,
                                  Object reciprocal_input)
    {
        const Object numerator = individual.variables(0) *
                                 (reciprocal_input * reciprocal_input +
                                  reciprocal_input * individual.variables(1));
        const Object denominator = reciprocal_input * reciprocal_input +
                                   reciprocal_input * individual.variables(2) +
                                   individual.variables(3);
        return target - numerator / denominator;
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
        return std::make_shared<Kowalik>(*this);
    }
};

}

#endif
