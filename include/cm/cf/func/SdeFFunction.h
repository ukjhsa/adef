#ifndef SDE_F_FUNCTION_H
#define SDE_F_FUNCTION_H

#include <memory>
#include "DifferentialCombinationFunction.h"

namespace adef {

class Configuration;
class PrototypeManager;

/**
@brief Backward-compatible SDE F specialization of
DifferentialCombinationFunction using child key @c "rand" instead of @c "scale"
(prefer DifferentialCombinationFunction for new configs).

Recording contract: an empty name or this function's own name records
@c number_of_parameters values; @c "rand" routes to the scaling child.

JSON config keys:
- @c "rand" (required real-valued Function)
- @c "number_of_parameters" (required odd @c unsigned @c int >= 3)
*/
class SdeFFunction : public DifferentialCombinationFunction
{
public:

    using T = DifferentialCombinationFunction::T;
    using Object = DifferentialCombinationFunction::Object;
    using FunctionPtr = DifferentialCombinationFunction::FunctionPtr;

    SdeFFunction();
/**
@brief Construct with a cloned @c "rand" child and odd @p number_of_parameters >= 3.
@exception std::invalid_argument if @p rand_fn is null, fails to clone, or
           @p number_of_parameters is < 3 or even.
*/
    SdeFFunction(FunctionPtr rand_fn, unsigned int number_of_parameters);
    SdeFFunction(const SdeFFunction& rhs) = default;

    void set_scale(FunctionPtr) = delete;

    std::shared_ptr<SdeFFunction> clone() const
    {
        return std::dynamic_pointer_cast<SdeFFunction>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override;

/**
@brief Replace the @c "rand" child (cloned; preserves prior state on failure).
@exception std::invalid_argument if @p rand_fn is null or fails to clone.
*/
    void set_rand(FunctionPtr rand_fn);

protected:

    const char* class_name() const noexcept override;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<SdeFFunction>(*this);
    }
};

}

#endif
