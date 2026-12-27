#ifndef MULTIPLE_CONTROL_PARAMETER_H
#define MULTIPLE_CONTROL_PARAMETER_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>
#include "ControlParameter.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "cm/cf/func/Function.h"

namespace adef {

/**
@brief MultipleControlParameter manages multiple objects.
@tparam T The type of the object.

@par The configuration
MultipleControlParameter has extra configurations:
- member
    - name: "number_of_objects"
    - value: <tt>unsigned int</tt>
- member
    - name: "initial_value"
    - value: nothing or number configurations or
             object configurations which is the class derived from
             Function.
.
See setup() for the details.
*/
template<typename T, typename Enable = void>
class MultipleControlParameter : public ControlParameter<T>
{
public:

/// The type of the object.
    using Object = typename ControlParameter<T>::Object;

    MultipleControlParameter() = default;
/**
@brief Construct a MultipleControlParameter with @p number_of_objects default-initialized slots.
@param number_of_objects Number of managed object slots.
*/
    explicit MultipleControlParameter(unsigned int number_of_objects) :
        objects_(number_of_objects, Object{}),
        already_generated_(number_of_objects, false)
    {
    }
/**
@brief Construct a MultipleControlParameter with @p number_of_objects slots initialized to a constant value.
@param number_of_objects Number of managed object slots.
@param initial_value Constant initial value applied to all slots.
*/
    MultipleControlParameter(unsigned int number_of_objects, Object initial_value) :
        objects_(number_of_objects, initial_value),
        already_generated_(number_of_objects, false),
        constant_initial_value_(initial_value)
    {
    }
/**
@brief Construct a MultipleControlParameter with @p number_of_objects slots and a Function-based initial value.
@param number_of_objects Number of managed object slots.
@param initial_function Non-null Function stored directly (without cloning) and
       executed by ControlMechanism during init().
@exception std::invalid_argument if @p initial_function is null.
*/
    MultipleControlParameter(unsigned int number_of_objects,
                             std::shared_ptr<Function<Object>> initial_function) :
        objects_(number_of_objects, Object{}),
        already_generated_(number_of_objects, false)
    {
        set_initial_value(std::move(initial_function));
    }
    MultipleControlParameter(const MultipleControlParameter& rhs) :
        ControlParameter<T>(rhs),
        objects_(rhs.objects_),
        already_generated_(rhs.already_generated_),
        initial_function_(rhs.initial_function_ ? rhs.initial_function_->clone() : nullptr),
        constant_initial_value_(rhs.constant_initial_value_)
    {
    }

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<MultipleControlParameter> clone() const
    {
        return std::dynamic_pointer_cast<MultipleControlParameter>(clone_impl());
    }
/**
@brief Set up the internal states.

If ::RealMultipleControlParameter is used and has the following configuration:
- number_of_objects: 100
- initial_value: 0.5
.
its configuration should be
- JSON configuration
@code
"ControlParameter" : {
    "classname" : "RealMultipleControlParameter",
    "number_of_objects" : 100,
    "initial_value" : 0.5
}
@endcode
.
If ::RealMultipleControlParameter is used and has the following configuration:
- number_of_objects: 100
- initial_value: RealNormalDisFunction of mean 0.0 and
                 standard deviation 1.0
.
its configuration should be
- JSON configuration
@code
"ControlParameter" : {
    "classname" : "RealMultipleControlParameter",
    "number_of_objects" : 100,
    "initial_value" : {
        "classname" : "RealNormalDisFunction",
        "mean" : {
            "classname" : "RealConstantFunction",
            "object" : 0.0
        },
        "stddev" : {
            "classname" : "RealConstantFunction",
            "object" : 1.0
        }
    }
}
@endcode
.
If ::RealMultipleControlParameter is used and has the following configuration:
- number_of_objects: 100
.
its configuration should be
- JSON configuration
@code
"ControlParameter" : {
    "classname" : "RealMultipleControlParameter",
    "number_of_objects" : 100
}
@endcode
.
*/
    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        const auto size = config.get_uint_value("number_of_objects");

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
                        "Invalid MultipleControlParameter \"initial_value\": expected an integer number, Function object, or null.");
                }
                const double raw = init_config.get_double_value();
                if (!std::isfinite(raw) ||
                    raw < static_cast<double>(std::numeric_limits<Object>::min()) ||
                    raw > static_cast<double>(std::numeric_limits<Object>::max())) {
                    throw std::invalid_argument(
                        "Invalid MultipleControlParameter \"initial_value\": integer value is out of representable range.");
                }
            }
            parsed_object = init_config.get_value<Object>();
            parsed_constant = parsed_object;
        }
        else if (init_config.is_object()) {
            parsed_function = make_and_setup_type<Function<Object>>(init_config, pm);
            if (!parsed_function) {
                throw std::invalid_argument(
                    "Invalid MultipleControlParameter \"initial_value\": incompatible Function type.");
            }
        }
        else {
            throw std::invalid_argument(
                "Invalid MultipleControlParameter \"initial_value\": expected a number, Function object, or null.");
        }

        objects_.assign(size, parsed_object);
        already_generated_.assign(size, false);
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
@brief Resize managed object storage and reset already-generated flags.

All slots are initialized to the configured constant initial value (if any) or
default-initialized @c Object{} otherwise.
*/
    void set_number_of_objects(unsigned int number_of_objects)
    {
        const Object fill_value = constant_initial_value_.value_or(Object{});
        objects_.assign(number_of_objects, fill_value);
        already_generated_.assign(number_of_objects, false);
    }
/**
@brief Configure an explicit constant initial value and clear any initial-value Function.

Populates all current slots with @p initial_value and resets already-generated flags.
*/
    void set_initial_value(Object initial_value)
    {
        objects_.assign(objects_.size(), initial_value);
        already_generated_.assign(already_generated_.size(), false);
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
                "MultipleControlParameter requires a non-null initial_value Function.");
        }
        objects_.assign(objects_.size(), Object{});
        already_generated_.assign(already_generated_.size(), false);
        constant_initial_value_.reset();
        initial_function_ = std::move(initial_function);
    }
/**
@brief Clear any configured constant or Function-based initial value.

Resets all current slots to default-initialized @c Object{} and resets
already-generated flags.
*/
    void clear_initial_value()
    {
        objects_.assign(objects_.size(), Object{});
        already_generated_.assign(already_generated_.size(), false);
        constant_initial_value_.reset();
        initial_function_.reset();
    }
/**
@name object access
*/
///@{
    void set_initial_object(const Object& object, std::size_t index) override
    {
        objects_.at(index) = object;
        already_generated_.at(index) = false;
    }
    void save(const Object& object, std::size_t index) override
    {
        objects_.at(index) = object;
        already_generated_.at(index) = true;
    }

    Object load(std::size_t index) const override
    {
        return objects_.at(index);
    }
///@}

/**
@name object quantity
*/
///@{
    std::size_t number_of_objects() const override
    {
        return objects_.size();
    }
///@}

    bool is_already_generated(std::size_t index) const override
    {
        return already_generated_.at(index);
    }

    void reset_already_generated(std::size_t index) override
    {
        already_generated_.at(index) = false;
    }

    void reset_all_already_generated() override
    {
        std::fill(already_generated_.begin(), already_generated_.end(), false);
    }

private:

/// The list of stored objects.
    std::vector<Object> objects_;
/// The flag of already generated
    std::vector<bool> already_generated_;
/// Optional Function prototype/instance used by ControlMechanism during init().
    std::shared_ptr<Function<Object>> initial_function_;
/// Optional explicitly configured numeric constant initial_value.
    std::optional<Object> constant_initial_value_;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<MultipleControlParameter>(*this);
    }
};

/**
@brief MultipleControlParameter template specialization for non-arithmetic type.
@tparam T The type of the object is the non-arithmetic type.

This template specialization does NOT have the member configuration
named "initial_value". It inherits the default metadata accessors
(constant_initial_value() returning @c std::nullopt, initial_value_function()
returning @c nullptr) and no-op BaseControlParameter::init().

@par The configuration
MultipleControlParameter template specialization has extra configurations:
- member
    - name: "number_of_objects"
    - value: <tt>unsigned int</tt>
.
See setup() for the details.

@sa MultipleControlParameter.
*/
template<typename T>
class MultipleControlParameter<T, std::enable_if_t<!std::is_arithmetic<T>::value>>
    : public ControlParameter<T>
{
public:

/// The type of the object.
    using Object = typename ControlParameter<T>::Object;

    MultipleControlParameter() = default;
/**
@brief Construct a MultipleControlParameter with @p number_of_objects default-initialized slots.
@param number_of_objects Number of managed object slots.
*/
    explicit MultipleControlParameter(unsigned int number_of_objects) :
        objects_(number_of_objects, Object{}),
        already_generated_(number_of_objects, false)
    {
    }
    MultipleControlParameter(const MultipleControlParameter& rhs) = default;

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<MultipleControlParameter> clone() const
    {
        return std::dynamic_pointer_cast<MultipleControlParameter>(clone_impl());
    }
/**
@brief Set up the internal states.

If ::RealControlMultipleControlParameter is used and
has the following configuration:
- number_of_objects: 100
.
its configuration should be
- JSON configuration
@code
"ControlParameter" : {
    "classname" : "RealControlMultipleControlParameter",
    "number_of_objects" : 100
}
@endcode
.
*/
    void setup(const Configuration& config, const PrototypeManager& /*pm*/) override
    {
        const auto size = config.get_uint_value("number_of_objects");
        set_number_of_objects(size);
    }

/**
@brief Resize managed object storage to @p number_of_objects default-initialized slots
and reset already-generated flags.
*/
    void set_number_of_objects(unsigned int number_of_objects)
    {
        objects_.assign(number_of_objects, Object{});
        already_generated_.assign(number_of_objects, false);
    }

/**
@name object access
*/
///@{
    void set_initial_object(const Object& object, std::size_t index) override
    {
        objects_.at(index) = object;
        already_generated_.at(index) = false;
    }
    void save(const Object& object, std::size_t index) override
    {
        objects_.at(index) = object;
        already_generated_.at(index) = true;
    }

    Object load(std::size_t index) const override
    {
        return objects_.at(index);
    }
///@}

/**
@name object quantity
*/
///@{
    std::size_t number_of_objects() const override
    {
        return objects_.size();
    }
///@}

    bool is_already_generated(std::size_t index) const override
    {
        return already_generated_.at(index);
    }

    void reset_already_generated(std::size_t index) override
    {
        already_generated_.at(index) = false;
    }

    void reset_all_already_generated() override
    {
        std::fill(already_generated_.begin(), already_generated_.end(), false);
    }

private:

/// The list of stored objects.
    std::vector<Object> objects_;
/// The flag of already generated
    std::vector<bool> already_generated_;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<MultipleControlParameter>(*this);
    }
};

/**
@brief IntegerMultipleControlParameter is the MultipleControlParameter that
controls the integer number.
*/
using IntegerMultipleControlParameter = MultipleControlParameter<int>;
/**
@brief RealMultipleControlParameter is the MultipleControlParameter that
controls the real number.
*/
using RealMultipleControlParameter = MultipleControlParameter<double>;
/**
@brief IntegerControlMultipleControlParameter is the MultipleControlParameter that
controls the ::IntegerFunction.
*/
using IntegerControlMultipleControlParameter = MultipleControlParameter<std::shared_ptr<IntegerFunction>>;
/**
@brief RealControlMultipleControlParameter is the MultipleControlParameter that
controls the ::RealFunction.
*/
using RealControlMultipleControlParameter = MultipleControlParameter<std::shared_ptr<RealFunction>>;

}

#endif // MULTIPLE_CONTROL_PARAMETER_H
