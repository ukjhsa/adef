#ifndef PARAMETER_REPAIR_POLICY_H
#define PARAMETER_REPAIR_POLICY_H

#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>
#include <type_traits>
#include "Configuration.h"
#include "cm/cf/func/Function.h"
#include "cm/cr/ControlRange.h"

namespace adef {

/**
@brief High-level out-of-range repair strategy used by ControlMechanism.
*/
enum class RepairPolicyKind
{
/// Bounded rejection resampling until ControlRange::is_valid() holds.
    Resample,
/// Saturate out-of-range values to the violated finite, closed bound.
    Clamp,
/// SDE fractional repair: map out-of-range floating-point values via std::abs(x - std::trunc(x)).
    Fractional,
/// Reflect out-of-range values into finite, closed bounds.
    Reflect,
/// Independent per-side actions for lower and upper bound violations.
    Asymmetric
};

/**
@brief Per-side bound repair action for RepairPolicyKind::Asymmetric.
*/
enum class BoundRepairAction
{
/// Reject and resample values violating this bound (up to the retry cap).
    Resample,
/// Clamp values violating this bound to the finite, closed endpoint.
    Clamp
};

/**
@brief Configurable out-of-range parameter repair policy for ControlMechanism.

Supports JSON configuration via the optional `"repair_policy"` field:
- omitted / `null`: uses the mechanism's default policy (`"resample"` for
  ControlMechanism / IndirectControlMechanism; `"fractional"` for
  SdeFControlMechanism).
- `"resample"`: bounded rejection resampling (throws std::runtime_error after
  kDefaultMaxResampleAttempts attempts).
- `"clamp"`: clamp to violated finite, closed bound(s).
- `"fractional"`: map out-of-range real values via `std::abs(x - std::trunc(x))`
  (requires floating-point Object and `[0, 1) <= ControlRange`).
- `"reflect"`: reflect out-of-range values back into finite, closed `[L, U]`.
- `{ "lower": "resample"|"clamp", "upper": "resample"|"clamp" }`:
  asymmetric per-side repair (e.g., JADE/SHADE `F` on `(0.0, 1.0]` with
  `{ "lower": "resample", "upper": "clamp" }`).
*/
struct ParameterRepairPolicy
{
/// Maximum number of generation attempts when resampling before throwing.
    static constexpr std::size_t kDefaultMaxResampleAttempts = 100000;

/// Selected policy kind.
    RepairPolicyKind kind = RepairPolicyKind::Resample;
/// Lower-bound action when kind == RepairPolicyKind::Asymmetric.
    BoundRepairAction lower_action = BoundRepairAction::Resample;
/// Upper-bound action when kind == RepairPolicyKind::Asymmetric.
    BoundRepairAction upper_action = BoundRepairAction::Resample;

    static constexpr ParameterRepairPolicy resample() noexcept
    {
        return ParameterRepairPolicy{
            RepairPolicyKind::Resample,
            BoundRepairAction::Resample,
            BoundRepairAction::Resample
        };
    }

    static constexpr ParameterRepairPolicy clamp() noexcept
    {
        return ParameterRepairPolicy{
            RepairPolicyKind::Clamp,
            BoundRepairAction::Clamp,
            BoundRepairAction::Clamp
        };
    }

    static constexpr ParameterRepairPolicy fractional() noexcept
    {
        return ParameterRepairPolicy{
            RepairPolicyKind::Fractional,
            BoundRepairAction::Resample,
            BoundRepairAction::Resample
        };
    }

    static constexpr ParameterRepairPolicy reflect() noexcept
    {
        return ParameterRepairPolicy{
            RepairPolicyKind::Reflect,
            BoundRepairAction::Resample,
            BoundRepairAction::Resample
        };
    }

    static constexpr ParameterRepairPolicy asymmetric(BoundRepairAction lower,
                                                      BoundRepairAction upper) noexcept
    {
        return ParameterRepairPolicy{
            RepairPolicyKind::Asymmetric,
            lower,
            upper
        };
    }

    constexpr bool operator==(const ParameterRepairPolicy& rhs) const noexcept
    {
        if (kind != rhs.kind) {
            return false;
        }
        if (kind == RepairPolicyKind::Asymmetric) {
            return lower_action == rhs.lower_action &&
                   upper_action == rhs.upper_action;
        }
        return true;
    }

    constexpr bool operator!=(const ParameterRepairPolicy& rhs) const noexcept
    {
        return !(*this == rhs);
    }
};

namespace detail {

inline BoundRepairAction parse_bound_repair_action(const Configuration& action_config,
                                                   const std::string& side_name)
{
    if (!action_config.is_string()) {
        throw std::invalid_argument(
            "Invalid ControlMechanism \"repair_policy." + side_name +
            "\": expected \"resample\" or \"clamp\".");
    }
    const std::string action_str = action_config.get_string_value();
    if (action_str == "resample") {
        return BoundRepairAction::Resample;
    }
    if (action_str == "clamp") {
        return BoundRepairAction::Clamp;
    }
    throw std::invalid_argument(
        "Invalid ControlMechanism \"repair_policy." + side_name + "\": \"" +
        action_str + "\". Expected \"resample\" or \"clamp\".");
}

template<typename Object>
Object reflect_fp_finite_period(Object value, Object lower, Object upper)
{
    if (value >= lower && value <= upper) {
        return value;
    }
    const Object width = upper - lower;
    if (!(width > Object{0})) {
        return lower;
    }
    const Object period = width + width;

    // Fast exact single-bounce path preserves full precision near bounds.
    if (value < lower) {
        const Object dist = lower - value;
        if (std::isfinite(dist) && dist <= width) {
            Object res = lower + dist;
            if (res < lower) { res = lower; }
            else if (res > upper) { res = upper; }
            return res;
        }
    }
    else if (value > upper) {
        const Object dist = value - upper;
        if (std::isfinite(dist) && dist <= width) {
            Object res = upper - dist;
            if (res < lower) { res = lower; }
            else if (res > upper) { res = upper; }
            return res;
        }
    }

    auto normalize_mod = [](Object v, Object p) -> Object {
        Object r = std::fmod(v, p);
        if (r < Object{0}) {
            r += p;
        }
        if (r >= p || r == Object{0}) {
            r = Object{0};
        }
        return r;
    };

    const Object rv = normalize_mod(value, period);
    const Object rl = normalize_mod(lower, period);
    Object rem = (rv >= rl) ? (rv - rl) : (period - (rl - rv));
    if (rem >= period || rem == Object{0}) {
        rem = Object{0};
    }

    Object res = (rem <= width) ? (lower + rem) : (upper - (rem - width));
    if (res < lower) {
        res = lower;
    }
    else if (res > upper) {
        res = upper;
    }
    return res;
}

template<typename Object>
Object reflect_floating_point(Object value, Object lower, Object upper)
{
    if (value >= lower && value <= upper) {
        return value;
    }
    if (lower == upper) {
        return lower;
    }
    // Check exact single-bounce before any scaling so subnormals near bounds
    // never underflow when the interval width or period overflows.
    if (value < lower) {
        const Object dist = lower - value;
        if (std::isfinite(dist)) {
            const Object candidate = lower + dist;
            if (std::isfinite(candidate) && candidate >= lower && candidate <= upper) {
                return candidate;
            }
        }
    }
    else if (value > upper) {
        const Object dist = value - upper;
        if (std::isfinite(dist)) {
            const Object candidate = upper - dist;
            if (std::isfinite(candidate) && candidate >= lower && candidate <= upper) {
                return candidate;
            }
        }
    }

    const Object width = upper - lower;
    const Object period = width + width;
    if (!std::isfinite(width) || !std::isfinite(period)) {
        constexpr Object kQuarter = static_cast<Object>(0.25);
        constexpr Object kFour = static_cast<Object>(4.0);
        const Object q_res = reflect_fp_finite_period(
            value * kQuarter, lower * kQuarter, upper * kQuarter);
        Object res = q_res * kFour;
        if (res < lower) {
            res = lower;
        }
        else if (res > upper) {
            res = upper;
        }
        return res;
    }
    return reflect_fp_finite_period(value, lower, upper);
}

template<typename Object>
Object reflect_integral(Object value, Object lower, Object upper)
{
    if (lower == upper) {
        return lower;
    }

    using UObj = std::make_unsigned_t<Object>;

    auto add_offset = [](Object base, UObj offset) -> Object {
        if constexpr (std::is_signed_v<Object>) {
            if (offset == 0) {
                return base;
            }
            if (base >= 0) {
                return base + static_cast<Object>(offset);
            }
            const UObj neg_base = UObj{0} - static_cast<UObj>(base);
            if (offset >= neg_base) {
                return static_cast<Object>(offset - neg_base);
            }
            return -static_cast<Object>(neg_base - offset);
        }
        else {
            return static_cast<Object>(base + offset);
        }
    };

    auto sub_offset = [](Object base, UObj offset) -> Object {
        if constexpr (std::is_signed_v<Object>) {
            if (offset == 0) {
                return base;
            }
            if (base < 0) {
                return base - static_cast<Object>(offset);
            }
            const UObj pos_base = static_cast<UObj>(base);
            if (offset <= pos_base) {
                return static_cast<Object>(pos_base - offset);
            }
            const UObj mag = offset - pos_base;
            constexpr UObj kMaxSigned =
                static_cast<UObj>(std::numeric_limits<Object>::max());
            if (mag > kMaxSigned) {
                return std::numeric_limits<Object>::min();
            }
            return -static_cast<Object>(mag);
        }
        else {
            return static_cast<Object>(base - offset);
        }
    };

    const UObj width = static_cast<UObj>(upper) - static_cast<UObj>(lower);
    if (value < lower) {
        const UObj dist = static_cast<UObj>(lower) - static_cast<UObj>(value);
        const UObj bounces = dist / width;
        const UObj rem = dist % width;
        return ((bounces & UObj{1}) == 0)
                   ? add_offset(lower, rem)
                   : sub_offset(upper, rem);
    }
    const UObj dist = static_cast<UObj>(value) - static_cast<UObj>(upper);
    const UObj bounces = dist / width;
    const UObj rem = dist % width;
    return ((bounces & UObj{1}) == 0)
               ? sub_offset(upper, rem)
               : add_offset(lower, rem);
}

} // namespace detail

/**
@brief Parse the optional `"repair_policy"` configuration field.
@param config The ControlMechanism configuration object.
@param default_policy Fallback policy used when `"repair_policy"` is omitted or null.
@exception std::invalid_argument if `"repair_policy"` has an invalid type or value.
*/
inline ParameterRepairPolicy parse_repair_policy(
    const Configuration& config,
    const ParameterRepairPolicy& default_policy = ParameterRepairPolicy::resample())
{
    auto policy_config = config.get_config("repair_policy");
    if (policy_config.is_null()) {
        return default_policy;
    }
    if (policy_config.is_string()) {
        const std::string policy_str = policy_config.get_string_value();
        if (policy_str == "resample") {
            return ParameterRepairPolicy::resample();
        }
        if (policy_str == "clamp") {
            return ParameterRepairPolicy::clamp();
        }
        if (policy_str == "fractional") {
            return ParameterRepairPolicy::fractional();
        }
        if (policy_str == "reflect") {
            return ParameterRepairPolicy::reflect();
        }
        throw std::invalid_argument(
            "Invalid ControlMechanism \"repair_policy\": \"" + policy_str +
            "\". Expected \"resample\", \"clamp\", \"fractional\", \"reflect\", "
            "or {\"lower\": ..., \"upper\": ...}.");
    }
    if (policy_config.is_object()) {
        const auto lower_action = detail::parse_bound_repair_action(
            policy_config.get_config("lower"), "lower");
        const auto upper_action = detail::parse_bound_repair_action(
            policy_config.get_config("upper"), "upper");
        return ParameterRepairPolicy::asymmetric(lower_action, upper_action);
    }
    throw std::invalid_argument(
        "Invalid ControlMechanism \"repair_policy\": expected a string, object, or null.");
}

/**
@brief Validate standalone ParameterRepairPolicy invariants when ControlRange is not yet set.
@tparam Object The controlled object type.
@exception std::invalid_argument if @a policy has an invalid kind/action or is
           incompatible with @tparam Object regardless of ControlRange bounds.
*/
template<typename Object>
void validate_repair_policy_without_range(const ParameterRepairPolicy& policy)
{
    if constexpr (!std::is_arithmetic_v<Object>) {
        if (policy.kind != RepairPolicyKind::Resample) {
            throw std::invalid_argument(
                "Invalid ControlMechanism \"repair_policy\": non-arithmetic "
                "ControlMechanism only supports \"resample\".");
        }
        return;
    }
    else {
        switch (policy.kind) {
        case RepairPolicyKind::Resample:
        case RepairPolicyKind::Clamp:
        case RepairPolicyKind::Reflect:
            return;

        case RepairPolicyKind::Fractional:
            if constexpr (!std::is_floating_point_v<Object>) {
                throw std::invalid_argument(
                    "Invalid ControlMechanism \"repair_policy\": \"fractional\" "
                    "is only supported for floating-point ControlMechanism types.");
            }
            return;

        case RepairPolicyKind::Asymmetric: {
            const bool lower_valid =
                (policy.lower_action == BoundRepairAction::Resample ||
                 policy.lower_action == BoundRepairAction::Clamp);
            const bool upper_valid =
                (policy.upper_action == BoundRepairAction::Resample ||
                 policy.upper_action == BoundRepairAction::Clamp);
            if (!lower_valid || !upper_valid) {
                throw std::invalid_argument(
                    "Invalid ControlMechanism \"repair_policy\": asymmetric "
                    "actions must be BoundRepairAction::Resample or BoundRepairAction::Clamp.");
            }
            return;
        }
        }
        throw std::invalid_argument("Invalid ControlMechanism \"repair_policy\" kind.");
    }
}

/**
@brief Validate compatibility between a ParameterRepairPolicy and a ControlRange.
@tparam Object The controlled object type.
@exception std::invalid_argument if @a policy cannot safely satisfy @a range.
*/
template<typename Object>
void validate_repair_policy(const ParameterRepairPolicy& policy,
                            const ControlRange<Object>& range)
{
    validate_repair_policy_without_range<Object>(policy);

    if constexpr (!std::is_arithmetic_v<Object>) {
        (void)range;
        return;
    }
    else {
        switch (policy.kind) {
        case RepairPolicyKind::Resample:
            return;

        case RepairPolicyKind::Clamp:
            if (!range.has_lower_bound() && !range.has_upper_bound()) {
                throw std::invalid_argument(
                    "Invalid ControlMechanism \"repair_policy\": \"clamp\" "
                    "requires at least one finite bound in ControlRange.");
            }
            if (range.has_lower_bound() && !range.is_lower_inclusive()) {
                throw std::invalid_argument(
                    "Invalid ControlMechanism \"repair_policy\": \"clamp\" is "
                    "incompatible with an open lower_bound in ControlRange.");
            }
            if (range.has_upper_bound() && !range.is_upper_inclusive()) {
                throw std::invalid_argument(
                    "Invalid ControlMechanism \"repair_policy\": \"clamp\" is "
                    "incompatible with an open upper_bound in ControlRange.");
            }
            return;

        case RepairPolicyKind::Fractional:
            if constexpr (std::is_floating_point_v<Object>) {
                const bool lower_ok = !range.has_lower_bound() ||
                    (*range.lower_bound() < Object{0}) ||
                    (*range.lower_bound() == Object{0} && range.is_lower_inclusive());
                const bool upper_ok = !range.has_upper_bound() ||
                    (*range.upper_bound() >= Object{1});
                if (!lower_ok || !upper_ok) {
                    throw std::invalid_argument(
                        "Invalid ControlMechanism \"repair_policy\": \"fractional\" "
                        "requires ControlRange to contain [0, 1).");
                }
            }
            return;

        case RepairPolicyKind::Reflect:
            if (!range.is_bounded() ||
                !range.is_lower_inclusive() ||
                !range.is_upper_inclusive()) {
                throw std::invalid_argument(
                    "Invalid ControlMechanism \"repair_policy\": \"reflect\" "
                    "requires a bounded ControlRange with closed lower and upper bounds.");
            }
            return;

        case RepairPolicyKind::Asymmetric:
            if (policy.lower_action == BoundRepairAction::Clamp &&
                (!range.has_lower_bound() || !range.is_lower_inclusive())) {
                throw std::invalid_argument(
                    "Invalid ControlMechanism \"repair_policy\": \"lower\": \"clamp\" "
                    "requires a finite, closed lower_bound in ControlRange.");
            }
            if (policy.upper_action == BoundRepairAction::Clamp &&
                (!range.has_upper_bound() || !range.is_upper_inclusive())) {
                throw std::invalid_argument(
                    "Invalid ControlMechanism \"repair_policy\": \"upper\": \"clamp\" "
                    "requires a finite, closed upper_bound in ControlRange.");
            }
            return;
        }
        throw std::invalid_argument("Invalid ControlMechanism \"repair_policy\" kind.");
    }
}

/**
@brief Generate a value from @a func that strictly satisfies @a range using @a policy.
@tparam Object The controlled object type.
@param func Value generator function.
@param range Target validity domain.
@param policy Repair policy applied when a generated value lies outside @a range.
@param max_attempts Maximum generation attempts for resampling policies.
@return A value guaranteed to satisfy @c range.is_valid(result).
@exception std::invalid_argument if @a policy is incompatible with @a range or @a max_attempts is 0.
@exception std::runtime_error if resampling exhausts @a max_attempts or a non-finite
           value is produced under a non-resampling/clamping repair policy.
*/
template<typename Object>
Object generate_with_repair_policy(
    Function<Object>& func,
    const ControlRange<Object>& range,
    const ParameterRepairPolicy& policy,
    std::size_t max_attempts = ParameterRepairPolicy::kDefaultMaxResampleAttempts)
{
    if (max_attempts == 0) {
        throw std::invalid_argument(
            "ControlMechanism max_attempts must be at least 1.");
    }
    validate_repair_policy(policy, range);

    if constexpr (!std::is_arithmetic_v<Object>) {
        for (std::size_t attempt = 0; attempt < max_attempts; ++attempt) {
            auto object = func.generate();
            if (range.is_valid(object)) {
                return object;
            }
        }
        throw std::runtime_error(
            "ControlMechanism failed to generate a valid value within ControlRange after " +
            std::to_string(max_attempts) + " resample attempts.");
    }
    else {
        const auto run_pure_resample = [&]() -> Object {
            for (std::size_t attempt = 0; attempt < max_attempts; ++attempt) {
                auto object = func.generate();
                if (range.is_valid(object)) {
                    return object;
                }
            }
            throw std::runtime_error(
                "ControlMechanism failed to generate a valid value within ControlRange after " +
                std::to_string(max_attempts) + " resample attempts.");
        };

        auto ensure_finite = [](const Object& value) {
            if constexpr (std::is_floating_point_v<Object>) {
                if (!std::isfinite(value)) {
                    throw std::runtime_error(
                        "ControlMechanism repair policy cannot repair non-finite value (NaN or Inf).");
                }
            }
            else {
                (void)value;
            }
        };

        switch (policy.kind) {
        case RepairPolicyKind::Resample:
            return run_pure_resample();

        case RepairPolicyKind::Clamp: {
            auto object = func.generate();
            ensure_finite(object);
            if (!range.is_valid(object)) {
                if (range.has_lower_bound() && object < *range.lower_bound()) {
                    object = *range.lower_bound();
                }
                else if (range.has_upper_bound() && object > *range.upper_bound()) {
                    object = *range.upper_bound();
                }
            }
            if (!range.is_valid(object)) {
                throw std::runtime_error(
                    "ControlMechanism \"clamp\" repair produced a value outside ControlRange.");
            }
            return object;
        }

        case RepairPolicyKind::Fractional: {
            if constexpr (std::is_floating_point_v<Object>) {
                auto object = func.generate();
                ensure_finite(object);
                if (!range.is_valid(object)) {
                    object = std::abs(object - std::trunc(object));
                }
                if (!range.is_valid(object)) {
                    throw std::runtime_error(
                        "ControlMechanism \"fractional\" repair produced a value outside ControlRange.");
                }
                return object;
            }
            else {
                throw std::invalid_argument(
                    "Repair policy \"fractional\" is only supported for floating-point types.");
            }
        }

        case RepairPolicyKind::Reflect: {
            auto object = func.generate();
            ensure_finite(object);
            if (!range.is_valid(object)) {
                const Object lower = *range.lower_bound();
                const Object upper = *range.upper_bound();
                if constexpr (std::is_floating_point_v<Object>) {
                    object = detail::reflect_floating_point(object, lower, upper);
                }
                else {
                    object = detail::reflect_integral(object, lower, upper);
                }
            }
            if (!range.is_valid(object)) {
                throw std::runtime_error(
                    "ControlMechanism \"reflect\" repair produced a value outside ControlRange.");
            }
            return object;
        }

        case RepairPolicyKind::Asymmetric: {
            if (policy.lower_action == BoundRepairAction::Resample &&
                policy.upper_action == BoundRepairAction::Resample) {
                return run_pure_resample();
            }

            for (std::size_t attempt = 0; attempt < max_attempts; ++attempt) {
                auto object = func.generate();
                ensure_finite(object);
                if (range.is_valid(object)) {
                    return object;
                }

                const bool below_lower = range.has_lower_bound() &&
                    (range.is_lower_inclusive()
                         ? (object < *range.lower_bound())
                         : !(object > *range.lower_bound()));
                if (below_lower) {
                    if (policy.lower_action == BoundRepairAction::Clamp) {
                        object = *range.lower_bound();
                        if (!range.is_valid(object)) {
                            throw std::runtime_error(
                                "ControlMechanism lower \"clamp\" repair produced a value outside ControlRange.");
                        }
                        return object;
                    }
                    continue;
                }

                const bool above_upper = range.has_upper_bound() &&
                    (range.is_upper_inclusive()
                         ? (object > *range.upper_bound())
                         : !(object < *range.upper_bound()));
                if (above_upper) {
                    if (policy.upper_action == BoundRepairAction::Clamp) {
                        object = *range.upper_bound();
                        if (!range.is_valid(object)) {
                            throw std::runtime_error(
                                "ControlMechanism upper \"clamp\" repair produced a value outside ControlRange.");
                        }
                        return object;
                    }
                    continue;
                }

                throw std::runtime_error(
                    "ControlMechanism asymmetric repair encountered an unexpected out-of-range value.");
            }
            throw std::runtime_error(
                "ControlMechanism failed to generate a valid value within ControlRange after " +
                std::to_string(max_attempts) + " resample attempts.");
        }
        }
        throw std::invalid_argument("Invalid ControlMechanism \"repair_policy\" kind.");
    }
}

} // namespace adef

#endif // PARAMETER_REPAIR_POLICY_H
