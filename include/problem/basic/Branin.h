#ifndef BRANIN_H
#define BRANIN_H

#include <memory>
#include <string>
#include <cmath>
#include "Problem.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Individual.h"
#include "util/math_tool.h"

namespace adef {

/**
@brief Branin minimization benchmark problem (1 objective).

Fixed: dimension = 2, bounds = [-5.0, 10.0] x [0.0, 15.0],
optimal_solution = 0.39788735772973816. No configurable JSON keys.
*/
class Branin : public Problem
{
public:

    using Object = typename Problem::Object;

    Branin() : Problem("Branin")
    {
        configure_defaults();
    }
    Branin(const Branin& rhs) = default;

    std::shared_ptr<Branin> clone() const
    {
        return std::dynamic_pointer_cast<Branin>(clone_impl());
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

        const Object base_term = quadratic_base(first_variable, second_variable);
        const Object objective =
            base_term * base_term +
            kAmplitude * (1.0 - 1.0 / (kCosinePiFactor * pi())) * std::cos(first_variable) +
            kAmplitude;

        individual->objectives() = objective;
        individual->set_fitness_value(objective);
    }

private:

    static constexpr Object kFirstLowerBound = -5.0;
    static constexpr Object kFirstUpperBound = 10.0;
    static constexpr Object kSecondLowerBound = 0.0;
    static constexpr Object kSecondUpperBound = 15.0;
    static constexpr Object kOptimalSolution = 0.39788735772973816;
    static constexpr unsigned int kObjectiveDimension = 1;
    static constexpr Object kQuadraticCoefficient = 5.1;
    static constexpr Object kQuadraticPiFactor = 4.0;
    static constexpr Object kLinearCoefficient = 5.0;
    static constexpr Object kVerticalOffset = 6.0;
    static constexpr Object kAmplitude = 10.0;
    static constexpr Object kCosinePiFactor = 8.0;

    static Object quadratic_base(Object first_variable, Object second_variable)
    {
        return second_variable -
               kQuadraticCoefficient * first_variable * first_variable /
                   (kQuadraticPiFactor * pi() * pi()) +
               kLinearCoefficient * first_variable / pi() -
               kVerticalOffset;
    }

    void configure_defaults()
    {
        set_decision_space({ Boundary(kFirstLowerBound, kFirstUpperBound),
                             Boundary(kSecondLowerBound, kSecondUpperBound) });
        set_problem_kind(MIN);
        dimension_of_objective_space_ = kObjectiveDimension;
        set_optimal_solution(kOptimalSolution);
    }

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<Branin>(*this);
    }
};

}

#endif
