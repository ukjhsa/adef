#ifndef SHEKEL_NO3_H
#define SHEKEL_NO3_H

#include <memory>
#include <string>
#include <array>
#include "Problem.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Individual.h"

namespace adef {

/**
@brief Shekel No.3 minimization benchmark problem (1 objective, 10 terms).

Fixed: dimension = 4, bounds = [0.0, 10.0], optimal_solution = -10.5364.
No configurable JSON keys.
*/
class ShekelNo3 : public Problem
{
public:

    using Object = typename Problem::Object;

    ShekelNo3() : Problem("Shekel No.3")
    {
        configure_defaults();
    }
    ShekelNo3(const ShekelNo3& rhs) = default;

    std::shared_ptr<ShekelNo3> clone() const
    {
        return std::dynamic_pointer_cast<ShekelNo3>(clone_impl());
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
        for (unsigned int term = 0; term < kTermCount; ++term) {
            const Object denominator =
                squared_distance_to_shift(*individual, kShiftVectors[term]) +
                kOffsetCoefficients[term];
            reciprocal_sum += 1.0 / denominator;
        }

        const Object objective = 0.0 - reciprocal_sum;
        individual->objectives() = objective;
        individual->set_fitness_value(objective);
    }

private:

    static constexpr unsigned int kTermCount = 10;
    static constexpr unsigned int kDimension = 4;
    static constexpr Object kLowerBound = 0.0;
    static constexpr Object kUpperBound = 10.0;
    static constexpr Object kOptimalSolution = -10.5364;
    static constexpr unsigned int kObjectiveDimension = 1;

    static constexpr std::array<std::array<Object, kDimension>, kTermCount> kShiftVectors = {{
        {{4.0, 4.0, 4.0, 4.0}},
        {{1.0, 1.0, 1.0, 1.0}},
        {{8.0, 8.0, 8.0, 8.0}},
        {{6.0, 6.0, 6.0, 6.0}},
        {{3.0, 7.0, 3.0, 7.0}},
        {{2.0, 9.0, 2.0, 9.0}},
        {{5.0, 5.0, 3.0, 3.0}},
        {{8.0, 1.0, 8.0, 1.0}},
        {{6.0, 2.0, 6.0, 2.0}},
        {{7.0, 3.6, 7.0, 3.6}}
    }};

    static constexpr std::array<Object, kTermCount> kOffsetCoefficients = {{
        0.1, 0.2, 0.2, 0.4, 0.4, 0.6, 0.3, 0.7, 0.5, 0.5
    }};

    Object squared_distance_to_shift(const Individual& individual,
                                     const std::array<Object, kDimension>& shift_row) const
    {
        Object squared_distance = 0.0;
        for (unsigned int dimension = 0; dimension < dimension_of_decision_space_; ++dimension) {
            const Object delta = individual.variables(dimension) - shift_row[dimension];
            squared_distance += delta * delta;
        }
        return squared_distance;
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
        return std::make_shared<ShekelNo3>(*this);
    }
};

}

#endif
