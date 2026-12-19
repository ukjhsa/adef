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
    const std::string cls = class_name();

    auto parse_required_child = [&](const char* key) -> FunctionPtr {
        auto child_config = config.get_config(key);
        if (!child_config.is_object()) {
            throw std::invalid_argument(
                cls + " requires a valid \"" + key + "\" Function.");
        }
        auto fn = make_and_setup_type<Function<Object>>(child_config, pm);
        if (!fn) {
            throw std::invalid_argument(
                cls + " requires a valid \"" + key + "\" Function.");
        }
        fn->set_function_name(key);
        return fn;
    };

    auto min = parse_required_child("min");
    auto max = parse_required_child("max");

    FunctionPtr lower_bound = nullptr;
    if (require_lower_bound) {
        lower_bound = parse_required_child("lower_bound");
    }
    else {
        auto lb_config = config.get_config("lower_bound");
        if (!lb_config.is_null()) {
            if (!lb_config.is_object()) {
                throw std::invalid_argument(
                    cls + " optional \"lower_bound\" must be a valid Function or null.");
            }
            lower_bound = make_and_setup_type<Function<Object>>(lb_config, pm);
            if (!lower_bound) {
                throw std::invalid_argument(
                    cls + " optional \"lower_bound\" must be a valid Function or null.");
            }
            lower_bound->set_function_name("lower_bound");
        }
    }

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
    auto prepare_and_generate = [&](const char* key) -> Object {
        auto fn = get_function(key);
        if (!fn) {
            throw std::logic_error(
                std::string(class_name()) + " is missing \"" + key + "\" Function.");
        }
        fn->prepare();
        return fn->generate();
    };

    min_ = prepare_and_generate("min");
    max_ = prepare_and_generate("max");
    lower_bound_ = has_lower_bound_child_
        ? prepare_and_generate("lower_bound")
        : Object{0.0};
}

unsigned int ExtremumRatioFunction::number_of_parameters() const
{
    return 0;
}

}
