#ifndef ISADE_F_FUNCTION_H
#define ISADE_F_FUNCTION_H

#include <memory>
#include "FitnessGuidedFunction.h"

namespace adef {

class Configuration;
class PrototypeManager;

/**
@brief IsadeFFunction generates numbers according to
the procedure of the F value in the ISADE algorithm.

IsadeFFunction is a backward-compatible specialization of FitnessGuidedFunction
with fixed lower bound @c 0.1 and upper bound @c 1.0. For new configurations
with customizable bounds, prefer FitnessGuidedFunction.

@par Requirement
record parameters into Function:
- name "object"
- exactly one of:
  - name "best" (direction-agnostic; pair with BestFitnessControlUpdate for MIN or MAX)
  - name "min" (backward-compatible minimization-only; pair with MinFitnessControlUpdate)
  - name "max" (maximization-only; pair with MaxFitnessControlUpdate)
- name "average"
- name "current"
- name "tau"
.

@par The configuration
IsadeFFunction has extra configurations:
- member
    - name: "object"
    - value: object configuration which is a real-valued Function.
- member (exactly one of "best", "min", or "max")
    - name: "best" (or "min" for MIN-only / "max" for MAX-only)
    - value: object configuration which is a real-valued Function.
- member
    - name: "average"
    - value: object configuration which is a real-valued Function.
- member
    - name: "current"
    - value: object configuration which is a real-valued Function.
- member
    - name: "tau"
    - value: object configuration which is a real-valued Function.
.
See setup() for the details.
*/
class IsadeFFunction : public FitnessGuidedFunction
{
public:

    using T = FitnessGuidedFunction::T;
/// @copydoc Function::Object
    using Object = FitnessGuidedFunction::Object;
/// @copydoc Function::FunctionPtr
    using FunctionPtr = FitnessGuidedFunction::FunctionPtr;
/// @copydoc FitnessGuidedFunction::BestInputMode
    using BestInputMode = FitnessGuidedFunction::BestInputMode;

/**
@brief Aggregate configuration for direct C++ construction of IsadeFFunction
with fixed [0.1, 1.0] bounds.
*/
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
@brief Construct an IsadeFFunction directly from a 5-child Config aggregate.
@exception std::invalid_argument if any child Function is null, fails to clone,
           or @c best_input_mode is invalid.
*/
    explicit IsadeFFunction(Config config);
    IsadeFFunction(const IsadeFFunction& rhs) = default;

    void set_lower_bound(FunctionPtr) = delete;
    void set_upper_bound(FunctionPtr) = delete;

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<IsadeFFunction> clone() const
    {
        return std::dynamic_pointer_cast<IsadeFFunction>(clone_impl());
    }
/**
@brief Set up the internal states.

If @em SomeThing is the IsadeFFunction and
has the following configuration:
- object: ::RealVariableFunction of object 0.5
- tau: ::RealConstantFunction of object 0.1
.
its configuration should be
- JSON configuration
@code
"SomeThing" : {
    "classname" : "IsadeFFunction",
    "object" : {
        "classname" : "RealVariableFunction",
        "object" : 0.5
    },
    "min" : {
        "classname" : "RealVariableFunction"
    },
    "average" : {
        "classname" : "RealVariableFunction"
    },
    "current" : {
        "classname" : "RealVariableFunction"
    },
    "tau" : {
        "classname" : "RealConstantFunction",
        "object" : 0.1
    }
}
@endcode
*/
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

#endif // ISADE_F_FUNCTION_H
