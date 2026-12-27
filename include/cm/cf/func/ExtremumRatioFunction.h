#ifndef EXTREMUM_RATIO_FUNCTION_H
#define EXTREMUM_RATIO_FUNCTION_H

#include <memory>
#include "Function.h"

namespace adef {

class Configuration;
class PrototypeManager;

/**
@brief ExtremumRatioFunction computes a lower-bounded spread ratio from minimum
and maximum extremum inputs.

Given @c min, @c max, and @c lower_bound:
- If @f$\min = \max@f$, returns @c lower_bound.
- If @f$|\min| = |\max|@f$, returns @f$\max(\text{lower\_bound}, 0)@f$.
- Otherwise returns
  @f$\max\!\left(\text{lower\_bound},\; 1 - \frac{\min(|\min|, |\max|)}{\max(|\min|, |\max|)}\right)@f$.

ExtremumRatioFunction generalizes DepdFFunction under a reusable semantic name.

@par Requirement
record parameters into Function:
- name "min"
- name "max"
- optional name "lower_bound" (defaults to constant 0.0 when omitted or @c null)
.

@par The configuration
ExtremumRatioFunction has extra configurations:
- member
    - name: "min"
    - value: object configuration which is a real-valued Function.
- member
    - name: "max"
    - value: object configuration which is a real-valued Function.
- member (optional)
    - name: "lower_bound"
    - value: object configuration which is a real-valued Function, or @c null (default: 0.0).
.
See setup() for the details.
*/
class ExtremumRatioFunction : public Function<double>
{
public:

    using T = double;

/// @copydoc Function::Object
    using Object = typename Function<T>::Object;
/// @copydoc Function::FunctionPtr
    using FunctionPtr = typename Function<T>::FunctionPtr;

    ExtremumRatioFunction() = default;
/**
@brief Construct an ExtremumRatioFunction with cloned @c "min", @c "max",
and optional @c "lower_bound" child Functions.
@param min_fn Non-null Function supplying the minimum extremum.
@param max_fn Non-null Function supplying the maximum extremum.
@param lower_bound Optional Function supplying the lower bound (defaults to
       @c nullptr, corresponding to constant 0.0).
@exception std::invalid_argument if @p min_fn or @p max_fn is null, or any
           provided child fails to clone.
*/
    ExtremumRatioFunction(FunctionPtr min_fn,
                          FunctionPtr max_fn,
                          FunctionPtr lower_bound = nullptr);
    ExtremumRatioFunction(const ExtremumRatioFunction& rhs) = default;

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<ExtremumRatioFunction> clone() const
    {
        return std::dynamic_pointer_cast<ExtremumRatioFunction>(clone_impl());
    }
/**
@brief Set up the internal states.

Example JSON configuration reproducing DEPD F:
@code
"SomeThing" : {
    "classname" : "ExtremumRatioFunction",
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
*/
    void setup(const Configuration& config, const PrototypeManager& pm) override;

/**
@brief Replace the @c "min" child Function (cloned for isolation).
@exception std::invalid_argument if @p min_fn is null or fails to clone
           (preserving prior state).
*/
    void set_min(FunctionPtr min_fn);
/**
@brief Replace the @c "max" child Function (cloned for isolation).
@exception std::invalid_argument if @p max_fn is null or fails to clone
           (preserving prior state).
*/
    void set_max(FunctionPtr max_fn);
/**
@brief Set or clear the optional @c "lower_bound" child Function (cloned for isolation).

Passing @c nullptr removes the child and restores default lower bound @c 0.0
(subclasses such as DepdFFunction override this to reject @c nullptr).
@exception std::invalid_argument if a non-null child fails to clone or the
           subclass requires a non-null @c "lower_bound" (preserving prior state).
*/
    virtual void set_lower_bound(FunctionPtr lower_bound);

    Object generate() override;

    void prepare() override;

    unsigned int number_of_parameters() const override;

protected:

    void setup_impl(const Configuration& config,
                    const PrototypeManager& pm,
                    bool require_lower_bound);

    void configure_impl(FunctionPtr min_fn,
                        FunctionPtr max_fn,
                        FunctionPtr lower_bound,
                        bool require_lower_bound);

    virtual const char* class_name() const noexcept;

private:

/// The value of the minimum extremum.
    Object min_ = 0.0;
/// The value of the maximum extremum.
    Object max_ = 0.0;
/// The value of the lower bound.
    Object lower_bound_ = 0.0;
/// Whether an explicit "lower_bound" child function is attached.
    bool has_lower_bound_child_ = false;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<ExtremumRatioFunction>(*this);
    }
};

}

#endif // EXTREMUM_RATIO_FUNCTION_H
