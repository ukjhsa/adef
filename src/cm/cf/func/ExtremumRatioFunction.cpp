#include <algorithm>
#include <cmath>
#include <memory>
#include <stdexcept>
#include <string>
#include "cm/cf/func/ExtremumRatioFunction.h"
#include "Configuration.h"
#include "PrototypeManager.h"

namespace adef {

const char* ExtremumRatioFunction::class_name() const noexcept
{
    return "ExtremumRatioFunction";
}

void ExtremumRatioFunction::setup(const Configuration& config,
                                  const PrototypeManager& pm)
{
    setup_impl(config, pm, false);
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
