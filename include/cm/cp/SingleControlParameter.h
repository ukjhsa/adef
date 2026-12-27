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
@brief Single-slot ControlParameter for arithmetic types; ignores @c index on all slot operations.

@par JSON configuration
- @c "initial_value" (optional): numeric constant, Function<Object> object, or @c null.
*/
template<typename T, typename Enable = void>
class SingleControlParameter : public ControlParameter<T>
{
public:

    using Object = typename ControlParameter<T>::Object;

    SingleControlParameter() :
        object_{},
        already_generated_(false)
    {
    }

    explicit SingleControlParameter(Object initial_value) :
        object_(initial_value),
        already_generated_(false),
        constant_initial_value_(initial_value)
    {
    }

    /**
    @brief Stores @p initial_function directly without cloning for execution by ControlMechanism::init().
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

    std::shared_ptr<SingleControlParameter> clone() const
    {
        return std::dynamic_pointer_cast<SingleControlParameter>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        auto parsed = parse_initial_value(config, pm);

        object_ = parsed.value;
        already_generated_ = false;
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

    /// Sets a constant initial value, clearing any initial-value Function and resetting already_generated.
    void set_initial_value(Object initial_value)
    {
        object_ = initial_value;
        already_generated_ = false;
        constant_initial_value_ = initial_value;
        initial_function_.reset();
    }

    /**
    @brief Stores @p initial_function directly without cloning, clearing any constant initial value
           and resetting already_generated (preserving prior state on failure).
    @exception std::invalid_argument if @p initial_function is null.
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

    /// Clears configured initial value, resetting storage to @c Object{} and already_generated to @c false.
    void clear_initial_value()
    {
        object_ = Object{};
        already_generated_ = false;
        constant_initial_value_.reset();
        initial_function_.reset();
    }

    void set_initial_object(const Object& object, std::size_t) override
    {
        object_ = object;
        already_generated_ = false;
    }

    void save(const Object& object, std::size_t) override
    {
        object_ = object;
        already_generated_ = true;
    }

    Object load(std::size_t) const override
    {
        return object_;
    }

    std::size_t number_of_objects() const override
    {
        return 1;
    }

    bool is_already_generated(std::size_t) const override
    {
        return already_generated_;
    }

    void reset_already_generated(std::size_t) override
    {
        already_generated_ = false;
    }

    void reset_all_already_generated() override
    {
        already_generated_ = false;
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
                    "Invalid SingleControlParameter \"initial_value\": expected an integer number, Function object, or null.");
            }
            const double raw_value = initial_value_config.get_double_value();
            if (!is_representable_integer(raw_value)) {
                throw std::invalid_argument(
                    "Invalid SingleControlParameter \"initial_value\": integer value is out of representable range.");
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
                    "Invalid SingleControlParameter \"initial_value\": incompatible Function type.");
            }
            return parsed;
        }
        throw std::invalid_argument(
            "Invalid SingleControlParameter \"initial_value\": expected a number, Function object, or null.");
    }

    Object object_;
    bool already_generated_;
    std::shared_ptr<Function<Object>> initial_function_;
    std::optional<Object> constant_initial_value_;

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<SingleControlParameter>(*this);
    }
};

/**
@brief Non-arithmetic specialization; ignores @c index and does not accept @c "initial_value" in JSON.
*/
template<typename T>
class SingleControlParameter<T, std::enable_if_t<!std::is_arithmetic<T>::value>>
    : public ControlParameter<T>
{
public:

    using Object = typename ControlParameter<T>::Object;

    SingleControlParameter() : already_generated_(false) {}
    SingleControlParameter(const SingleControlParameter& rhs) = default;

    std::shared_ptr<SingleControlParameter> clone() const
    {
        return std::dynamic_pointer_cast<SingleControlParameter>(clone_impl());
    }

    void setup(const Configuration&, const PrototypeManager&) override
    {
        object_ = Object{};
        already_generated_ = false;
    }

    void set_initial_object(const Object& object, std::size_t) override
    {
        object_ = object;
        already_generated_ = false;
    }

    void save(const Object& object, std::size_t) override
    {
        object_ = object;
        already_generated_ = true;
    }

    Object load(std::size_t) const override
    {
        return object_;
    }

    std::size_t number_of_objects() const override
    {
        return 1;
    }

    bool is_already_generated(std::size_t) const override
    {
        return already_generated_;
    }

    void reset_already_generated(std::size_t) override
    {
        already_generated_ = false;
    }

    void reset_all_already_generated() override
    {
        already_generated_ = false;
    }

private:

    Object object_;
    bool already_generated_;

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<SingleControlParameter>(*this);
    }
};

using IntegerSingleControlParameter = SingleControlParameter<int>;
using RealSingleControlParameter = SingleControlParameter<double>;
using IntegerControlSingleControlParameter = SingleControlParameter<std::shared_ptr<IntegerFunction>>;
using RealControlSingleControlParameter = SingleControlParameter<std::shared_ptr<RealFunction>>;

}

#endif
