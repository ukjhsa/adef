#include <memory>
#include <vector>
#include <string>
#include <cmath>
#include <random>
#include <stdexcept>
#include <utility>
#include "cm/cf/func/FitnessGuidedFunction.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "Problem.h"
#include "Random.h"
#include "Individual.h"

namespace adef {

FitnessGuidedFunction::FitnessGuidedFunction(Object default_lower_bound,
                                             Object default_upper_bound) :
    lower_bound_(default_lower_bound),
    upper_bound_(default_upper_bound),
    default_lower_bound_(default_lower_bound),
    default_upper_bound_(default_upper_bound)
{
}

FitnessGuidedFunction::FitnessGuidedFunction(Config config) :
    FitnessGuidedFunction(0.0, 1.0)
{
    configure_from_parts(std::move(config.object),
                         std::move(config.best_input),
                         config.best_input_mode,
                         std::move(config.average),
                         std::move(config.current),
                         std::move(config.tau),
                         std::move(config.lower_bound),
                         std::move(config.upper_bound),
                         true);
}

bool FitnessGuidedFunction::allows_bound_override() const noexcept
{
    return true;
}

const char* FitnessGuidedFunction::class_name() const noexcept
{
    return "FitnessGuidedFunction";
}

const char* FitnessGuidedFunction::best_input_name_for_mode(BestInputMode mode,
                                                            const char* cls)
{
    switch (mode) {
    case BestInputMode::Best:
        return "best";
    case BestInputMode::Min:
        return "min";
    case BestInputMode::Max:
        return "max";
    }
    throw std::invalid_argument(
        std::string(cls) + " received an invalid BestInputMode enumerator.");
}

const char* FitnessGuidedFunction::best_input_name() const noexcept
{
    switch (best_input_mode_) {
    case BestInputMode::Best:
        return "best";
    case BestInputMode::Min:
        return "min";
    case BestInputMode::Max:
        return "max";
    }
    return "min";
}

void FitnessGuidedFunction::configure_from_parts(FunctionPtr object,
                                                 FunctionPtr best_input,
                                                 BestInputMode best_input_mode,
                                                 FunctionPtr average,
                                                 FunctionPtr current,
                                                 FunctionPtr tau,
                                                 FunctionPtr lower_bound,
                                                 FunctionPtr upper_bound,
                                                 bool allow_bound_config)
{
    const char* cls_cstr = class_name();
    const char* best_key = best_input_name_for_mode(best_input_mode, cls_cstr);

    auto cloned_object = clone_named_child(object, "object", cls_cstr);
    auto cloned_best = clone_named_child(best_input, best_key, cls_cstr);
    auto cloned_average = clone_named_child(average, "average", cls_cstr);
    auto cloned_current = clone_named_child(current, "current", cls_cstr);
    auto cloned_tau = clone_named_child(tau, "tau", cls_cstr);

    FunctionPtr cloned_lb = nullptr;
    FunctionPtr cloned_ub = nullptr;
    if (allow_bound_config) {
        if (lower_bound) {
            cloned_lb = clone_named_child(lower_bound, "lower_bound", cls_cstr);
        }
        if (upper_bound) {
            cloned_ub = clone_named_child(upper_bound, "upper_bound", cls_cstr);
        }
    }

    functions_.clear();
    add_function(std::move(cloned_object));
    add_function(std::move(cloned_best));
    add_function(std::move(cloned_average));
    add_function(std::move(cloned_current));
    add_function(std::move(cloned_tau));
    if (cloned_lb) {
        add_function(std::move(cloned_lb));
    }
    if (cloned_ub) {
        add_function(std::move(cloned_ub));
    }

    has_lower_bound_child_ = (lower_bound != nullptr && allow_bound_config);
    has_upper_bound_child_ = (upper_bound != nullptr && allow_bound_config);
    best_input_mode_ = best_input_mode;
    problem_kind_ = (best_input_mode == BestInputMode::Max) ? Problem::MAX : Problem::MIN;
    object_ = 0.0;
    best_ = 0.0;
    average_ = 0.0;
    current_ = 0.0;
    tau_ = 0.1;
    lower_bound_ = default_lower_bound_;
    upper_bound_ = default_upper_bound_;
}

void FitnessGuidedFunction::set_object(FunctionPtr object)
{
    auto cloned = clone_named_child(object, "object", class_name());
    replace_named_child("object", std::move(cloned));
}

void FitnessGuidedFunction::set_best_input(FunctionPtr best_input, BestInputMode mode)
{
    const char* cls_cstr = class_name();
    const char* best_key = best_input_name_for_mode(mode, cls_cstr);
    auto cloned = clone_named_child(best_input, best_key, cls_cstr);

    erase_named_child("best");
    erase_named_child("min");
    erase_named_child("max");
    add_function(std::move(cloned));

    best_input_mode_ = mode;
    problem_kind_ = (mode == BestInputMode::Max) ? Problem::MAX : Problem::MIN;
}

void FitnessGuidedFunction::set_average(FunctionPtr average)
{
    auto cloned = clone_named_child(average, "average", class_name());
    replace_named_child("average", std::move(cloned));
}

void FitnessGuidedFunction::set_current(FunctionPtr current)
{
    auto cloned = clone_named_child(current, "current", class_name());
    replace_named_child("current", std::move(cloned));
}

void FitnessGuidedFunction::set_tau(FunctionPtr tau)
{
    auto cloned = clone_named_child(tau, "tau", class_name());
    replace_named_child("tau", std::move(cloned));
}

void FitnessGuidedFunction::set_lower_bound(FunctionPtr lower_bound)
{
    if (!allows_bound_override()) {
        throw std::invalid_argument(
            std::string(class_name()) + " uses fixed bounds and does not allow overriding \"lower_bound\".");
    }
    if (!lower_bound) {
        erase_named_child("lower_bound");
        has_lower_bound_child_ = false;
        lower_bound_ = default_lower_bound_;
        return;
    }
    auto cloned = clone_named_child(lower_bound, "lower_bound", class_name());
    replace_named_child("lower_bound", std::move(cloned));
    has_lower_bound_child_ = true;
}

void FitnessGuidedFunction::set_upper_bound(FunctionPtr upper_bound)
{
    if (!allows_bound_override()) {
        throw std::invalid_argument(
            std::string(class_name()) + " uses fixed bounds and does not allow overriding \"upper_bound\".");
    }
    if (!upper_bound) {
        erase_named_child("upper_bound");
        has_upper_bound_child_ = false;
        upper_bound_ = default_upper_bound_;
        return;
    }
    auto cloned = clone_named_child(upper_bound, "upper_bound", class_name());
    replace_named_child("upper_bound", std::move(cloned));
    has_upper_bound_child_ = true;
}

void FitnessGuidedFunction::setup(const Configuration& config,
                                  const PrototypeManager& pm)
{
    setup_impl(config, pm, true);
}

void FitnessGuidedFunction::setup_impl(const Configuration& config,
                                       const PrototypeManager& pm,
                                       bool allow_bound_config)
{
    const char* cls_cstr = class_name();
    const std::string cls = cls_cstr;

    auto best_config = config.get_config("best");
    auto min_config = config.get_config("min");
    auto max_config = config.get_config("max");

    const int configured_count =
        (!best_config.is_null() ? 1 : 0) +
        (!min_config.is_null() ? 1 : 0) +
        (!max_config.is_null() ? 1 : 0);
    if (configured_count == 0) {
        throw std::invalid_argument(
            cls + " requires exactly one of \"best\", \"min\", or \"max\".");
    }
    if (configured_count > 1) {
        throw std::invalid_argument(
            cls + " accepts only one of \"best\", \"min\", or \"max\".");
    }

    BestInputMode parsed_mode = BestInputMode::Min;
    const char* parsed_best_name = "min";
    if (!best_config.is_null()) {
        parsed_mode = BestInputMode::Best;
        parsed_best_name = "best";
    }
    else if (!max_config.is_null()) {
        parsed_mode = BestInputMode::Max;
        parsed_best_name = "max";
    }

    auto object = parse_required_child(config, pm, "object", cls_cstr);
    auto best_fn = parse_required_child(config, pm, parsed_best_name, cls_cstr);
    auto average = parse_required_child(config, pm, "average", cls_cstr);
    auto current = parse_required_child(config, pm, "current", cls_cstr);
    auto tau = parse_required_child(config, pm, "tau", cls_cstr);

    FunctionPtr lower_bound_fn = nullptr;
    FunctionPtr upper_bound_fn = nullptr;
    if (allow_bound_config) {
        lower_bound_fn = parse_optional_child(config, pm, "lower_bound", cls_cstr);
        upper_bound_fn = parse_optional_child(config, pm, "upper_bound", cls_cstr);
    }

    functions_.clear();
    add_function(object);
    add_function(best_fn);
    add_function(average);
    add_function(current);
    add_function(tau);
    if (lower_bound_fn) {
        add_function(lower_bound_fn);
    }
    if (upper_bound_fn) {
        add_function(upper_bound_fn);
    }

    has_lower_bound_child_ = (lower_bound_fn != nullptr);
    has_upper_bound_child_ = (upper_bound_fn != nullptr);
    best_input_mode_ = parsed_mode;
    problem_kind_ = (parsed_mode == BestInputMode::Max) ? Problem::MAX : Problem::MIN;
    object_ = 0.0;
    best_ = 0.0;
    average_ = 0.0;
    current_ = 0.0;
    tau_ = 0.1;
    lower_bound_ = default_lower_bound_;
    upper_bound_ = default_upper_bound_;
}

void FitnessGuidedFunction::init(std::shared_ptr<Repository> repos)
{
    const std::string cls = class_name();
    if (!repos) {
        throw std::invalid_argument(cls + "::init received a null Repository");
    }

    Problem::ProblemKind resolved_kind =
        (best_input_mode_ == BestInputMode::Max) ? Problem::MAX : Problem::MIN;
    if (repos->problem()) {
        resolved_kind = repos->problem()->problem_type();
        (void)Problem::worst_fitness(resolved_kind);
        if (best_input_mode_ == BestInputMode::Min &&
            resolved_kind == Problem::MAX) {
            throw std::invalid_argument(
                cls + " configured with \"min\" does not support "
                "maximization problems; configure \"best\" with "
                "BestFitnessControlUpdate (or \"max\" with "
                "MaxFitnessControlUpdate).");
        }
        if (best_input_mode_ == BestInputMode::Max &&
            resolved_kind == Problem::MIN) {
            throw std::invalid_argument(
                cls + " configured with \"max\" does not support "
                "minimization problems; configure \"best\" with "
                "BestFitnessControlUpdate (or \"min\" with "
                "MinFitnessControlUpdate).");
        }
    }

    BaseFunction::init(repos);
    problem_kind_ = resolved_kind;
}

FitnessGuidedFunction::Object FitnessGuidedFunction::generate()
{
    if (!random_) {
        throw std::logic_error(
            std::string(class_name()) + " random generator is not initialized.");
    }
    if (!std::isfinite(lower_bound_) ||
        !std::isfinite(upper_bound_) ||
        lower_bound_ > upper_bound_ ||
        !std::isfinite(upper_bound_ - lower_bound_)) {
        throw std::invalid_argument(
            std::string(class_name()) +
            " requires finite bounds with lower_bound <= upper_bound and finite span.");
    }

    std::uniform_real_distribution<> uniform;
    auto random = random_->generate(uniform);
    if (random < tau_ && Problem::is_better(problem_kind_, current_, average_)) {
        Object ratio = 0.0;
        const Object denom = Problem::improvement(problem_kind_, average_, best_);
        if (std::isinf(denom)) {
            const Object half_denom =
                Problem::improvement(problem_kind_, average_ * 0.5, best_ * 0.5);
            ratio = (half_denom > 0.0 && std::isfinite(half_denom) && std::isfinite(current_))
                ? Problem::improvement(problem_kind_, current_ * 0.5, best_ * 0.5) / half_denom
                : 0.0;
        }
        else if (denom > 0.0 && std::isfinite(current_)) {
            ratio = Problem::improvement(problem_kind_, current_, best_) / denom;
        }
        if (lower_bound_ == 0.0) {
            return object_ * ratio;
        }
        // A retained object can be outside the current bounds. Its difference
        // from a lower bound of opposite sign may overflow even for a finite span.
        if (std::signbit(lower_bound_) != std::signbit(object_)) {
            return (1.0 - ratio) * lower_bound_ + ratio * object_;
        }
        return lower_bound_ + (object_ - lower_bound_) * ratio;
    }
    else if (random < tau_ && Problem::is_better_or_equal(problem_kind_, average_, current_)) {
        if (lower_bound_ == upper_bound_) {
            return lower_bound_;
        }
        std::uniform_real_distribution<> bound_uniform(lower_bound_, upper_bound_);
        return random_->generate(bound_uniform);
    }
    else {
        return object_;
    }
}

void FitnessGuidedFunction::prepare()
{
    const char* cls = class_name();
    object_ = prepare_and_generate_child("object", cls);
    best_ = prepare_and_generate_child(best_input_name(), cls);
    average_ = prepare_and_generate_child("average", cls);
    current_ = prepare_and_generate_child("current", cls);
    tau_ = prepare_and_generate_child("tau", cls);

    lower_bound_ = has_lower_bound_child_
        ? prepare_and_generate_child("lower_bound", cls)
        : default_lower_bound_;
    upper_bound_ = has_upper_bound_child_
        ? prepare_and_generate_child("upper_bound", cls)
        : default_upper_bound_;
}

unsigned int FitnessGuidedFunction::number_of_parameters() const
{
    return 0;
}

}
