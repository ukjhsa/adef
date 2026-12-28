#ifndef ISADE_F_FUNCTION_H
#define ISADE_F_FUNCTION_H

#include <memory>
#include "FitnessGuidedFunction.h"

namespace adef {

class Configuration;
class PrototypeManager;

/**
@brief Backward-compatible ISADE F specialization of FitnessGuidedFunction
with fixed bounds @f$[0.1, 1.0]@f$ (prefer FitnessGuidedFunction for custom bounds).

JSON config / recorded child keys: @c "object", @c "average", @c "current",
@c "tau", and exactly one of @c "best" (MIN or MAX), @c "min" (MIN only), or
@c "max" (MAX only).
*/
class IsadeFFunction : public FitnessGuidedFunction
{
public:

    using T = FitnessGuidedFunction::T;
    using Object = FitnessGuidedFunction::Object;
    using FunctionPtr = FitnessGuidedFunction::FunctionPtr;
    using BestInputMode = FitnessGuidedFunction::BestInputMode;

    struct Config
    {
        FunctionPtr object;
        FunctionPtr best_input;
        BestInputMode best_input_mode = BestInputMode::Best;
        FunctionPtr average;
        FunctionPtr current;
        FunctionPtr tau;
    };

    IsadeFFunction();
/**
@brief Construct from a 5-child Config aggregate (all children are cloned).
@exception std::invalid_argument if any child is null, fails to clone, or
           @c best_input_mode is invalid.
*/
    explicit IsadeFFunction(Config config);
    IsadeFFunction(const IsadeFFunction& rhs) = default;

    void set_lower_bound(FunctionPtr) = delete;
    void set_upper_bound(FunctionPtr) = delete;

    std::shared_ptr<IsadeFFunction> clone() const
    {
        return std::dynamic_pointer_cast<IsadeFFunction>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override;

protected:

    bool allows_bound_override() const noexcept override;

    const char* class_name() const noexcept override;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<IsadeFFunction>(*this);
    }
};

}

#endif
