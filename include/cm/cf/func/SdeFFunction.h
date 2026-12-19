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
- unnamed record (@c name == ""): parameter vector size equals @c number_of_parameters
- named record (@c name != ""): routed to the matching child component (e.g. "rand")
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

    SdeFFunction();
    SdeFFunction(const SdeFFunction& rhs) = default;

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
