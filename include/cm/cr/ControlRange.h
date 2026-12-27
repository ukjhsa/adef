#ifndef CONTROL_RANGE_H
#define CONTROL_RANGE_H

#include <cmath>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include "Prototype.h"
#include "cm/ControlledObject.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "cm/cf/func/Function.h"

namespace adef {

/**
@brief Valid finite numeric domain for arithmetic @tparam T (rejects NaN and infinity).

Default-constructed ControlRange represents the unbounded finite domain @f$(-\infty, +\infty)@f$.

@par JSON configuration (all fields optional)
- @c "lower_bound" / @c "upper_bound": finite number matching @c Object, or @c null / omitted for unbounded.
- @c "lower_inclusive" / @c "upper_inclusive": @c bool (default @c true when the
  corresponding bound is present; rejected if that bound is omitted or @c null).
*/
template<typename T, typename Enable = void>
class ControlRange : public Prototype
{
public:

    using Object = typename ControlledObject<T>::Object;

    ControlRange() = default;

    /**
    @exception std::invalid_argument if bounds are non-finite or define an invalid/empty range.
    */
    ControlRange(Object lower_bound,
                 Object upper_bound,
                 bool lower_inclusive = true,
                 bool upper_inclusive = true)
    {
        set_bounds(lower_bound, upper_bound, lower_inclusive, upper_inclusive);
    }
    ControlRange(const ControlRange& rhs) = default;

    std::shared_ptr<ControlRange> clone() const
    {
        return std::dynamic_pointer_cast<ControlRange>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager&) override
    {
        const auto lower_bound = parse_optional_bound(config, "lower_bound");
        const auto upper_bound = parse_optional_bound(config, "upper_bound");
        const bool lower_inclusive =
            parse_optional_inclusive(config, "lower_inclusive", "lower_bound",
                                     lower_bound.has_value());
        const bool upper_inclusive =
            parse_optional_inclusive(config, "upper_inclusive", "upper_bound",
                                     upper_bound.has_value());

        set_bounds(lower_bound, upper_bound, lower_inclusive, upper_inclusive);
    }

    /**
    @brief Atomically configures bounds and inclusivity, preserving prior state on failure.
    @exception std::invalid_argument if bounds are non-finite or define an invalid/empty range.
    */
    void set_bounds(std::optional<Object> lower_bound,
                    std::optional<Object> upper_bound,
                    bool lower_inclusive = true,
                    bool upper_inclusive = true)
    {
        const bool effective_lower_inclusive = lower_bound.has_value() && lower_inclusive;
        const bool effective_upper_inclusive = upper_bound.has_value() && upper_inclusive;
        validate_bounds(lower_bound, upper_bound,
                        effective_lower_inclusive, effective_upper_inclusive);

        lower_bound_ = lower_bound;
        upper_bound_ = upper_bound;
        lower_inclusive_ = effective_lower_inclusive;
        upper_inclusive_ = effective_upper_inclusive;
    }

    /// @exception std::invalid_argument if the resulting bounds are invalid or empty.
    void set_lower_bound(Object lower_bound, bool inclusive = true)
    {
        set_bounds(lower_bound, upper_bound_, inclusive, upper_inclusive_);
    }

    void clear_lower_bound()
    {
        set_bounds(std::nullopt, upper_bound_, false, upper_inclusive_);
    }

    /// @exception std::invalid_argument if the resulting bounds are invalid or empty.
    void set_upper_bound(Object upper_bound, bool inclusive = true)
    {
        set_bounds(lower_bound_, upper_bound, lower_inclusive_, inclusive);
    }

    void clear_upper_bound()
    {
        set_bounds(lower_bound_, std::nullopt, lower_inclusive_, false);
    }

    bool has_lower_bound() const noexcept { return lower_bound_.has_value(); }
    bool has_upper_bound() const noexcept { return upper_bound_.has_value(); }
    const std::optional<Object>& lower_bound() const noexcept { return lower_bound_; }
    const std::optional<Object>& upper_bound() const noexcept { return upper_bound_; }

    /// Returns @c true only when a lower bound is present and inclusive.
    bool is_lower_inclusive() const noexcept
    {
        return lower_bound_.has_value() && lower_inclusive_;
    }

    /// Returns @c true only when an upper bound is present and inclusive.
    bool is_upper_inclusive() const noexcept
    {
        return upper_bound_.has_value() && upper_inclusive_;
    }

    bool is_bounded() const noexcept
    {
        return lower_bound_.has_value() && upper_bound_.has_value();
    }

    bool is_unbounded() const noexcept
    {
        return !lower_bound_.has_value() && !upper_bound_.has_value();
    }

    /// Returns @c true iff @p object is finite and lies within the configured bounds.
    bool is_valid(const Object& object) const
    {
        if constexpr (std::is_floating_point_v<Object>) {
            if (!std::isfinite(object)) {
                return false;
            }
        }
        return satisfies_lower_bound(object) && satisfies_upper_bound(object);
    }

private:

    std::optional<Object> lower_bound_;
    std::optional<Object> upper_bound_;
    bool lower_inclusive_ = false;
    bool upper_inclusive_ = false;

    bool satisfies_lower_bound(const Object& object) const
    {
        if (!lower_bound_.has_value()) {
            return true;
        }
        return lower_inclusive_
            ? !(object < *lower_bound_)
            : (object > *lower_bound_);
    }

    bool satisfies_upper_bound(const Object& object) const
    {
        if (!upper_bound_.has_value()) {
            return true;
        }
        return upper_inclusive_
            ? !(object > *upper_bound_)
            : (object < *upper_bound_);
    }

    static bool is_representable_integer(double value)
    {
        return std::isfinite(value) &&
               value >= static_cast<double>(std::numeric_limits<Object>::min()) &&
               value <= static_cast<double>(std::numeric_limits<Object>::max());
    }

    static std::optional<Object> parse_optional_bound(const Configuration& config,
                                                      const std::string& name)
    {
        auto bound_config = config.get_config(name);
        if (bound_config.is_null()) {
            return std::nullopt;
        }
        if constexpr (std::is_integral_v<Object>) {
            if (!bound_config.is_number_integer()) {
                throw std::invalid_argument(
                    "Invalid ControlRange \"" + name + "\": expected an integer number or null.");
            }
            const double raw_value = bound_config.get_double_value();
            if (!is_representable_integer(raw_value)) {
                throw std::invalid_argument(
                    "Invalid ControlRange \"" + name + "\": integer value is out of representable range.");
            }
            return bound_config.get_value<Object>();
        }
        else {
            if (!bound_config.is_number()) {
                throw std::invalid_argument(
                    "Invalid ControlRange \"" + name + "\": expected a finite number or null.");
            }
            return bound_config.get_value<Object>();
        }
    }

    static bool parse_optional_inclusive(const Configuration& config,
                                         const std::string& inclusive_name,
                                         const std::string& bound_name,
                                         bool has_bound)
    {
        auto inclusive_config = config.get_config(inclusive_name);
        if (inclusive_config.is_null()) {
            return has_bound;
        }
        if (!inclusive_config.is_boolean()) {
            throw std::invalid_argument(
                "Invalid ControlRange \"" + inclusive_name + "\": expected a boolean.");
        }
        if (!has_bound) {
            throw std::invalid_argument(
                "Invalid ControlRange \"" + inclusive_name +
                "\": cannot specify endpoint inclusivity when \"" + bound_name +
                "\" is omitted or null.");
        }
        return inclusive_config.get_bool_value();
    }

    static void validate_single_sided_bounds(const std::optional<Object>& lower_bound,
                                             const std::optional<Object>& upper_bound,
                                             bool lower_inclusive,
                                             bool upper_inclusive)
    {
        if constexpr (std::is_floating_point_v<Object>) {
            if (lower_bound.has_value() && !std::isfinite(*lower_bound)) {
                throw std::invalid_argument(
                    "Invalid ControlRange \"lower_bound\": value must be finite.");
            }
            if (upper_bound.has_value() && !std::isfinite(*upper_bound)) {
                throw std::invalid_argument(
                    "Invalid ControlRange \"upper_bound\": value must be finite.");
            }
            if (lower_bound.has_value() && !lower_inclusive &&
                *lower_bound == std::numeric_limits<Object>::max()) {
                throw std::invalid_argument(
                    "Invalid ControlRange: open lower_bound leaves no representable finite values.");
            }
            if (upper_bound.has_value() && !upper_inclusive &&
                *upper_bound == std::numeric_limits<Object>::lowest()) {
                throw std::invalid_argument(
                    "Invalid ControlRange: open upper_bound leaves no representable finite values.");
            }
        }
        if constexpr (std::is_integral_v<Object>) {
            if (lower_bound.has_value() && !lower_inclusive &&
                *lower_bound == std::numeric_limits<Object>::max()) {
                throw std::invalid_argument(
                    "Invalid ControlRange: open lower_bound leaves no representable integer values.");
            }
            if (upper_bound.has_value() && !upper_inclusive &&
                *upper_bound == std::numeric_limits<Object>::min()) {
                throw std::invalid_argument(
                    "Invalid ControlRange: open upper_bound leaves no representable integer values.");
            }
        }
    }

    static void validate_bounded_interval(Object lower_bound,
                                          Object upper_bound,
                                          bool lower_inclusive,
                                          bool upper_inclusive)
    {
        if (lower_bound > upper_bound) {
            throw std::invalid_argument(
                "Invalid ControlRange: lower_bound must not exceed upper_bound.");
        }
        if (lower_bound == upper_bound && (!lower_inclusive || !upper_inclusive)) {
            throw std::invalid_argument(
                "Invalid ControlRange: equal bounds require both endpoints to be inclusive.");
        }
        if constexpr (std::is_integral_v<Object>) {
            if (!lower_inclusive && !upper_inclusive &&
                (lower_bound + Object{1}) >= upper_bound) {
                throw std::invalid_argument(
                    "Invalid ControlRange: open integer interval contains no integer values.");
            }
        }
        if constexpr (std::is_floating_point_v<Object>) {
            if (!lower_inclusive && !upper_inclusive &&
                !(std::nextafter(lower_bound, upper_bound) < upper_bound)) {
                throw std::invalid_argument(
                    "Invalid ControlRange: open floating-point interval contains no representable values.");
            }
        }
    }

    static void validate_bounds(const std::optional<Object>& lower_bound,
                                const std::optional<Object>& upper_bound,
                                bool lower_inclusive,
                                bool upper_inclusive)
    {
        validate_single_sided_bounds(
            lower_bound, upper_bound, lower_inclusive, upper_inclusive);
        if (lower_bound.has_value() && upper_bound.has_value()) {
            validate_bounded_interval(
                *lower_bound, *upper_bound, lower_inclusive, upper_inclusive);
        }
    }

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<ControlRange>(*this);
    }
};

/**
@brief Non-arithmetic specialization; accepts all objects (is_valid() always returns @c true) with no JSON keys.
*/
template<typename T>
class ControlRange<T, std::enable_if_t<!std::is_arithmetic<T>::value>>
    : public Prototype
{
public:

    using Object = typename ControlledObject<T>::Object;

    std::shared_ptr<ControlRange> clone() const
    {
        return std::dynamic_pointer_cast<ControlRange>(clone_impl());
    }

    void setup(const Configuration&, const PrototypeManager&) override
    {
    }

    bool is_valid(const Object&) const
    {
        return true;
    }

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<ControlRange>(*this);
    }
};

using IntegerControlRange = ControlRange<int>;
using RealControlRange = ControlRange<double>;
using IntegerControlControlRange = ControlRange<std::shared_ptr<IntegerFunction>>;
using RealControlControlRange = ControlRange<std::shared_ptr<RealFunction>>;

}

#endif
