#ifndef QUARTIC_FUNCTION_WITH_NOISE_H
#define QUARTIC_FUNCTION_WITH_NOISE_H

#include <memory>
#include "Problem.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Individual;

/**
@brief Quartic function with uniform [0, 1) noise (minimization, 1 objective).

Fixed: bounds = [-1.28, 1.28], optimal_solution = 0.0.
Defaults: dimension = 30.
JSON keys (optional): @c dimension_of_decision_space.
*/
class QuarticFunctionWithNoise : public Problem
{
public:

    using Object = typename Problem::Object;

    QuarticFunctionWithNoise();

    /// @exception std::invalid_argument if @p dim == 0.
    explicit QuarticFunctionWithNoise(unsigned int dim);
    QuarticFunctionWithNoise(const QuarticFunctionWithNoise& rhs) = default;

    /// @exception std::invalid_argument if @p dim == 0.
    void set_dimension_of_decision_space(unsigned int dim);

    std::shared_ptr<QuarticFunctionWithNoise> clone() const
    {
        return std::dynamic_pointer_cast<QuarticFunctionWithNoise>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override;

    void evaluation_function(std::shared_ptr<Individual> individual) const override;

private:

    static constexpr unsigned int kDefaultDimension = 30;
    static constexpr Object kLowerBound = -1.28;
    static constexpr Object kUpperBound = 1.28;
    static constexpr Object kOptimalSolution = 0.0;
    static constexpr unsigned int kObjectiveDimension = 1;

    void configure(unsigned int dimension);

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<QuarticFunctionWithNoise>(*this);
    }
};

}

#endif
