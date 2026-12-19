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

    explicit FitnessGuidedFunction(Object default_lower_bound = 0.0,
                                   Object default_upper_bound = 1.0);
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

    void init(std::shared_ptr<Repository> repos) override;

    Object generate() override;

    void prepare() override;

    unsigned int number_of_parameters() const override;

protected:

    void setup_impl(const Configuration& config,
                    const PrototypeManager& pm,
                    bool allow_bound_config);

    virtual const char* class_name() const noexcept;

private:

    enum class BestInputMode
    {
        Best,
        Min,
        Max
    };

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
