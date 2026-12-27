#include <algorithm>
#include <cmath>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include "cm/cf/func/ExtremumRatioFunction.h"
#include "Configuration.h"
#include "PrototypeManager.h"

namespace adef {

namespace {

constexpr const char* kClassName = "ExtremumRatioFunction";
constexpr const char* kMinKey = "min";
constexpr const char* kMaxKey = "max";
constexpr const char* kLowerBoundKey = "lower_bound";
constexpr double kDefaultLowerBound = 0.0;
constexpr double kInitialExtremum = 0.0;
constexpr double kZeroSpreadRatio = 0.0;
constexpr double kUnitSpread = 1.0;
constexpr bool kOptionalLowerBound = false;

double compute_extremum_ratio(double min_value, double max_value, double lower_bound)
{
    if (min_value == max_value) {
        return lower_bound;
    }

    const double abs_min = std::abs(min_value);
    const double abs_max = std::abs(max_value);
    if (abs_min == abs_max) {
        return std::max(lower_bound, kZeroSpreadRatio);
    }

    if (abs_max < abs_min) {
        return std::max(lower_bound, kUnitSpread - abs_max / abs_min);
    }
    return std::max(lower_bound, kUnitSpread - abs_min / abs_max);
}

}

ExtremumRatioFunction::ExtremumRatioFunction(FunctionPtr min_fn,
                                             FunctionPtr max_fn,
                                             FunctionPtr lower_bound)
{
    configure_impl(
        std::move(min_fn), std::move(max_fn), std::move(lower_bound), kOptionalLowerBound);
}

const char* ExtremumRatioFunction::class_name() const noexcept
{
    return kClassName;
}

void ExtremumRatioFunction::setup(const Configuration& config,
                                  const PrototypeManager& pm)
{
    setup_impl(config, pm, kOptionalLowerBound);
}

void ExtremumRatioFunction::install_children_and_reset(FunctionPtr min_fn,
                                                       FunctionPtr max_fn,
                                                       FunctionPtr lower_bound_fn)
{
    const bool has_lower_bound = (lower_bound_fn != nullptr);

    functions_.clear();
    add_function(std::move(min_fn));
    add_function(std::move(max_fn));
    if (lower_bound_fn) {
        add_function(std::move(lower_bound_fn));
    }

    has_lower_bound_child_ = has_lower_bound;
    min_ = kInitialExtremum;
    max_ = kInitialExtremum;
    lower_bound_ = kDefaultLowerBound;
}

void ExtremumRatioFunction::configure_impl(FunctionPtr min_fn,
                                           FunctionPtr max_fn,
                                           FunctionPtr lower_bound,
                                           bool require_lower_bound)
{
    const char* owner = class_name();

    auto cloned_min = clone_named_child(min_fn, kMinKey, owner);
    auto cloned_max = clone_named_child(max_fn, kMaxKey, owner);
    FunctionPtr cloned_lower_bound = nullptr;
    if (require_lower_bound || lower_bound) {
        cloned_lower_bound = clone_named_child(lower_bound, kLowerBoundKey, owner);
    }

    install_children_and_reset(
        std::move(cloned_min), std::move(cloned_max), std::move(cloned_lower_bound));
}

void ExtremumRatioFunction::set_min(FunctionPtr min_fn)
{
    auto cloned = clone_named_child(min_fn, kMinKey, class_name());
    replace_named_child(kMinKey, std::move(cloned));
}

void ExtremumRatioFunction::set_max(FunctionPtr max_fn)
{
    auto cloned = clone_named_child(max_fn, kMaxKey, class_name());
    replace_named_child(kMaxKey, std::move(cloned));
}

void ExtremumRatioFunction::set_lower_bound(FunctionPtr lower_bound)
{
    if (!lower_bound) {
        erase_named_child(kLowerBoundKey);
        has_lower_bound_child_ = false;
        lower_bound_ = kDefaultLowerBound;
        return;
    }
    auto cloned = clone_named_child(lower_bound, kLowerBoundKey, class_name());
    replace_named_child(kLowerBoundKey, std::move(cloned));
    has_lower_bound_child_ = true;
}

void ExtremumRatioFunction::setup_impl(const Configuration& config,
                                       const PrototypeManager& pm,
                                       bool require_lower_bound)
{
    const char* owner = class_name();

    auto min_fn = parse_required_child(config, pm, kMinKey, owner);
    auto max_fn = parse_required_child(config, pm, kMaxKey, owner);
    auto lower_bound_fn = require_lower_bound
        ? parse_required_child(config, pm, kLowerBoundKey, owner)
        : parse_optional_child(config, pm, kLowerBoundKey, owner);

    install_children_and_reset(
        std::move(min_fn), std::move(max_fn), std::move(lower_bound_fn));
}

ExtremumRatioFunction::Object ExtremumRatioFunction::generate()
{
    return compute_extremum_ratio(min_, max_, lower_bound_);
}

void ExtremumRatioFunction::prepare()
{
    const char* owner = class_name();
    min_ = prepare_and_generate_child(kMinKey, owner);
    max_ = prepare_and_generate_child(kMaxKey, owner);
    lower_bound_ = has_lower_bound_child_
        ? prepare_and_generate_child(kLowerBoundKey, owner)
        : Object{kDefaultLowerBound};
}

unsigned int ExtremumRatioFunction::number_of_parameters() const
{
    return 0;
}

}
