#ifndef SDE_F_FUNCTION_H
#define SDE_F_FUNCTION_H

#include <memory>
#include "DifferentialCombinationFunction.h"

namespace adef {

class Configuration;
class PrototypeManager;

/**
@brief SdeFFunction generates numbers according to
the procedure of the F value in the SDE algorithm.

SdeFFunction is a backward-compatible specialization of
DifferentialCombinationFunction using the child component name @c "rand". For
new configurations, prefer DifferentialCombinationFunction.

@par Requirement
record parameters into Function:
- An empty name or this function's own name supplies @c number_of_parameters values.
- The name "rand" routes an update to the scaling child.
.

@par The configuration
SdeFFunction has extra configurations:
- member
    - name: "rand"
    - value: object configuration which is a real-valued Function.
- member
    - name: "number_of_parameters"
    - value: odd <tt>unsigned int</tt> >= 3
.
See setup() for the details.
*/
class SdeFFunction : public DifferentialCombinationFunction
{
public:

    using T = DifferentialCombinationFunction::T;
/// @copydoc Function::Object
    using Object = DifferentialCombinationFunction::Object;
/// @copydoc Function::FunctionPtr
    using FunctionPtr = DifferentialCombinationFunction::FunctionPtr;

    SdeFFunction();
/**
@brief Construct an SdeFFunction with cloned @c "rand" child and odd
@p number_of_parameters >= 3.
@exception std::invalid_argument if @p rand_fn is null, fails to clone, or
           @p number_of_parameters is < 3 or even.
*/
    SdeFFunction(FunctionPtr rand_fn, unsigned int number_of_parameters);
    SdeFFunction(const SdeFFunction& rhs) = default;

    void set_scale(FunctionPtr) = delete;

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<SdeFFunction> clone() const
    {
        return std::dynamic_pointer_cast<SdeFFunction>(clone_impl());
    }
/**
@brief Set up the internal states.

If @em SomeThing is the SdeFFunction and
has the following configuration:
- rand: ::RealNormalDisFunction of
        mean ::RealConstantFunction of object 0.0
        and stddev ::RealConstantFunction of object 0.5
- number_of_parameters: 3
.
its configuration should be
- JSON configuration
@code
"SomeThing" : {
    "classname" : "SdeFFunction",
    "rand" : {
        "classname" : "RealNormalDisFunction",
        "mean" : {
            "classname" : "RealConstantFunction",
            "object" : 0.0
        },
        "stddev" : {
            "classname" : "RealConstantFunction",
            "object" : 0.5
        }
    },
    "number_of_parameters" : 3
}
@endcode
.
*/
    void setup(const Configuration& config, const PrototypeManager& pm) override;

/**
@brief Replace the @c "rand" child Function (cloned for isolation).
@exception std::invalid_argument if @p rand_fn is null or fails to clone
           (preserving prior state).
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

#endif // SDE_F_FUNCTION_H
