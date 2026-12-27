#ifndef FITNESS_GUIDED_FUNCTION_H
#define FITNESS_GUIDED_FUNCTION_H

#include <memory>
#include "Function.h"
#include "Problem.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;

/**
@brief FitnessGuidedFunction adapts a real-valued parameter using a
fitness-guided probabilistic update rule.

With probability @c tau:
- When @c current is strictly better than @c average (according to
  Problem::problem_type()), interpolates @c object toward @c lower_bound using
  the normalized fitness ratio between @c current and @c average relative to
  @c best (or @c min / @c max):
  @f$\text{lower\_bound} + (\text{object} - \text{lower\_bound}) \cdot \text{ratio}@f$.
- When @c average is better than or equal to @c current, draws uniformly from
  @f$[\text{lower\_bound}, \text{upper\_bound})@f$ (or returns @c lower_bound
  when both bounds are equal).
Otherwise retains @c object.

FitnessGuidedFunction generalizes IsadeFFunction (fixed @f$[0.1, 1.0]@f$) and
IsadeCrFunction (fixed @f$[0.0, 1.0]@f$).

@par Requirement
record parameters into Function:
- name "object"
- exactly one of:
  - name "best" (direction-agnostic; pair with BestFitnessControlUpdate for MIN or MAX)
  - name "min" (minimization-only; pair with MinFitnessControlUpdate)
  - name "max" (maximization-only; pair with MaxFitnessControlUpdate)
- name "average"
- name "current"
- name "tau"
- optional name "lower_bound" (defaults to constant 0.0 when omitted or @c null)
- optional name "upper_bound" (defaults to constant 1.0 when omitted or @c null)
.

@par The configuration
FitnessGuidedFunction has extra configurations:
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
- member (optional)
    - name: "lower_bound"
    - value: object configuration which is a real-valued Function, or @c null (default: 0.0).
- member (optional)
    - name: "upper_bound"
    - value: object configuration which is a real-valued Function, or @c null (default: 1.0).
.
See setup() for the details.
*/
class FitnessGuidedFunction : public Function<double>
{
public:

    using T = double;

/// @copydoc Function::Object
    using Object = typename Function<T>::Object;
/// @copydoc Function::FunctionPtr
    using FunctionPtr = typename Function<T>::FunctionPtr;

/// Selects which named child supplies the population best fitness input.
    enum class BestInputMode
    {
/// Direction-agnostic "best" child (pair with BestFitnessControlUpdate).
        Best,
/// Minimization-only "min" child (pair with MinFitnessControlUpdate).
        Min,
/// Maximization-only "max" child (pair with MaxFitnessControlUpdate).
        Max
    };

/**
@brief Aggregate configuration for direct C++ construction of FitnessGuidedFunction.
*/
    struct Config
    {
        FunctionPtr object;
        FunctionPtr best_input;
        BestInputMode best_input_mode = BestInputMode::Best;
        FunctionPtr average;
        FunctionPtr current;
        FunctionPtr tau;
        FunctionPtr lower_bound = nullptr;
        FunctionPtr upper_bound = nullptr;
    };

    explicit FitnessGuidedFunction(Object default_lower_bound = 0.0,
                                   Object default_upper_bound = 1.0);
/**
@brief Construct a FitnessGuidedFunction directly from a Config aggregate.

All provided child Functions are cloned before assigning internal lookup names.
Optional @c lower_bound and @c upper_bound default to 0.0 and 1.0 when null.
@exception std::invalid_argument if any required child is null, fails to clone,
           or @c best_input_mode is invalid.
*/
    explicit FitnessGuidedFunction(Config config);
    FitnessGuidedFunction(const FitnessGuidedFunction& rhs) = default;

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<FitnessGuidedFunction> clone() const
    {
        return std::dynamic_pointer_cast<FitnessGuidedFunction>(clone_impl());
    }
/**
@brief Set up the internal states.

Example JSON configuration reproducing ISADE F with direction-agnostic "best":
@code
"SomeThing" : {
    "classname" : "FitnessGuidedFunction",
    "object" : {
        "classname" : "RealVariableFunction",
        "object" : 0.5
    },
    "best" : {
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
    },
    "lower_bound" : {
        "classname" : "RealConstantFunction",
        "object" : 0.1
    },
    "upper_bound" : {
        "classname" : "RealConstantFunction",
        "object" : 1.0
    }
}
@endcode
*/
    void setup(const Configuration& config, const PrototypeManager& pm) override;

/**
@brief Replace the @c "object" child Function (cloned for isolation).
@exception std::invalid_argument if @p object is null or fails to clone.
*/
    void set_object(FunctionPtr object);
/**
@brief Replace the best-fitness child Function and its lookup mode (@c "best", @c "min", or @c "max").

Removes any prior best-input child before attaching the cloned @p best_input
under the key corresponding to @p mode.
@exception std::invalid_argument if @p best_input is null, fails to clone, or
           @p mode is invalid (preserving prior state).
*/
    void set_best_input(FunctionPtr best_input,
                        BestInputMode mode = BestInputMode::Best);
/**
@brief Replace the @c "average" child Function (cloned for isolation).
@exception std::invalid_argument if @p average is null or fails to clone.
*/
    void set_average(FunctionPtr average);
/**
@brief Replace the @c "current" child Function (cloned for isolation).
@exception std::invalid_argument if @p current is null or fails to clone.
*/
    void set_current(FunctionPtr current);
/**
@brief Replace the @c "tau" child Function (cloned for isolation).
@exception std::invalid_argument if @p tau is null or fails to clone.
*/
    void set_tau(FunctionPtr tau);
/**
@brief Set or clear the optional @c "lower_bound" child Function (cloned for isolation).

Passing @c nullptr removes the child and restores the default lower bound.
@exception std::invalid_argument if bound overrides are disallowed on this subclass
           or a non-null child fails to clone (preserving prior state).
*/
    void set_lower_bound(FunctionPtr lower_bound);
/**
@brief Set or clear the optional @c "upper_bound" child Function (cloned for isolation).

Passing @c nullptr removes the child and restores the default upper bound.
@exception std::invalid_argument if bound overrides are disallowed on this subclass
           or a non-null child fails to clone (preserving prior state).
*/
    void set_upper_bound(FunctionPtr upper_bound);
/**
@brief Return the configured best-fitness input mode.
*/
    BestInputMode best_input_mode() const noexcept
    {
        return best_input_mode_;
    }

    void init(std::shared_ptr<Repository> repos) override;

    Object generate() override;

    void prepare() override;

    unsigned int number_of_parameters() const override;

protected:

    void setup_impl(const Configuration& config,
                    const PrototypeManager& pm,
                    bool allow_bound_config);

    void configure_from_parts(FunctionPtr object,
                              FunctionPtr best_input,
                              BestInputMode best_input_mode,
                              FunctionPtr average,
                              FunctionPtr current,
                              FunctionPtr tau,
                              FunctionPtr lower_bound,
                              FunctionPtr upper_bound,
                              bool allow_bound_config);

    virtual bool allows_bound_override() const noexcept;

    virtual const char* class_name() const noexcept;

private:

    static const char* best_input_name_for_mode(BestInputMode mode, const char* cls);
    const char* best_input_name() const noexcept;

/// The value of the parameter.
    Object object_ = 0.0;
/// The value of the best fitness in the population.
    Object best_ = 0.0;
/// The value of the average of fitness.
    Object average_ = 0.0;
/// The value of the fitness of the current individual.
    Object current_ = 0.0;
/// The value of tau.
    Object tau_ = 0.1;
/// The current lower bound for scaling and resampling.
    Object lower_bound_ = 0.0;
/// The current upper bound for resampling.
    Object upper_bound_ = 1.0;
/// The default lower bound used when no "lower_bound" child is configured.
    Object default_lower_bound_ = 0.0;
/// The default upper bound used when no "upper_bound" child is configured.
    Object default_upper_bound_ = 1.0;
/// Whether an explicit "lower_bound" child function is attached.
    bool has_lower_bound_child_ = false;
/// Whether an explicit "upper_bound" child function is attached.
    bool has_upper_bound_child_ = false;
/// Which child input supplies the population best fitness.
    BestInputMode best_input_mode_ = BestInputMode::Min;
/// The optimization direction synced from Problem::problem_type().
    Problem::ProblemKind problem_kind_ = Problem::MIN;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<FitnessGuidedFunction>(*this);
    }
};

}

#endif // FITNESS_GUIDED_FUNCTION_H
