#ifndef JDE_F_FUNCTION_H
#define JDE_F_FUNCTION_H

#include <memory>
#include "Function.h"

namespace adef {

class Configuration;
class PrototypeManager;

/**
@brief Backward-compatible jDE F adaptation: with probability @c tau, returns
@f$\text{lower\_bound} + u \cdot \text{upper\_bound}@f$ (historical span
semantics where @c "upper_bound" acts as span multiplier), otherwise retains
@c object. Prefer ProbabilisticSwitchFunction with UniformDisFunction for new
configs.

JSON config / recorded child keys: @c "object", @c "lower_bound",
@c "upper_bound", @c "tau" (all required real-valued Functions).
*/
class JdeFFunction : public Function<double>
{
public:

    using T = double;
    using Object = typename Function<T>::Object;
    using FunctionPtr = typename Function<T>::FunctionPtr;

    JdeFFunction() = default;
/**
@brief Construct with cloned @c "object", @c "lower_bound", @c "upper_bound",
and @c "tau" children.
@exception std::invalid_argument if any child is null or fails to clone.
*/
    JdeFFunction(FunctionPtr object,
                 FunctionPtr lower_bound,
                 FunctionPtr upper_bound,
                 FunctionPtr tau);
    JdeFFunction(const JdeFFunction& rhs) = default;

    std::shared_ptr<JdeFFunction> clone() const
    {
        return std::dynamic_pointer_cast<JdeFFunction>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override;

/**
@brief Replace the @c "object" child (cloned; preserves prior state on failure).
@exception std::invalid_argument if @p object is null or fails to clone.
*/
    void set_object(FunctionPtr object);
/**
@brief Replace the @c "lower_bound" child (cloned; preserves prior state on failure).
@exception std::invalid_argument if @p lower_bound is null or fails to clone.
*/
    void set_lower_bound(FunctionPtr lower_bound);
/**
@brief Replace the @c "upper_bound" child (cloned; preserves prior state on failure).
@exception std::invalid_argument if @p upper_bound is null or fails to clone.
*/
    void set_upper_bound(FunctionPtr upper_bound);
/**
@brief Replace the @c "tau" child (cloned; preserves prior state on failure).
@exception std::invalid_argument if @p tau is null or fails to clone.
*/
    void set_tau(FunctionPtr tau);

    Object generate() override;

    void prepare() override;

    unsigned int number_of_parameters() const override;

private:

    Object object_ = 0.5;
    Object lower_bound_ = 0.1;
    Object upper_bound_ = 0.9;
    Object tau_ = 0.1;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<JdeFFunction>(*this);
    }
};

}

#endif
