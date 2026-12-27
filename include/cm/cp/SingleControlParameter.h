#ifndef SINGLE_CONTROL_PARAMETER_H
#define SINGLE_CONTROL_PARAMETER_H

#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include "ControlParameter.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "cm/cf/func/Function.h"

namespace adef {

/**
@brief SingleControlParameter manages single object.
@tparam T The type of the object.

@par The configuration
SingleControlParameter has extra configurations:
- member
    - name: "initial_value"
    - value: nothing or number configurations or
             object configurations which is the class derived from
             Function.
.
See setup() for the details.
*/
template<typename T, typename Enable = void>
class SingleControlParameter : public ControlParameter<T>
{
public:

/// The type of the object.
    using Object = typename ControlParameter<T>::Object;

    SingleControlParameter() :
        object_{},
        already_generated_(false)
    {
    }
/**
@brief Construct a SingleControlParameter with an explicit constant initial value.
@param initial_value Constant initial value stored until overridden by generate().
*/
    explicit SingleControlParameter(Object initial_value) :
        object_(initial_value),
        already_generated_(false),
        constant_initial_value_(initial_value)
    {
    }
/**
@brief Construct a SingleControlParameter with a Function-based initial value.
@param initial_function Non-null Function stored directly (without cloning) and
       executed by ControlMechanism during init().
@exception std::invalid_argument if @p initial_function is null.
*/
    explicit SingleControlParameter(std::shared_ptr<Function<Object>> initial_function) :
        object_{},
        already_generated_(false)
    {
        set_initial_value(std::move(initial_function));
    }
    SingleControlParameter(const SingleControlParameter& rhs) :
        ControlParameter<T>(rhs),
        object_(rhs.object_),
        already_generated_(rhs.already_generated_),
        initial_function_(rhs.initial_function_ ? rhs.initial_function_->clone() : nullptr),
        constant_initial_value_(rhs.constant_initial_value_)
    {
    }

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<SingleControlParameter> clone() const
    {
        return std::dynamic_pointer_cast<SingleControlParameter>(clone_impl());
    }
/**
@brief Set up the internal states.

If ::RealSingleControlParameter is used and has the following configuration:
- initial_value: 0.5
.
its configuration should be
- JSON configuration
@code
"ControlParameter" : {
    "classname" : "RealSingleControlParameter",
    "initial_value" : 0.5
}
@endcode
.
If ::RealSingleControlParameter is used and has the following configuration:
- initial_value: RealNormalDisFunction of mean 0.0 and
                 standard deviation 1.0
.
its configuration should be
- JSON configuration
@code
"ControlParameter" : {
    "classname" : "RealSingleControlParameter",
    "initial_value" : {
        "classname" : "RealNormalDisFunction",
        "mean" : {
            "classname" : "RealConstantFunction",
            "value" : 0.0
        },
        "stddev" : {
            "classname" : "RealConstantFunction",
            "value" : 1.0
        }
    }
}
@endcode
.
If ::RealSingleControlParameter is used and has no extra configuration.@n
its configuration should be
- JSON configuration
@code
"ControlParameter" : {
    "classname" : "RealSingleControlParameter"
}
@endcode
.
*/
    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        auto init_config = config.get_config("initial_value");
        std::optional<Object> parsed_constant;
        std::shared_ptr<Function<Object>> parsed_function;
        Object parsed_object{};

        if (init_config.is_null()) {
            // initial value omitted: keep default value of Object type
        }
        else if (init_config.is_number()) {
            if constexpr (std::is_integral_v<Object>) {
                if (!init_config.is_number_integer()) {
                    throw std::invalid_argument(
                        "Invalid SingleControlParameter \"initial_value\": expected an integer number, Function object, or null.");
                }
                const double raw = init_config.get_double_value();
                if (!std::isfinite(raw) ||
                    raw < static_cast<double>(std::numeric_limits<Object>::min()) ||
                    raw > static_cast<double>(std::numeric_limits<Object>::max())) {
                    throw std::invalid_argument(
                        "Invalid SingleControlParameter \"initial_value\": integer value is out of representable range.");
                }
            }
            parsed_object = init_config.get_value<Object>();
            parsed_constant = parsed_object;
        }
        else if (init_config.is_object()) {
            parsed_function = make_and_setup_type<Function<Object>>(init_config, pm);
            if (!parsed_function) {
                throw std::invalid_argument(
                    "Invalid SingleControlParameter \"initial_value\": incompatible Function type.");
            }
        }
        else {
            throw std::invalid_argument(
                "Invalid SingleControlParameter \"initial_value\": expected a number, Function object, or null.");
        }

        object_ = parsed_object;
        already_generated_ = false;
        constant_initial_value_ = parsed_constant;
        initial_function_ = std::move(parsed_function);
    }

    std::optional<Object> constant_initial_value() const override
    {
        return constant_initial_value_;
    }

    std::shared_ptr<Function<Object>> initial_value_function() const override
    {
        return initial_function_;
    }

/**
@brief Configure an explicit constant initial value and clear any initial-value Function.

Stores @p initial_value and resets the already-generated flag.
*/
    void set_initial_value(Object initial_value)
    {
        object_ = initial_value;
        already_generated_ = false;
        constant_initial_value_ = initial_value;
        initial_function_.reset();
    }
/**
@brief Configure a Function-based initial value and clear any constant initial value.
@param initial_function Non-null Function stored directly without cloning.
@exception std::invalid_argument if @p initial_function is null (preserving prior state).
*/
    void set_initial_value(std::shared_ptr<Function<Object>> initial_function)
    {
        if (!initial_function) {
            throw std::invalid_argument(
                "SingleControlParameter requires a non-null initial_value Function.");
        }
        object_ = Object{};
        already_generated_ = false;
        constant_initial_value_.reset();
        initial_function_ = std::move(initial_function);
    }
/**
@brief Clear any configured constant or Function-based initial value.

Resets stored object to default-initialized @c Object{} and resets the
already-generated flag.
*/
    void clear_initial_value()
    {
        object_ = Object{};
        already_generated_ = false;
        constant_initial_value_.reset();
        initial_function_.reset();
    }

/**
@name object access
*/
///@{
    void set_initial_object(const Object& object, std::size_t /*index*/) override
    {
        object_ = object;
        already_generated_ = false;
    }
/**
@copydoc ControlParameter::save()

It ignores @a index because there is only one object
and set flag of already generated.
*/
    void save(const Object& object, std::size_t index) override
    {
        object_ = object;
        already_generated_ = true;
    }
/**
@copydoc ControlParameter::load()

It ignores @a index because there is only one object.
*/
    Object load(std::size_t index) const override
    {
        return object_;
    }
///@}

/**
@name object quantity
*/
///@{
/**
@copydoc ControlParameter::number_of_objects()

It always returns 1 because there is exactly one object.
*/
    std::size_t number_of_objects() const override
    {
        return 1;
    }
///@}

/**
@copydoc ControlParameter::is_already_generated()

It ignores @a index because there is only one object needed to check.
*/
    bool is_already_generated(std::size_t index) const override
    {
        return already_generated_;
    }
/**
@copydoc ControlParameter::reset_already_generated()

It ignores @a index because there is only one object needed to check.
*/
    void reset_already_generated(std::size_t /*index*/) override
    {
        already_generated_ = false;
    }

    void reset_all_already_generated() override
    {
        already_generated_ = false;
    }

private:

/// The stored object.
    Object object_;
/// The flag of already generated
    bool already_generated_;
/// Optional Function prototype/instance used by ControlMechanism during init().
    std::shared_ptr<Function<Object>> initial_function_;
/// Optional explicitly configured numeric constant initial_value.
    std::optional<Object> constant_initial_value_;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<SingleControlParameter>(*this);
    }
};

/**
@brief SingleControlParameter template specialization for non-arithmetic type.
@tparam T The type of the object is the non-arithmetic type.

This template specialization does NOT have the member configuration
named "initial_value". It inherits the default metadata accessors
(constant_initial_value() returning @c std::nullopt, initial_value_function()
returning @c nullptr) and no-op BaseControlParameter::init().

@par The configuration
SingleControlParameter template specialization has no extra configurations.@n
See setup() for the details.

@sa SingleControlParameter.
*/
template<typename T>
class SingleControlParameter<T, std::enable_if_t<!std::is_arithmetic<T>::value>>
    : public ControlParameter<T>
{
public:

/// The type of the object.
    using Object = typename ControlParameter<T>::Object;

    SingleControlParameter() : already_generated_(false) {}
    SingleControlParameter(const SingleControlParameter& rhs) = default;

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<SingleControlParameter> clone() const
    {
        return std::dynamic_pointer_cast<SingleControlParameter>(clone_impl());
    }
/**
@brief Set up the internal states.

If ::RealControlSingleControlParameter is used.@n
its configuration should be
- JSON configuration
@code
"ControlParameter" : {
    "classname" : "RealControlSingleControlParameter"
}
@endcode
.
*/
    void setup(const Configuration& /*config*/, const PrototypeManager& /*pm*/) override
    {
        object_ = Object{};
        already_generated_ = false;
    }
/**
@name object access
*/
///@{
    void set_initial_object(const Object& object, std::size_t /*index*/) override
    {
        object_ = object;
        already_generated_ = false;
    }
/**
@copydoc ControlParameter::save()

It ignores @a index because there is only one object
and set flag of already generated.
*/
    void save(const Object& object, std::size_t index) override
    {
        object_ = object;
        already_generated_ = true;
    }
/**
@copydoc ControlParameter::load()

It ignores @a index because there is only one object.
*/
    Object load(std::size_t index) const override
    {
        return object_;
    }
///@}

/**
@name object quantity
*/
///@{
/**
@copydoc ControlParameter::number_of_objects()

It always returns 1 because there is exactly one object.
*/
    std::size_t number_of_objects() const override
    {
        return 1;
    }
///@}

/**
@copydoc ControlParameter::is_already_generated()

It ignores @a index because there is only one object needed to check.
*/
    bool is_already_generated(std::size_t index) const override
    {
        return already_generated_;
    }
/**
@copydoc ControlParameter::reset_already_generated()

It ignores @a index because there is only one object needed to check.
*/
    void reset_already_generated(std::size_t /*index*/) override
    {
        already_generated_ = false;
    }

    void reset_all_already_generated() override
    {
        already_generated_ = false;
    }

private:

/// The stored object.
    Object object_;
/// The flag of already generated
    bool already_generated_;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<SingleControlParameter>(*this);
    }
};

/**
@brief IntegerSingleControlParameter is the SingleControlParameter that
controls the integer number.
*/
using IntegerSingleControlParameter = SingleControlParameter<int>;
/**
@brief RealSingleControlParameter is the SingleControlParameter that
controls the real number.
*/
using RealSingleControlParameter = SingleControlParameter<double>;
/**
@brief IntegerControlSingleControlParameter is the SingleControlParameter that
controls the ::IntegerFunction.
*/
using IntegerControlSingleControlParameter = SingleControlParameter<std::shared_ptr<IntegerFunction>>;
/**
@brief RealControlSingleControlParameter is the SingleControlParameter that
controls the ::RealFunction.
*/
using RealControlSingleControlParameter = SingleControlParameter<std::shared_ptr<RealFunction>>;

}

#endif // SINGLE_CONTROL_PARAMETER_H
