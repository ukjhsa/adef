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

ExtremumRatioFunction::ExtremumRatioFunction(FunctionPtr min_fn,
                                             FunctionPtr max_fn,
                                             FunctionPtr lower_bound)
{
    configure_impl(std::move(min_fn), std::move(max_fn), std::move(lower_bound), false);
}

const char* ExtremumRatioFunction::class_name() const noexcept
{
    return "ExtremumRatioFunction";
}

void ExtremumRatioFunction::setup(const Configuration& config,
                                  const PrototypeManager& pm)
{
    setup_impl(config, pm, false);
}

void ExtremumRatioFunction::configure_impl(FunctionPtr min_fn,
                                           FunctionPtr max_fn,
                                           FunctionPtr lower_bound,
                                           bool require_lower_bound)
{
    const char* cls = class_name();

    auto cloned_min = clone_named_child(min_fn, "min", cls);
    auto cloned_max = clone_named_child(max_fn, "max", cls);
    FunctionPtr cloned_lb = nullptr;
    if (require_lower_bound || lower_bound) {
        cloned_lb = clone_named_child(lower_bound, "lower_bound", cls);
    }

    functions_.clear();
    add_function(std::move(cloned_min));
    add_function(std::move(cloned_max));
    if (cloned_lb) {
        add_function(std::move(cloned_lb));
    }

    has_lower_bound_child_ = (lower_bound != nullptr);
    min_ = 0.0;
    max_ = 0.0;
    lower_bound_ = 0.0;
}

void ExtremumRatioFunction::set_min(FunctionPtr min_fn)
{
    auto cloned = clone_named_child(min_fn, "min", class_name());
    replace_named_child("min", std::move(cloned));
}

void ExtremumRatioFunction::set_max(FunctionPtr max_fn)
{
    auto cloned = clone_named_child(max_fn, "max", class_name());
    replace_named_child("max", std::move(cloned));
}

void ExtremumRatioFunction::set_lower_bound(FunctionPtr lower_bound)
{
    if (!lower_bound) {
        erase_named_child("lower_bound");
        has_lower_bound_child_ = false;
        lower_bound_ = 0.0;
        return;
    }
    auto cloned = clone_named_child(lower_bound, "lower_bound", class_name());
    replace_named_child("lower_bound", std::move(cloned));
    has_lower_bound_child_ = true;
}

void ExtremumRatioFunction::setup_impl(const Configuration& config,
                                       const PrototypeManager& pm,
                                       bool require_lower_bound)
{
    const char* cls = class_name();

    auto min = parse_required_child(config, pm, "min", cls);
    auto max = parse_required_child(config, pm, "max", cls);
    auto lower_bound = require_lower_bound
        ? parse_required_child(config, pm, "lower_bound", cls)
        : parse_optional_child(config, pm, "lower_bound", cls);

    functions_.clear();
    add_function(min);
    add_function(max);
    if (lower_bound) {
        add_function(lower_bound);
    }

    has_lower_bound_child_ = (lower_bound != nullptr);
    min_ = 0.0;
    max_ = 0.0;
    lower_bound_ = 0.0;
}

ExtremumRatioFunction::Object ExtremumRatioFunction::generate()
{
    if (min_ == max_) {
        return lower_bound_;
    }

    const Object abs_min = std::abs(min_);
    const Object abs_max = std::abs(max_);
    if (abs_min == abs_max) {
        return std::max(lower_bound_, Object{0});
    }

    if (abs_max < abs_min) {
        return std::max(lower_bound_, 1.0 - abs_max / abs_min);
    }
    else {
        return std::max(lower_bound_, 1.0 - abs_min / abs_max);
    }
}

void ExtremumRatioFunction::prepare()
{
    const char* cls = class_name();
    min_ = prepare_and_generate_child("min", cls);
    max_ = prepare_and_generate_child("max", cls);
    lower_bound_ = has_lower_bound_child_
        ? prepare_and_generate_child("lower_bound", cls)
        : Object{0.0};
}

unsigned int ExtremumRatioFunction::number_of_parameters() const
{
    return 0;
}

}
