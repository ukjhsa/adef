#ifndef PARAMETER_REPAIR_POLICY_H
#define PARAMETER_REPAIR_POLICY_H

#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include "Configuration.h"
#include "cm/cf/func/Function.h"
#include "cm/cr/ControlRange.h"

namespace adef {

enum class RepairPolicyKind
{
    Resample,
    Clamp,
    Fractional,
    Reflect,
    Asymmetric
};

enum class BoundRepairAction
{
    Resample,
    Clamp
};

/**
@brief Out-of-range parameter repair policy for ControlMechanism.

@par JSON configuration (@c "repair_policy", optional)
- omitted / @c null: mechanism default (@c "resample" for ControlMechanism /
  IndirectControlMechanism; @c "fractional" for SdeFControlMechanism).
- @c "resample": bounded rejection resampling (fails after kDefaultMaxResampleAttempts).
- @c "clamp": saturate to violated finite, closed bound(s).
- @c "fractional": map out-of-range floating-point values via @c std::abs(x - std::trunc(x))
  (requires floating-point Object and @c [0, 1) contained in ControlRange).
- @c "reflect": reflect out-of-range values into finite, closed @c [L, U].
- @c {"lower": "resample"|"clamp", "upper": "resample"|"clamp"}: per-side asymmetric repair.
*/
struct ParameterRepairPolicy
{
    static constexpr std::size_t kDefaultMaxResampleAttempts = 100000;

    RepairPolicyKind kind = RepairPolicyKind::Resample;
    BoundRepairAction lower_action = BoundRepairAction::Resample;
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

inline bool is_valid_bound_repair_action(BoundRepairAction action) noexcept
{
    return action == BoundRepairAction::Resample ||
           action == BoundRepairAction::Clamp;
}

inline BoundRepairAction parse_bound_repair_action(const Configuration& action_config,
                                                   const std::string& side_name)
{
    if (!action_config.is_string()) {
        throw std::invalid_argument(
            "Invalid ControlMechanism \"repair_policy." + side_name +
            "\": expected \"resample\" or \"clamp\".");
    }
    const std::string action_name = action_config.get_string_value();
    if (action_name == "resample") {
        return BoundRepairAction::Resample;
    }
    if (action_name == "clamp") {
        return BoundRepairAction::Clamp;
    }
    throw std::invalid_argument(
        "Invalid ControlMechanism \"repair_policy." + side_name + "\": \"" +
        action_name + "\". Expected \"resample\" or \"clamp\".");
}

template<typename Object>
Object clamp_to_interval(Object value, Object lower, Object upper)
{
    if (value < lower) {
        return lower;
    }
    if (value > upper) {
        return upper;
    }
    return value;
}

template<typename Object>
Object positive_fmod(Object dividend, Object divisor)
{
    Object remainder = std::fmod(dividend, divisor);
    if (remainder < Object{0}) {
        remainder += divisor;
    }
    if (remainder >= divisor || remainder == Object{0}) {
        remainder = Object{0};
    }
    return remainder;
}

template<typename Object>
std::optional<Object> try_single_bounce_reflection(
    Object value, Object lower, Object upper)
{
    if (value < lower) {
        const Object distance = lower - value;
        if (std::isfinite(distance)) {
            const Object reflected = lower + distance;
            if (std::isfinite(reflected) && reflected >= lower && reflected <= upper) {
                return reflected;
            }
        }
    }
    else if (value > upper) {
        const Object distance = value - upper;
        if (std::isfinite(distance)) {
            const Object reflected = upper - distance;
            if (std::isfinite(reflected) && reflected >= lower && reflected <= upper) {
                return reflected;
            }
        }
    }
    return std::nullopt;
}

template<typename Object>
std::optional<Object> try_single_bounce_reflection(
    Object value, Object lower, Object upper, Object interval_width)
{
    if (value < lower) {
        const Object distance = lower - value;
        if (std::isfinite(distance) && distance <= interval_width) {
            return clamp_to_interval(lower + distance, lower, upper);
        }
    }
    else if (value > upper) {
        const Object distance = value - upper;
        if (std::isfinite(distance) && distance <= interval_width) {
            return clamp_to_interval(upper - distance, lower, upper);
        }
    }
    return std::nullopt;
}

template<typename Object>
Object reflect_fp_finite_period(Object value, Object lower, Object upper)
{
    if (value >= lower && value <= upper) {
        return value;
    }
    const Object interval_width = upper - lower;
    if (!(interval_width > Object{0})) {
        return lower;
    }
    const Object reflection_period = interval_width + interval_width;

    if (const auto single_bounce = try_single_bounce_reflection(
            value, lower, upper, interval_width)) {
        return *single_bounce;
    }

    const Object value_phase = positive_fmod(value, reflection_period);
    const Object lower_phase = positive_fmod(lower, reflection_period);
    Object phase_offset = (value_phase >= lower_phase)
        ? (value_phase - lower_phase)
        : (reflection_period - (lower_phase - value_phase));
    if (phase_offset >= reflection_period || phase_offset == Object{0}) {
        phase_offset = Object{0};
    }

    const Object reflected = (phase_offset <= interval_width)
        ? (lower + phase_offset)
        : (upper - (phase_offset - interval_width));
    return clamp_to_interval(reflected, lower, upper);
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
    // Check single-bounce before scaling so near-bound subnormals do not underflow when width or period overflows.
    if (const auto single_bounce = try_single_bounce_reflection(value, lower, upper)) {
        return *single_bounce;
    }

    const Object interval_width = upper - lower;
    const Object reflection_period = interval_width + interval_width;
    if (!std::isfinite(interval_width) || !std::isfinite(reflection_period)) {
        constexpr Object kOverflowScaleDownFactor = static_cast<Object>(0.25);
        constexpr Object kOverflowScaleUpFactor = static_cast<Object>(4.0);
        const Object scaled_reflected = reflect_fp_finite_period(
            value * kOverflowScaleDownFactor,
            lower * kOverflowScaleDownFactor,
            upper * kOverflowScaleDownFactor);
        return clamp_to_interval(
            scaled_reflected * kOverflowScaleUpFactor, lower, upper);
    }
    return reflect_fp_finite_period(value, lower, upper);
}

template<typename Object>
Object add_unsigned_offset(Object base, std::make_unsigned_t<Object> offset)
{
    using UnsignedObject = std::make_unsigned_t<Object>;
    if constexpr (std::is_signed_v<Object>) {
        if (offset == 0) {
            return base;
        }
        if (base >= 0) {
            return base + static_cast<Object>(offset);
        }
        const UnsignedObject base_magnitude =
            UnsignedObject{0} - static_cast<UnsignedObject>(base);
        if (offset >= base_magnitude) {
            return static_cast<Object>(offset - base_magnitude);
        }
        return -static_cast<Object>(base_magnitude - offset);
    }
    else {
        return static_cast<Object>(base + offset);
    }
}

template<typename Object>
Object subtract_unsigned_offset(Object base, std::make_unsigned_t<Object> offset)
{
    using UnsignedObject = std::make_unsigned_t<Object>;
    if constexpr (std::is_signed_v<Object>) {
        if (offset == 0) {
            return base;
        }
        if (base < 0) {
            return base - static_cast<Object>(offset);
        }
        const UnsignedObject positive_base = static_cast<UnsignedObject>(base);
        if (offset <= positive_base) {
            return static_cast<Object>(positive_base - offset);
        }
        const UnsignedObject negative_magnitude = offset - positive_base;
        constexpr UnsignedObject kMaxSigned =
            static_cast<UnsignedObject>(std::numeric_limits<Object>::max());
        if (negative_magnitude > kMaxSigned) {
            return std::numeric_limits<Object>::min();
        }
        return -static_cast<Object>(negative_magnitude);
    }
    else {
        return static_cast<Object>(base - offset);
    }
}

template<typename Object>
Object reflect_integral(Object value, Object lower, Object upper)
{
    if (lower == upper) {
        return lower;
    }

    using UnsignedObject = std::make_unsigned_t<Object>;
    const UnsignedObject interval_width =
        static_cast<UnsignedObject>(upper) - static_cast<UnsignedObject>(lower);
    const bool below_lower = (value < lower);
    const UnsignedObject distance = below_lower
        ? (static_cast<UnsignedObject>(lower) - static_cast<UnsignedObject>(value))
        : (static_cast<UnsignedObject>(value) - static_cast<UnsignedObject>(upper));
    const UnsignedObject bounce_count = distance / interval_width;
    const UnsignedObject remainder = distance % interval_width;
    const bool even_bounces = ((bounce_count & UnsignedObject{1}) == 0);
    const bool reflect_from_lower = (below_lower == even_bounces);
    return reflect_from_lower
        ? add_unsigned_offset(lower, remainder)
        : subtract_unsigned_offset(upper, remainder);
}

template<typename Object>
void ensure_finite_value(const Object& value)
{
    if constexpr (std::is_floating_point_v<Object>) {
        if (!std::isfinite(value)) {
            throw std::runtime_error(
                "ControlMechanism repair policy cannot repair non-finite value (NaN or Inf).");
        }
    }
    else {
        (void)value;
    }
}

template<typename Object>
Object resample_until_valid(Function<Object>& func,
                            const ControlRange<Object>& range,
                            std::size_t max_attempts)
{
    for (std::size_t attempt = 0; attempt < max_attempts; ++attempt) {
        auto candidate = func.generate();
        if (range.is_valid(candidate)) {
            return candidate;
        }
    }
    throw std::runtime_error(
        "ControlMechanism failed to generate a valid value within ControlRange after " +
        std::to_string(max_attempts) + " resample attempts.");
}

template<typename Object>
bool is_below_lower_bound(const Object& value, const ControlRange<Object>& range)
{
    return range.has_lower_bound() &&
           (range.is_lower_inclusive()
                ? (value < *range.lower_bound())
                : !(value > *range.lower_bound()));
}

template<typename Object>
bool is_above_upper_bound(const Object& value, const ControlRange<Object>& range)
{
    return range.has_upper_bound() &&
           (range.is_upper_inclusive()
                ? (value > *range.upper_bound())
                : !(value < *range.upper_bound()));
}

template<typename Object>
Object repair_by_clamp(Function<Object>& func, const ControlRange<Object>& range)
{
    auto candidate = func.generate();
    ensure_finite_value(candidate);
    if (!range.is_valid(candidate)) {
        if (range.has_lower_bound() && candidate < *range.lower_bound()) {
            candidate = *range.lower_bound();
        }
        else if (range.has_upper_bound() && candidate > *range.upper_bound()) {
            candidate = *range.upper_bound();
        }
    }
    if (!range.is_valid(candidate)) {
        throw std::runtime_error(
            "ControlMechanism \"clamp\" repair produced a value outside ControlRange.");
    }
    return candidate;
}

template<typename Object>
Object repair_by_fractional(Function<Object>& func, const ControlRange<Object>& range)
{
    if constexpr (std::is_floating_point_v<Object>) {
        auto candidate = func.generate();
        ensure_finite_value(candidate);
        if (!range.is_valid(candidate)) {
            candidate = std::abs(candidate - std::trunc(candidate));
        }
        if (!range.is_valid(candidate)) {
            throw std::runtime_error(
                "ControlMechanism \"fractional\" repair produced a value outside ControlRange.");
        }
        return candidate;
    }
    else {
        (void)func;
        (void)range;
        throw std::invalid_argument(
            "Repair policy \"fractional\" is only supported for floating-point types.");
    }
}

template<typename Object>
Object repair_by_reflect(Function<Object>& func, const ControlRange<Object>& range)
{
    auto candidate = func.generate();
    ensure_finite_value(candidate);
    if (!range.is_valid(candidate)) {
        const Object lower = *range.lower_bound();
        const Object upper = *range.upper_bound();
        if constexpr (std::is_floating_point_v<Object>) {
            candidate = reflect_floating_point(candidate, lower, upper);
        }
        else {
            candidate = reflect_integral(candidate, lower, upper);
        }
    }
    if (!range.is_valid(candidate)) {
        throw std::runtime_error(
            "ControlMechanism \"reflect\" repair produced a value outside ControlRange.");
    }
    return candidate;
}

template<typename Object>
Object repair_asymmetric(Function<Object>& func,
                         const ControlRange<Object>& range,
                         const ParameterRepairPolicy& policy,
                         std::size_t max_attempts)
{
    if (policy.lower_action == BoundRepairAction::Resample &&
        policy.upper_action == BoundRepairAction::Resample) {
        return resample_until_valid(func, range, max_attempts);
    }

    for (std::size_t attempt = 0; attempt < max_attempts; ++attempt) {
        auto candidate = func.generate();
        ensure_finite_value(candidate);
        if (range.is_valid(candidate)) {
            return candidate;
        }

        if (is_below_lower_bound(candidate, range)) {
            if (policy.lower_action == BoundRepairAction::Clamp) {
                candidate = *range.lower_bound();
                if (!range.is_valid(candidate)) {
                    throw std::runtime_error(
                        "ControlMechanism lower \"clamp\" repair produced a value outside ControlRange.");
                }
                return candidate;
            }
            continue;
        }

        if (is_above_upper_bound(candidate, range)) {
            if (policy.upper_action == BoundRepairAction::Clamp) {
                candidate = *range.upper_bound();
                if (!range.is_valid(candidate)) {
                    throw std::runtime_error(
                        "ControlMechanism upper \"clamp\" repair produced a value outside ControlRange.");
                }
                return candidate;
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

/**
@brief Parses optional @c "repair_policy" from @p config, falling back to @p default_policy when omitted or null.
@exception std::invalid_argument if @c "repair_policy" has an invalid type or value.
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
        const std::string policy_name = policy_config.get_string_value();
        if (policy_name == "resample") {
            return ParameterRepairPolicy::resample();
        }
        if (policy_name == "clamp") {
            return ParameterRepairPolicy::clamp();
        }
        if (policy_name == "fractional") {
            return ParameterRepairPolicy::fractional();
        }
        if (policy_name == "reflect") {
            return ParameterRepairPolicy::reflect();
        }
        throw std::invalid_argument(
            "Invalid ControlMechanism \"repair_policy\": \"" + policy_name +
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
@brief Validates standalone ParameterRepairPolicy invariants before ControlRange is known.
@exception std::invalid_argument if @p policy has an invalid kind/action or is incompatible with @tparam Object.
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

        case RepairPolicyKind::Asymmetric:
            if (!detail::is_valid_bound_repair_action(policy.lower_action) ||
                !detail::is_valid_bound_repair_action(policy.upper_action)) {
                throw std::invalid_argument(
                    "Invalid ControlMechanism \"repair_policy\": asymmetric "
                    "actions must be BoundRepairAction::Resample or BoundRepairAction::Clamp.");
            }
            return;
        }
        throw std::invalid_argument("Invalid ControlMechanism \"repair_policy\" kind.");
    }
}

/**
@brief Validates compatibility between @p policy and @p range.
@exception std::invalid_argument if @p policy cannot satisfy @p range.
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
                const bool lower_contains_zero = !range.has_lower_bound() ||
                    (*range.lower_bound() < Object{0}) ||
                    (*range.lower_bound() == Object{0} && range.is_lower_inclusive());
                const bool upper_contains_unit = !range.has_upper_bound() ||
                    (*range.upper_bound() >= Object{1});
                if (!lower_contains_zero || !upper_contains_unit) {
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
@brief Generates a value from @p func guaranteed to satisfy @c range.is_valid(result).
@exception std::invalid_argument if @p policy is incompatible with @p range or @p max_attempts is 0.
@exception std::runtime_error if resampling exhausts @p max_attempts or a non-finite value
           is generated under a non-resampling repair policy.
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
        return detail::resample_until_valid(func, range, max_attempts);
    }
    else {
        switch (policy.kind) {
        case RepairPolicyKind::Resample:
            return detail::resample_until_valid(func, range, max_attempts);
        case RepairPolicyKind::Clamp:
            return detail::repair_by_clamp(func, range);
        case RepairPolicyKind::Fractional:
            return detail::repair_by_fractional(func, range);
        case RepairPolicyKind::Reflect:
            return detail::repair_by_reflect(func, range);
        case RepairPolicyKind::Asymmetric:
            return detail::repair_asymmetric(func, range, policy, max_attempts);
        }
        throw std::invalid_argument("Invalid ControlMechanism \"repair_policy\" kind.");
    }
}

}

#endif
