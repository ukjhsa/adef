#ifndef PROBABILISTIC_SWITCH_FUNCTION_H
#define PROBABILISTIC_SWITCH_FUNCTION_H

#include <cmath>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include "Function.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Random.h"

namespace adef {

/**
@brief ProbabilisticSwitchFunction selects lazily between a retained default
branch (@c "object") and an alternative branch (@c "candidate") according to a
Bernoulli probability supplied by @c "probability".
@tparam T The type of the controlled object.

ProbabilisticSwitchFunction has the following feature:
- generate(): draws @f$r \sim \mathcal{U}[0, 1)@f$; if @f$r < \text{probability}@f$,
  lazily invokes and returns @c candidate->generate(); otherwise lazily invokes
  and returns @c object->generate().
- record(): delegates named records to child components (@c "object",
  @c "candidate", or @c "probability").
- prepare(): refreshes @c "probability". Each branch is prepared on its first
  selection and reuses its prepared parameters until the next prepare().
- consolidate(): propagates post-selection feedback consolidation to all child
  components.
- Generation-window updates apply to both branches and the probability child.

Now ADEF supports four kinds of ProbabilisticSwitchFunction:
- ::IntegerProbabilisticSwitchFunction
- ::RealProbabilisticSwitchFunction
- ::IntegerControlProbabilisticSwitchFunction
- ::RealControlProbabilisticSwitchFunction

@par Requirement
record parameters into Function:
- name "object" (compatible with BetterOffspringControlSelection / AllOffspringControlSelection)
- name "candidate"
- name "probability"
.

@par The configuration
ProbabilisticSwitchFunction has extra configurations:
- member
    - name: "object"
    - value: object configuration which is a Function of type @c Function<Object>.
- member
    - name: "candidate"
    - value: object configuration which is a Function of type @c Function<Object>.
- member
    - name: "probability"
    - value: object configuration which is a real-valued Function (@c Function<double>).
.
See setup() for the details.
*/
template<typename T>
class ProbabilisticSwitchFunction : public Function<T>
{
public:

/// @copydoc Function::Object
    using Object = typename Function<T>::Object;
/// @copydoc Function::FunctionPtr
    using FunctionPtr = typename Function<T>::FunctionPtr;

/**
@brief The default constructor.
*/
    ProbabilisticSwitchFunction() = default;
/**
@brief Construct a ProbabilisticSwitchFunction with cloned @c "object", @c "candidate",
and @c "probability" child Functions.
@exception std::invalid_argument if any child Function is null or fails to clone.
*/
    ProbabilisticSwitchFunction(FunctionPtr object,
                                FunctionPtr candidate,
                                std::shared_ptr<Function<double>> probability)
    {
        auto cloned_object = Function<T>::clone_named_child(
            object, "object", "ProbabilisticSwitchFunction");
        auto cloned_candidate = Function<T>::clone_named_child(
            candidate, "candidate", "ProbabilisticSwitchFunction");
        auto cloned_probability = Function<T>::template clone_named_child<double>(
            probability, "probability", "ProbabilisticSwitchFunction");

        Function<T>::add_function(std::move(cloned_object));
        Function<T>::add_function(std::move(cloned_candidate));
        BaseFunction::add_function(std::move(cloned_probability));
        probability_ = 0.0;
        object_prepared_ = candidate_prepared_ = false;
    }
/**
@brief The copy constructor.
*/
    ProbabilisticSwitchFunction(const ProbabilisticSwitchFunction& rhs) = default;

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<ProbabilisticSwitchFunction> clone() const
    {
        return std::dynamic_pointer_cast<ProbabilisticSwitchFunction>(clone_impl());
    }
/**
@brief Set up the internal states.

Example JSON configuration reproducing jDE F:
@code
"SomeThing" : {
    "classname" : "RealProbabilisticSwitchFunction",
    "object" : {
        "classname" : "RealVariableFunction",
        "object" : 0.5
    },
    "candidate" : {
        "classname" : "RealUniformDisFunction",
        "lower_bound" : {
            "classname" : "RealConstantFunction",
            "object" : 0.1
        },
        "upper_bound" : {
            "classname" : "RealConstantFunction",
            "object" : 1.0
        }
    },
    "probability" : {
        "classname" : "RealConstantFunction",
        "object" : 0.1
    }
}
@endcode
*/
    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        auto object = Function<T>::parse_required_child(
            config, pm, "object", "ProbabilisticSwitchFunction");
        auto candidate = Function<T>::parse_required_child(
            config, pm, "candidate", "ProbabilisticSwitchFunction");
        auto probability = Function<T>::template parse_required_child<double>(
            config, pm, "probability", "ProbabilisticSwitchFunction");

        BaseFunction::functions_.clear();
        Function<T>::add_function(object);
        Function<T>::add_function(candidate);
        BaseFunction::add_function(probability);
        probability_ = 0.0;
        object_prepared_ = candidate_prepared_ = false;
    }

/**
@brief Replace the @c "object" child Function (cloned for isolation).
@exception std::invalid_argument if @p object is null or fails to clone
           (preserving prior state).
*/
    void set_object(FunctionPtr object)
    {
        auto cloned = Function<T>::clone_named_child(
            object, "object", "ProbabilisticSwitchFunction");
        BaseFunction::replace_named_child("object", std::move(cloned));
        object_prepared_ = false;
    }
/**
@brief Replace the @c "candidate" child Function (cloned for isolation).
@exception std::invalid_argument if @p candidate is null or fails to clone
           (preserving prior state).
*/
    void set_candidate(FunctionPtr candidate)
    {
        auto cloned = Function<T>::clone_named_child(
            candidate, "candidate", "ProbabilisticSwitchFunction");
        BaseFunction::replace_named_child("candidate", std::move(cloned));
        candidate_prepared_ = false;
    }
/**
@brief Replace the real-valued @c "probability" child Function (cloned for isolation).
@exception std::invalid_argument if @p probability is null or fails to clone
           (preserving prior state).
*/
    void set_probability(std::shared_ptr<Function<double>> probability)
    {
        auto cloned = Function<T>::template clone_named_child<double>(
            probability, "probability", "ProbabilisticSwitchFunction");
        BaseFunction::replace_named_child("probability", std::move(cloned));
    }

    Object generate() override
    {
        if (!BaseFunction::random_) {
            throw std::logic_error(
                "ProbabilisticSwitchFunction random generator is not initialized.");
        }
        if (!std::isfinite(probability_)) {
            throw std::invalid_argument(
                "ProbabilisticSwitchFunction probability must be finite.");
        }

        auto object = Function<T>::get_function("object");
        auto candidate = Function<T>::get_function("candidate");
        if (!object || !candidate) {
            throw std::logic_error(
                "ProbabilisticSwitchFunction is not properly configured.");
        }

        std::uniform_real_distribution<double> uniform;
        const bool use_candidate = BaseFunction::random_->generate(uniform) < probability_;
        const auto& branch = use_candidate ? candidate : object;
        bool& prepared = use_candidate ? candidate_prepared_ : object_prepared_;
        if (!prepared) {
            branch->prepare();
            prepared = true;
        }
        return branch->generate();
    }

    void prepare() override
    {
        probability_ = Function<T>::template prepare_and_generate_child<double>(
            "probability", "ProbabilisticSwitchFunction");
        object_prepared_ = candidate_prepared_ = false;
    }

    unsigned int number_of_parameters() const override
    {
        return 0;
    }

private:

/// The cached switch probability refreshed during prepare().
    double probability_ = 0.0;
    bool object_prepared_ = false;
    bool candidate_prepared_ = false;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<ProbabilisticSwitchFunction>(*this);
    }
};

/**
@brief IntegerProbabilisticSwitchFunction is the ProbabilisticSwitchFunction
that controls the integer number.
*/
using IntegerProbabilisticSwitchFunction = ProbabilisticSwitchFunction<int>;
/**
@brief RealProbabilisticSwitchFunction is the ProbabilisticSwitchFunction
that controls the real number.
*/
using RealProbabilisticSwitchFunction = ProbabilisticSwitchFunction<double>;
/**
@brief IntegerControlProbabilisticSwitchFunction is the
ProbabilisticSwitchFunction that controls ::IntegerFunction.
*/
using IntegerControlProbabilisticSwitchFunction =
    ProbabilisticSwitchFunction<std::shared_ptr<IntegerFunction>>;
/**
@brief RealControlProbabilisticSwitchFunction is the
ProbabilisticSwitchFunction that controls ::RealFunction.
*/
using RealControlProbabilisticSwitchFunction =
    ProbabilisticSwitchFunction<std::shared_ptr<RealFunction>>;

}

#endif // PROBABILISTIC_SWITCH_FUNCTION_H
