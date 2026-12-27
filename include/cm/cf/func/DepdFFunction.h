#ifndef DEPD_F_FUNCTION_H
#define DEPD_F_FUNCTION_H

#include <memory>
#include "ExtremumRatioFunction.h"

namespace adef {

class Configuration;
class PrototypeManager;

/**
@brief DepdFFunction generates numbers according to
the procedure of the F value in the DEPD algorithm.

DepdFFunction is a backward-compatible alias of ExtremumRatioFunction that
requires an explicit @c "lower_bound" child component. For new configurations,
prefer ExtremumRatioFunction.

@par Requirement
record parameters into Function:
- name "min"
- name "max"
- name "lower_bound"
.

@par The configuration
DepdFFunction has extra configurations:
- member
    - name: "min"
    - value: object configuration which is a real-valued Function.
- member
    - name: "max"
    - value: object configuration which is a real-valued Function.
- member
    - name: "lower_bound"
    - value: object configuration which is a real-valued Function.
.
See setup() for the details.
*/
class DepdFFunction : public ExtremumRatioFunction
{
public:

    using T = ExtremumRatioFunction::T;

/// @copydoc Function::Object
    using Object = ExtremumRatioFunction::Object;
/// @copydoc Function::FunctionPtr
    using FunctionPtr = ExtremumRatioFunction::FunctionPtr;

    DepdFFunction() = default;
/**
@brief Construct a DepdFFunction with required cloned @c "min", @c "max",
and @c "lower_bound" child Functions.
@exception std::invalid_argument if any child Function is null or fails to clone.
*/
    DepdFFunction(FunctionPtr min_fn,
                  FunctionPtr max_fn,
                  FunctionPtr lower_bound);
    DepdFFunction(const DepdFFunction& rhs) = default;

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<DepdFFunction> clone() const
    {
        return std::dynamic_pointer_cast<DepdFFunction>(clone_impl());
    }
/**
@brief Set up the internal states.

If @em SomeThing is the DepdFFunction and
has the following configuration:
- lower bound: ::RealConstantFunction of object 0.4
.
its configuration should be
- JSON configuration
@code
"SomeThing" : {
    "classname" : "DepdFFunction",
    "min" : {
        "classname" : "RealVariableFunction"
    },
    "max" : {
        "classname" : "RealVariableFunction"
    },
    "lower_bound" : {
        "classname" : "RealConstantFunction",
        "object" : 0.4
    }
}
@endcode
.
*/
    void setup(const Configuration& config, const PrototypeManager& pm) override;

/**
@brief Replace the required @c "lower_bound" child Function (cloned for isolation).
@exception std::invalid_argument if @p lower_bound is null or fails to clone
           (preserving prior state).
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

#endif // DEPD_F_FUNCTION_H
