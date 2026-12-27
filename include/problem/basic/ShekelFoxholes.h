#ifndef SHEKEL_FOXHOLES_H
#define SHEKEL_FOXHOLES_H

#include <memory>
#include <string>
#include <array>
#include "Problem.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Individual.h"

namespace adef {

/**
@brief Shekel Foxholes minimization benchmark problem (1 objective).

Fixed: dimension = 2, bounds = [-65.536, 65.536], optimal_solution = 0.998004.
No configurable JSON keys.
*/
class ShekelFoxholes : public Problem
{
public:

    using Object = typename Problem::Object;

    ShekelFoxholes() : Problem("Shekel Foxholes")
    {
        configure_defaults();
    }
    ShekelFoxholes(const ShekelFoxholes& rhs) = default;

    std::shared_ptr<ShekelFoxholes> clone() const
    {
        return std::dynamic_pointer_cast<ShekelFoxholes>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        (void)config;
        (void)pm;
        configure_defaults();
    }

    void evaluation_function(std::shared_ptr<Individual> individual) const override
    {
        Object reciprocal_sum = 0.0;
        for (unsigned int hole = 0; hole < kHoleCount; ++hole) {
            const Object distance = sixth_power_distance_to_hole(*individual, hole);
            reciprocal_sum += 1.0 / ((hole + 1.0) + distance);
        }
        const Object objective = 1.0 / (kBaseOffset + reciprocal_sum);

        individual->objectives() = objective;
        individual->set_fitness_value(objective);
    }

private:

    static constexpr unsigned int kDimension = 2;
    static constexpr unsigned int kHoleCount = 25;
    static constexpr Object kLowerBound = -65.536;
    static constexpr Object kUpperBound = 65.536;
    static constexpr Object kOptimalSolution = 0.998004;
    static constexpr unsigned int kObjectiveDimension = 1;
    static constexpr Object kBaseOffset = 0.002;

    static constexpr std::array<std::array<Object, kHoleCount>, kDimension> kHoleCoordinates = {{
        {{-32.0, -16.0, 0.0, 16.0, 32.0, -32.0, -16.0, 0.0, 16.0, 32.0,
          -32.0, -16.0, 0.0, 16.0, 32.0, -32.0, -16.0, 0.0, 16.0, 32.0,
          -32.0, -16.0, 0.0, 16.0, 32.0}},
        {{-32.0, -32.0, -32.0, -32.0, -32.0,
          -16.0, -16.0, -16.0, -16.0, -16.0,
          0.0, 0.0, 0.0, 0.0, 0.0,
          16.0, 16.0, 16.0, 16.0, 16.0,
          32.0, 32.0, 32.0, 32.0, 32.0}}
    }};

    static Object sixth_power_distance_to_hole(const Individual& individual,
                                               unsigned int hole_index)
    {
        Object distance = 0.0;
        for (unsigned int dimension = 0; dimension < kDimension; ++dimension) {
            const Object delta =
                individual.variables(dimension) - kHoleCoordinates[dimension][hole_index];
            distance += delta * delta * delta * delta * delta * delta;
        }
        return distance;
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
        return std::make_shared<ShekelFoxholes>(*this);
    }
};

}

#endif
