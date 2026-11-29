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
@brief ControlRange manages the valid numeric domain of the object.
@tparam T The type of the object. It is arithmetic type.

ControlRange defines the following interfaces:
- is_valid(): check whether the object is finite and lies in the configured domain.
- has_lower_bound(), has_upper_bound(), lower_bound(), upper_bound(),
  is_lower_inclusive(), is_upper_inclusive(), is_bounded(), is_unbounded():
  read-only boundary metadata for downstream consumers.

Now ADEF support many kinds of ControlRange:
- ::IntegerControlRange
- ::RealControlRange
- ::IntegerControlControlRange
- ::RealControlControlRange

@par Setting
- set_bounds()
- set_lower_bound() / clear_lower_bound()
- set_upper_bound() / clear_upper_bound()

@par The configuration
ControlRange has optional configurations (omitting both bounds configures the
unbounded finite domain @f$(-\infty, +\infty)@f$):
- member (optional)
    - name: "lower_bound"
    - value: finite numeric value matching @c Object (or @c null / omitted for unbounded)
- member (optional)
    - name: "upper_bound"
    - value: finite numeric value matching @c Object (or @c null / omitted for unbounded)
- member (optional; valid only when "lower_bound" is specified)
    - name: "lower_inclusive"
    - value: @c bool (default: @c true when "lower_bound" is present)
- member (optional; valid only when "upper_bound" is specified)
    - name: "upper_inclusive"
    - value: @c bool (default: @c true when "upper_bound" is present)
.
See setup() for the details.
*/
template<typename T, typename Enable = void>
class ControlRange : public Prototype
{
public:

/// The type of the object.
    using Object = typename ControlledObject<T>::Object;

    ControlRange() = default;
    ControlRange(Object lower_bound,
                 Object upper_bound,
                 bool lower_inclusive = true,
                 bool upper_inclusive = true)
    {
        set_bounds(lower_bound, upper_bound, lower_inclusive, upper_inclusive);
    }
    ControlRange(const ControlRange& rhs) = default;

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<ControlRange> clone() const
    {
        return std::dynamic_pointer_cast<ControlRange>(clone_impl());
    }
/**
@brief Set up the internal states.

Closed finite interval @f$[0.0, 1.0]@f$:
@code
"ControlRange" : {
    "classname" : "RealControlRange",
    "lower_bound" : 0.0,
    "upper_bound" : 1.0
}
@endcode

Half-open interval @f$(0.0, 2.0]@f$:
@code
"ControlRange" : {
    "classname" : "RealControlRange",
    "lower_bound" : 0.0,
    "upper_bound" : 2.0,
    "lower_inclusive" : false
}
@endcode

Unbounded finite domain @f$(-\infty, +\infty)@f$:
@code
"ControlRange" : {
    "classname" : "RealControlRange"
}
@endcode
*/
    void setup(const Configuration& config, const PrototypeManager& /*pm*/) override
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
@name Setting
*/
///@{
/**
@brief Atomically configure lower/upper bounds and endpoint inclusivity.
@exception std::invalid_argument if bounds are non-finite or define an invalid/empty range.
*/
    void set_bounds(std::optional<Object> lower_bound,
                    std::optional<Object> upper_bound,
                    bool lower_inclusive = true,
                    bool upper_inclusive = true)
    {
        const bool normalized_lower_inc = lower_bound.has_value() && lower_inclusive;
        const bool normalized_upper_inc = upper_bound.has_value() && upper_inclusive;
        validate_bounds(lower_bound, upper_bound,
                        normalized_lower_inc, normalized_upper_inc);

        lower_bound_ = lower_bound;
        upper_bound_ = upper_bound;
        lower_inclusive_ = normalized_lower_inc;
        upper_inclusive_ = normalized_upper_inc;
    }
/**
@brief Set the lower bound and its inclusivity (defaults to closed).
*/
    void set_lower_bound(Object lower_bound, bool inclusive = true)
    {
        set_bounds(lower_bound, upper_bound_, inclusive, upper_inclusive_);
    }
/**
@brief Clear the lower bound so the range is unbounded below.
*/
    void clear_lower_bound()
    {
        set_bounds(std::nullopt, upper_bound_, false, upper_inclusive_);
    }
/**
@brief Set the upper bound and its inclusivity (defaults to closed).
*/
    void set_upper_bound(Object upper_bound, bool inclusive = true)
    {
        set_bounds(lower_bound_, upper_bound, lower_inclusive_, inclusive);
    }
/**
@brief Clear the upper bound so the range is unbounded above.
*/
    void clear_upper_bound()
    {
        set_bounds(lower_bound_, std::nullopt, lower_inclusive_, false);
    }
///@}

/**
@name Boundary inspection
*/
///@{
/**
@brief Return whether a finite lower bound is configured.
*/
    bool has_lower_bound() const noexcept { return lower_bound_.has_value(); }
/**
@brief Return whether a finite upper bound is configured.
*/
    bool has_upper_bound() const noexcept { return upper_bound_.has_value(); }
/**
@brief Return the optional lower bound value (@c std::nullopt if unbounded below).
*/
    const std::optional<Object>& lower_bound() const noexcept { return lower_bound_; }
/**
@brief Return the optional upper bound value (@c std::nullopt if unbounded above).
*/
    const std::optional<Object>& upper_bound() const noexcept { return upper_bound_; }
/**
@brief Return whether the lower bound is present and closed (inclusive).
*/
    bool is_lower_inclusive() const noexcept
    {
        return lower_bound_.has_value() && lower_inclusive_;
    }
/**
@brief Return whether the upper bound is present and closed (inclusive).
*/
    bool is_upper_inclusive() const noexcept
    {
        return upper_bound_.has_value() && upper_inclusive_;
    }
/**
@brief Return whether both lower and upper bounds are configured.
*/
    bool is_bounded() const noexcept
    {
        return lower_bound_.has_value() && upper_bound_.has_value();
    }
/**
@brief Return whether neither lower nor upper bound is configured.
*/
    bool is_unbounded() const noexcept
    {
        return !lower_bound_.has_value() && !upper_bound_.has_value();
    }
///@}

/**
@brief Check whether the object is finite and lies in the configured range.
@param object The object to be checked.
@return @c true if the object is valid, @c false otherwise.
*/
    bool is_valid(const Object& object) const
    {
        if constexpr (std::is_floating_point_v<Object>) {
            if (!std::isfinite(object)) {
                return false;
            }
        }
        if (lower_bound_.has_value()) {
            if (lower_inclusive_) {
                if (object < *lower_bound_) {
                    return false;
                }
            }
            else {
                if (!(object > *lower_bound_)) {
                    return false;
                }
            }
        }
        if (upper_bound_.has_value()) {
            if (upper_inclusive_) {
                if (object > *upper_bound_) {
                    return false;
                }
            }
            else {
                if (!(object < *upper_bound_)) {
                    return false;
                }
            }
        }
        return true;
    }

private:

/// Optional lower bound of the object (std::nullopt = unbounded below).
    std::optional<Object> lower_bound_;
/// Optional upper bound of the object (std::nullopt = unbounded above).
    std::optional<Object> upper_bound_;
/// Whether lower_bound_ is inclusive when present.
    bool lower_inclusive_ = false;
/// Whether upper_bound_ is inclusive when present.
    bool upper_inclusive_ = false;

private:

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
            const double raw = bound_config.get_double_value();
            if (!std::isfinite(raw) ||
                raw < static_cast<double>(std::numeric_limits<Object>::min()) ||
                raw > static_cast<double>(std::numeric_limits<Object>::max())) {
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
        auto inc_config = config.get_config(inclusive_name);
        if (inc_config.is_null()) {
            return has_bound;
        }
        if (!inc_config.is_boolean()) {
            throw std::invalid_argument(
                "Invalid ControlRange \"" + inclusive_name + "\": expected a boolean.");
        }
        if (!has_bound) {
            throw std::invalid_argument(
                "Invalid ControlRange \"" + inclusive_name +
                "\": cannot specify endpoint inclusivity when \"" + bound_name +
                "\" is omitted or null.");
        }
        return inc_config.get_bool_value();
    }

    static void validate_bounds(const std::optional<Object>& lower_bound,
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
        if (lower_bound.has_value() && upper_bound.has_value()) {
            if (*lower_bound > *upper_bound) {
                throw std::invalid_argument(
                    "Invalid ControlRange: lower_bound must not exceed upper_bound.");
            }
            if (*lower_bound == *upper_bound && (!lower_inclusive || !upper_inclusive)) {
                throw std::invalid_argument(
                    "Invalid ControlRange: equal bounds require both endpoints to be inclusive.");
            }
            if constexpr (std::is_integral_v<Object>) {
                if (!lower_inclusive && !upper_inclusive &&
                    (*lower_bound + Object{1}) >= *upper_bound) {
                    throw std::invalid_argument(
                        "Invalid ControlRange: open integer interval contains no integer values.");
                }
            }
            if constexpr (std::is_floating_point_v<Object>) {
                if (!lower_inclusive && !upper_inclusive &&
                    !(std::nextafter(*lower_bound, *upper_bound) < *upper_bound)) {
                    throw std::invalid_argument(
                        "Invalid ControlRange: open floating-point interval contains no representable values.");
                }
            }
        }
    }

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<ControlRange>(*this);
    }
};

/**
@brief ControlRange template specialization for non-arithmetic type.
@tparam T The type of the object. It is non-arithmetic type.

@par The configuration
ControlRange template specialization has no extra configurations.@n
See setup() for the details.

@sa ControlRange.
*/
template<typename T>
class ControlRange<T, std::enable_if_t<!std::is_arithmetic<T>::value>>
    : public Prototype
{
public:

/// The type of the object.
    using Object = typename ControlledObject<T>::Object;

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<ControlRange> clone() const
    {
        return std::dynamic_pointer_cast<ControlRange>(clone_impl());
    }
/**
@brief Set up the internal states.

If ::RealControlControlRange is used and has no extra configuration.@n
its configuration should be
- JSON configuration
@code
"ControlRange" : {
    "classname" : "RealControlControlRange"
}
@endcode
.
*/
    void setup(const Configuration& /*config*/, const PrototypeManager& /*pm*/) override
    {
    }

/**
@brief Check whether the object is in the range.
@return always return @c true.
*/
    bool is_valid(const Object& /*object*/) const
    {
        return true;
    }

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<ControlRange>(*this);
    }
};

/**
@brief IntegerControlRange is the ControlRange that
controls the integer number.
*/
using IntegerControlRange = ControlRange<int>;
/**
@brief RealControlRange is the ControlRange that
controls the real number.
*/
using RealControlRange = ControlRange<double>;
/**
@brief IntegerControlControlRange is the ControlRange
that controls the ::IntegerFunction.
*/
using IntegerControlControlRange = ControlRange<std::shared_ptr<IntegerFunction>>;
/**
@brief RealControlControlRange is the ControlRange
that controls the ::RealFunction.
*/
using RealControlControlRange = ControlRange<std::shared_ptr<RealFunction>>;

}

#endif // CONTROL_RANGE_H
