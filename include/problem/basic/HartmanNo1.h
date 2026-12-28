#ifndef HARTMAN_NO1_H
#define HARTMAN_NO1_H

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
@brief Hartman No.1 minimization benchmark problem (1 objective).

Fixed: dimension = 3, bounds = [0.0, 1.0], optimal_solution = -3.86278214782076.
No configurable JSON keys.
*/
class HartmanNo1 : public Problem
{
public:

    using Object = typename Problem::Object;

    HartmanNo1() : Problem("Hartman No.1")
    {
        configure_defaults();
    }
    HartmanNo1(const HartmanNo1& rhs) = default;

    std::shared_ptr<HartmanNo1> clone() const
    {
        return std::dynamic_pointer_cast<HartmanNo1>(clone_impl());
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

    static constexpr unsigned int kDimension = 3;
    static constexpr unsigned int kTermCount = 4;
    static constexpr Object kLowerBound = 0.0;
    static constexpr Object kUpperBound = 1.0;
    static constexpr Object kOptimalSolution = -3.86278214782076;
    static constexpr unsigned int kObjectiveDimension = 1;

    static constexpr std::array<std::array<Object, kDimension>, kTermCount> kWeightMatrix = {{
        {{3.0, 10.0, 30.0}},
        {{0.1, 10.0, 35.0}},
        {{3.0, 10.0, 30.0}},
        {{0.1, 10.0, 35.0}}
    }};

    static constexpr std::array<std::array<Object, kDimension>, kTermCount> kShiftMatrix = {{
        {{0.3689, 0.117, 0.2673}},
        {{0.4699, 0.4387, 0.747}},
        {{0.1091, 0.8732, 0.5547}},
        {{0.03815, 0.5743, 0.8828}}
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
        return std::make_shared<HartmanNo1>(*this);
    }
};

}

#endif
