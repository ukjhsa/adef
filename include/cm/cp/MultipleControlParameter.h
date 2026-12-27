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
@brief Multi-slot ControlParameter for arithmetic types.

@par JSON configuration
- @c "number_of_objects": @c unsigned int slot count.
- @c "initial_value" (optional): numeric constant, Function<Object> object, or @c null.
*/
template<typename T, typename Enable = void>
class MultipleControlParameter : public ControlParameter<T>
{
public:

    using Object = typename ControlParameter<T>::Object;

    MultipleControlParameter() = default;

    explicit MultipleControlParameter(unsigned int number_of_objects) :
        objects_(number_of_objects, Object{}),
        already_generated_(number_of_objects, false)
    {
    }

    MultipleControlParameter(unsigned int number_of_objects, Object initial_value) :
        objects_(number_of_objects, initial_value),
        already_generated_(number_of_objects, false),
        constant_initial_value_(initial_value)
    {
    }

    /**
    @brief Stores @p initial_function directly without cloning for execution by ControlMechanism::init().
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

    std::shared_ptr<MultipleControlParameter> clone() const
    {
        return std::dynamic_pointer_cast<MultipleControlParameter>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        const auto object_count = config.get_uint_value("number_of_objects");
        auto parsed = parse_initial_value(config, pm);

        objects_.assign(object_count, parsed.value);
        already_generated_.assign(object_count, false);
        constant_initial_value_ = parsed.constant;
        initial_function_ = std::move(parsed.function);
    }

    std::optional<Object> constant_initial_value() const override
    {
        return constant_initial_value_;
    }

    std::shared_ptr<Function<Object>> initial_value_function() const override
    {
        return initial_function_;
    }

    /// Resizes storage, filling slots with constant_initial_value() (or @c Object{}) and resetting already_generated flags.
    void set_number_of_objects(unsigned int number_of_objects)
    {
        const Object fill_value = constant_initial_value_.value_or(Object{});
        objects_.assign(number_of_objects, fill_value);
        already_generated_.assign(number_of_objects, false);
    }

    /// Sets a constant initial value across all slots, clearing any initial-value Function and resetting already_generated flags.
    void set_initial_value(Object initial_value)
    {
        objects_.assign(objects_.size(), initial_value);
        already_generated_.assign(already_generated_.size(), false);
        constant_initial_value_ = initial_value;
        initial_function_.reset();
    }

    /**
    @brief Stores @p initial_function directly without cloning, clearing any constant initial value
           and resetting all slots and flags (preserving prior state on failure).
    @exception std::invalid_argument if @p initial_function is null.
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

    /// Clears configured initial value, resetting all slots to @c Object{} and already_generated flags to @c false.
    void clear_initial_value()
    {
        objects_.assign(objects_.size(), Object{});
        already_generated_.assign(already_generated_.size(), false);
        constant_initial_value_.reset();
        initial_function_.reset();
    }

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

    std::size_t number_of_objects() const override
    {
        return objects_.size();
    }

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

    struct ParsedInitialValue
    {
        Object value{};
        std::optional<Object> constant;
        std::shared_ptr<Function<Object>> function;
    };

    static bool has_configured_initial_value(const Configuration& initial_value_config)
    {
        return !initial_value_config.is_null();
    }

    static bool is_representable_integer(double value)
    {
        return std::isfinite(value) &&
               value >= static_cast<double>(std::numeric_limits<Object>::min()) &&
               value <= static_cast<double>(std::numeric_limits<Object>::max());
    }

    static Object parse_numeric_initial_value(const Configuration& initial_value_config)
    {
        if constexpr (std::is_integral_v<Object>) {
            if (!initial_value_config.is_number_integer()) {
                throw std::invalid_argument(
                    "Invalid MultipleControlParameter \"initial_value\": expected an integer number, Function object, or null.");
            }
            const double raw_value = initial_value_config.get_double_value();
            if (!is_representable_integer(raw_value)) {
                throw std::invalid_argument(
                    "Invalid MultipleControlParameter \"initial_value\": integer value is out of representable range.");
            }
        }
        return initial_value_config.get_value<Object>();
    }

    static ParsedInitialValue parse_initial_value(const Configuration& config,
                                                  const PrototypeManager& pm)
    {
        auto initial_value_config = config.get_config("initial_value");
        ParsedInitialValue parsed;
        if (!has_configured_initial_value(initial_value_config)) {
            return parsed;
        }
        if (initial_value_config.is_number()) {
            parsed.value = parse_numeric_initial_value(initial_value_config);
            parsed.constant = parsed.value;
            return parsed;
        }
        if (initial_value_config.is_object()) {
            parsed.function = make_and_setup_type<Function<Object>>(initial_value_config, pm);
            if (!parsed.function) {
                throw std::invalid_argument(
                    "Invalid MultipleControlParameter \"initial_value\": incompatible Function type.");
            }
            return parsed;
        }
        throw std::invalid_argument(
            "Invalid MultipleControlParameter \"initial_value\": expected a number, Function object, or null.");
    }

    std::vector<Object> objects_;
    std::vector<bool> already_generated_;
    std::shared_ptr<Function<Object>> initial_function_;
    std::optional<Object> constant_initial_value_;

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<MultipleControlParameter>(*this);
    }
};

/**
@brief Non-arithmetic specialization; configures @c "number_of_objects" only and does not accept @c "initial_value".
*/
template<typename T>
class MultipleControlParameter<T, std::enable_if_t<!std::is_arithmetic<T>::value>>
    : public ControlParameter<T>
{
public:

    using Object = typename ControlParameter<T>::Object;

    MultipleControlParameter() = default;

    explicit MultipleControlParameter(unsigned int number_of_objects) :
        objects_(number_of_objects, Object{}),
        already_generated_(number_of_objects, false)
    {
    }
    MultipleControlParameter(const MultipleControlParameter& rhs) = default;

    std::shared_ptr<MultipleControlParameter> clone() const
    {
        return std::dynamic_pointer_cast<MultipleControlParameter>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager&) override
    {
        const auto object_count = config.get_uint_value("number_of_objects");
        set_number_of_objects(object_count);
    }

    /// Resizes storage to default-initialized slots and resets already_generated flags.
    void set_number_of_objects(unsigned int number_of_objects)
    {
        objects_.assign(number_of_objects, Object{});
        already_generated_.assign(number_of_objects, false);
    }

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

    std::size_t number_of_objects() const override
    {
        return objects_.size();
    }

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

    std::vector<Object> objects_;
    std::vector<bool> already_generated_;

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<MultipleControlParameter>(*this);
    }
};

using IntegerMultipleControlParameter = MultipleControlParameter<int>;
using RealMultipleControlParameter = MultipleControlParameter<double>;
using IntegerControlMultipleControlParameter = MultipleControlParameter<std::shared_ptr<IntegerFunction>>;
using RealControlMultipleControlParameter = MultipleControlParameter<std::shared_ptr<RealFunction>>;

}

#endif
