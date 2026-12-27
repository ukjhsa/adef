#ifndef DIFFERENTIAL_COMBINATION_FUNCTION_H
#define DIFFERENTIAL_COMBINATION_FUNCTION_H

#include <any>
#include <memory>
#include <string>
#include <vector>
#include "Function.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Individual;

/**
@brief DifferentialCombinationFunction computes a DE-style linear differential
combination over recorded scalar parameters:
@f$p_0 + \text{scale}() \cdot \sum_{j=0}^{(m-1)/2 - 1} (p_{2j+1} - p_{2j+2})@f$.

DifferentialCombinationFunction generalizes SdeFFunction under a reusable
semantic name, validates that @c number_of_parameters is an odd integer >= 3,
and distinguishes records addressed to itself from child updates.

@par Requirement
record parameters into Function:
- An empty name or this function's own name supplies @c number_of_parameters values.
- Other names are routed to the matching child component (e.g. "scale").
.

@par The configuration
DifferentialCombinationFunction has extra configurations:
- member
    - name: "scale"
    - value: object configuration which is a real-valued Function.
- member
    - name: "number_of_parameters"
    - value: odd <tt>unsigned int</tt> >= 3
.
See setup() for the details.
*/
class DifferentialCombinationFunction : public Function<double>
{
public:

    using T = double;
/// @copydoc Function::Object
    using Object = typename Function<T>::Object;
/// @copydoc Function::FunctionPtr
    using FunctionPtr = typename Function<T>::FunctionPtr;

    DifferentialCombinationFunction();
/**
@brief Construct a DifferentialCombinationFunction with cloned @c "scale" child
and odd @p number_of_parameters >= 3.
@exception std::invalid_argument if @p scale_fn is null, fails to clone, or
           @p number_of_parameters is < 3 or even.
*/
    DifferentialCombinationFunction(FunctionPtr scale_fn,
                                    unsigned int number_of_parameters);
    DifferentialCombinationFunction(const DifferentialCombinationFunction& rhs) = default;

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<DifferentialCombinationFunction> clone() const
    {
        return std::dynamic_pointer_cast<DifferentialCombinationFunction>(clone_impl());
    }
/**
@brief Set up the internal states.

Example JSON configuration reproducing SDE F:
@code
"SomeThing" : {
    "classname" : "DifferentialCombinationFunction",
    "scale" : {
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
*/
    void setup(const Configuration& config, const PrototypeManager& pm) override;

/**
@brief Replace the @c "scale" child Function (cloned for isolation).
@exception std::invalid_argument if @p scale_fn is null or fails to clone
           (preserving prior state).
*/
    void set_scale(FunctionPtr scale_fn);
/**
@brief Configure the number of recorded scalar parameters (must be an odd integer >= 3).
@exception std::invalid_argument if @p number_of_parameters is < 3 or even
           (preserving prior state).
*/
    void set_number_of_parameters(unsigned int number_of_parameters);

    Object generate() override;

    bool record(const std::vector<std::any>& params,
                const std::string& name = "") override;

    bool record(const std::vector<std::any>& params,
                std::shared_ptr<const Individual> parent,
                std::shared_ptr<const Individual> offspring,
                const std::string& name = "") override;

    void prepare() override;

    unsigned int number_of_parameters() const override;

protected:

    explicit DifferentialCombinationFunction(const char* scale_key);

    void setup_impl(const Configuration& config,
                    const PrototypeManager& pm,
                    const char* scale_key);

    void configure_impl(FunctionPtr scale_fn,
                        unsigned int number_of_parameters,
                        const char* scale_key);

    void set_scale_impl(FunctionPtr scale_fn);

    virtual const char* class_name() const noexcept;

private:

/// The list of recorded scalar parameters.
    std::vector<Object> parameters_;
/// The child function name supplying the differential scaling factor.
    std::string scale_key_;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<DifferentialCombinationFunction>(*this);
    }
};

}

#endif // DIFFERENTIAL_COMBINATION_FUNCTION_H
