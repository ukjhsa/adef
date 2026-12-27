#ifndef SHEKEL_NO3_H
#define SHEKEL_NO3_H

#include <memory>
#include <string>
#include <vector>
#include <array>
#include "Problem.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Individual.h"

namespace adef {

/**
@brief ShekelNo3 function.

@par The configuration
ShekelNo3 has no extra configurations.@n
It has fixed configurations:
- kind: min
- dimension_of_decision_space: 4
- lower_bound_of_decision_space: 0.0
- upper_bound_of_decision_space: 10.0
- dimension_of_objective_space: 1
- optimal_solution: -10.5364
.
See setup() for the details.
*/
class ShekelNo3 : public Problem
{
public:

/// @copydoc Problem::Object
    using Object = typename Problem::Object;

    ShekelNo3() : Problem("Shekel No.3")
    {
        configure_defaults();
    }
    ShekelNo3(const ShekelNo3& rhs) = default;

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<ShekelNo3> clone() const
    {
        return std::dynamic_pointer_cast<ShekelNo3>(clone_impl());
    }
/**
@brief Set up the internal states.

ShekelNo3's configuration should be
- JSON configuration
@code
"Problem": {
    "classname" : "ShekelNo3"
}
@endcode
.
*/
    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        (void)config;
        (void)pm;
        configure_defaults();
    }

    void evaluation_function(std::shared_ptr<Individual> individual) const override
    {
        const unsigned int row = 10, col = 4;
        std::array< std::array<Object, col>, row>
            a =
            {{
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
        std::array<Object, row> c = {{0.1, 0.2, 0.2, 0.4, 0.4, 0.6, 0.3, 0.7, 0.5, 0.5}};

        Object sum = 0.0;
        for (unsigned int i = 0; i < row; ++i) {

            // calculate vector: x - a_i
            std::vector<Object> temp(dimension_of_decision_space_);
            for (unsigned int idx = 0; idx < dimension_of_decision_space_; ++idx) {
                temp[idx] = individual->variables(idx) - a[i][idx];
            }
            // calculate value: a inner dot b
            Object temp_value = 0.0;
            for (unsigned int idx = 0; idx < temp.size(); ++idx) {
                temp_value += temp[idx] * temp[idx];
            }

            temp_value = temp_value + c[i];
            sum += 1.0 / temp_value;
        }

        individual->objectives() = 0.0 - sum;
        individual->set_fitness_value(0.0 - sum);
    }

private:

    void configure_defaults()
    {
        set_decision_space(4, 0.0, 10.0);
        set_problem_kind(MIN);
        dimension_of_objective_space_ = 1;
        set_optimal_solution(-10.5364);
    }

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<ShekelNo3>(*this);
    }
};

}

#endif
