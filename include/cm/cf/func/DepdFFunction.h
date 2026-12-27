#ifndef DEPD_F_FUNCTION_H
#define DEPD_F_FUNCTION_H

#include <memory>
#include "ExtremumRatioFunction.h"

namespace adef {

class Configuration;
class PrototypeManager;

/**
@brief Backward-compatible DEPD F alias of ExtremumRatioFunction requiring an
explicit @c "lower_bound" child (prefer ExtremumRatioFunction for new configs).

JSON config / recorded child keys: @c "min", @c "max", @c "lower_bound"
(all required real-valued Function objects).
*/
class DepdFFunction : public ExtremumRatioFunction
{
public:

    using T = ExtremumRatioFunction::T;
    using Object = ExtremumRatioFunction::Object;
    using FunctionPtr = ExtremumRatioFunction::FunctionPtr;

    DepdFFunction() = default;
/**
@brief Construct with cloned @c "min", @c "max", and @c "lower_bound" children.
@exception std::invalid_argument if any child is null or fails to clone.
*/
    DepdFFunction(FunctionPtr min_fn,
                  FunctionPtr max_fn,
                  FunctionPtr lower_bound);
    DepdFFunction(const DepdFFunction& rhs) = default;

    std::shared_ptr<DepdFFunction> clone() const
    {
        return std::dynamic_pointer_cast<DepdFFunction>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override;

/**
@brief Replace the required @c "lower_bound" child (cloned; preserves prior state on failure).
@exception std::invalid_argument if @p lower_bound is null or fails to clone.
*/
    void set_lower_bound(FunctionPtr lower_bound) override;

protected:

    const char* class_name() const noexcept override;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<DepdFFunction>(*this);
    }
};

}

#endif
