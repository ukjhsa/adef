#ifndef HARTMAN_NO2_H
#define HARTMAN_NO2_H

#include <memory>
#include <string>
#include <cmath>
#include <array>
#include "Problem.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Individual.h"

namespace adef {

/**
@brief Hartman No.2 minimization benchmark problem (1 objective).

Fixed: dimension = 6, bounds = [0.0, 1.0], optimal_solution = -3.32.
No configurable JSON keys.

@note optimal_solution is fixed at -3.32 rather than the exact -3.32236801141551
      so standard benchmark success-error thresholds remain solvable.
*/
class HartmanNo2 : public Problem
{
public:

    using Object = typename Problem::Object;

    HartmanNo2() : Problem("Hartman No.2")
    {
        configure_defaults();
    }
    HartmanNo2(const HartmanNo2& rhs) = default;

    std::shared_ptr<HartmanNo2> clone() const
    {
        return std::dynamic_pointer_cast<HartmanNo2>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        (void)config;
        (void)pm;
        configure_defaults();
    }

    void evaluation_function(std::shared_ptr<Individual> individual) const override
    {
        Object exponential_sum = 0.0;
        for (unsigned int term = 0; term < kTermCount; ++term) {
            const Object exponent =
                weighted_squared_distance(*individual, kWeightMatrix[term], kShiftMatrix[term]);
            exponential_sum += kTermCoefficients[term] * std::exp(0.0 - exponent);
        }

        const Object objective = 0.0 - exponential_sum;
        individual->objectives() = objective;
        individual->set_fitness_value(objective);
    }

private:

    static constexpr unsigned int kDimension = 6;
    static constexpr unsigned int kTermCount = 4;
    static constexpr Object kLowerBound = 0.0;
    static constexpr Object kUpperBound = 1.0;
    static constexpr Object kOptimalSolution = -3.32;
    static constexpr unsigned int kObjectiveDimension = 1;

    static constexpr std::array<std::array<Object, kDimension>, kTermCount> kWeightMatrix = {{
        {{10.0, 3.0, 17.0, 3.5, 1.7, 8.0}},
        {{0.05, 10.0, 17.0, 0.1, 8.0, 14.0}},
        {{3.0, 3.5, 1.7, 10.0, 17.0, 8.0}},
        {{17.0, 8.0, 0.05, 10.0, 0.1, 14.0}}
    }};

    static constexpr std::array<std::array<Object, kDimension>, kTermCount> kShiftMatrix = {{
        {{0.1312, 0.1696, 0.5569, 0.0124, 0.8283, 0.5886}},
        {{0.2329, 0.4135, 0.8307, 0.3736, 0.1004, 0.9991}},
        {{0.2348, 0.1415, 0.3522, 0.2883, 0.3047, 0.665}},
        {{0.4047, 0.8828, 0.8732, 0.5743, 0.1091, 0.0381}}
    }};

    static constexpr std::array<Object, kTermCount> kTermCoefficients = {{
        1.0, 1.2, 3.0, 3.2
    }};

    static Object weighted_squared_distance(const Individual& individual,
                                            const std::array<Object, kDimension>& weights,
                                            const std::array<Object, kDimension>& shifts)
    {
        Object distance = 0.0;
        for (unsigned int dimension = 0; dimension < kDimension; ++dimension) {
            const Object shifted = individual.variables(dimension) - shifts[dimension];
            distance += weights[dimension] * shifted * shifted;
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
        return std::make_shared<HartmanNo2>(*this);
    }
};

}

#endif
