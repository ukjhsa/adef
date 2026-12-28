#ifndef JDE_CR_FUNCTION_H
#define JDE_CR_FUNCTION_H

#include <memory>
#include "Function.h"

namespace adef {

class Configuration;
class PrototypeManager;

/**
@brief Backward-compatible jDE CR adaptation (draws @f$U(0, 1)@f$ with
probability @c tau, otherwise retains @c object; prefer
ProbabilisticSwitchFunction with UniformDisFunction for new configs).

JSON config / recorded child keys: @c "object", @c "tau" (required real-valued
Functions).
*/
class JdeCrFunction : public Function<double>
{
public:

    using T = double;
    using Object = typename Function<T>::Object;
    using FunctionPtr = typename Function<T>::FunctionPtr;

    JdeCrFunction() = default;
/**
@brief Construct with cloned @c "object" and @c "tau" children.
@exception std::invalid_argument if either child is null or fails to clone.
*/
    JdeCrFunction(FunctionPtr object, FunctionPtr tau);
    JdeCrFunction(const JdeCrFunction& rhs) = default;

    std::shared_ptr<JdeCrFunction> clone() const
    {
        return std::dynamic_pointer_cast<JdeCrFunction>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override;

/**
@brief Replace the @c "object" child (cloned; preserves prior state on failure).
@exception std::invalid_argument if @p object is null or fails to clone.
*/
    void set_object(FunctionPtr object);
/**
@brief Replace the @c "tau" child (cloned; preserves prior state on failure).
@exception std::invalid_argument if @p tau is null or fails to clone.
*/
    void set_tau(FunctionPtr tau);

    Object generate() override;

    void prepare() override;

    unsigned int number_of_parameters() const override;

private:

    Object object_ = 0.9;
    Object tau_ = 0.1;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<JdeCrFunction>(*this);
    }
};

}

#endif
