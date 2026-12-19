#ifndef PROBABILISTIC_SWITCH_FUNCTION_H
#define PROBABILISTIC_SWITCH_FUNCTION_H

#include <cmath>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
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
- prepare(): prepares @c "object", @c "candidate", and @c "probability", and
  synchronizes the cached probability value without eagerly evaluating
  @c object->generate() or @c candidate->generate().
- consolidate(): propagates post-selection feedback consolidation to all child
  components.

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

/**
@brief The default constructor.
*/
    ProbabilisticSwitchFunction() :
        probability_(0.0)
    {
    }
/**
@brief The copy constructor.
*/
    ProbabilisticSwitchFunction(const ProbabilisticSwitchFunction& rhs) :
        Function<T>(rhs),
        probability_(rhs.probability_)
    {
    }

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
        auto object_config = config.get_config("object");
        if (!object_config.is_object()) {
            throw std::invalid_argument(
                "ProbabilisticSwitchFunction requires a valid \"object\" Function.");
        }
        auto object = make_and_setup_type<Function<Object>>(object_config, pm);
        if (!object) {
            throw std::invalid_argument(
                "ProbabilisticSwitchFunction requires a compatible \"object\" Function.");
        }
        object->set_function_name("object");

        auto candidate_config = config.get_config("candidate");
        if (!candidate_config.is_object()) {
            throw std::invalid_argument(
                "ProbabilisticSwitchFunction requires a valid \"candidate\" Function.");
        }
        auto candidate = make_and_setup_type<Function<Object>>(candidate_config, pm);
        if (!candidate) {
            throw std::invalid_argument(
                "ProbabilisticSwitchFunction requires a compatible \"candidate\" Function.");
        }
        candidate->set_function_name("candidate");

        auto probability_config = config.get_config("probability");
        if (!probability_config.is_object()) {
            throw std::invalid_argument(
                "ProbabilisticSwitchFunction requires a valid \"probability\" Function.");
        }
        auto probability = make_and_setup_type<Function<double>>(probability_config, pm);
        if (!probability) {
            throw std::invalid_argument(
                "ProbabilisticSwitchFunction requires a real-valued \"probability\" Function.");
        }
        probability->set_function_name("probability");

        BaseFunction::functions_.clear();
        Function<T>::add_function(object);
        Function<T>::add_function(candidate);
        BaseFunction::add_function(probability);
        probability_ = 0.0;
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
        if (BaseFunction::random_->generate(uniform) < probability_) {
            return candidate->generate();
        }
        return object->generate();
    }

    void prepare() override
    {
        auto object = Function<T>::get_function("object");
        if (!object) {
            throw std::logic_error(
                "ProbabilisticSwitchFunction is missing \"object\" Function.");
        }
        object->prepare();

        auto candidate = Function<T>::get_function("candidate");
        if (!candidate) {
            throw std::logic_error(
                "ProbabilisticSwitchFunction is missing \"candidate\" Function.");
        }
        candidate->prepare();

        auto probability = std::dynamic_pointer_cast<Function<double>>(
            BaseFunction::get_function("probability"));
        if (!probability) {
            throw std::logic_error(
                "ProbabilisticSwitchFunction is missing \"probability\" Function.");
        }
        probability->prepare();
        probability_ = probability->generate();
    }

    unsigned int number_of_parameters() const override
    {
        return 0;
    }

private:

/// The cached switch probability refreshed during prepare().
    double probability_;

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
