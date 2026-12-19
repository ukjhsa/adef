#include <memory>
#include <vector>
#include <string>
#include <cmath>
#include <random>
#include <stdexcept>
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

const char* FitnessGuidedFunction::class_name() const noexcept
{
    return "FitnessGuidedFunction";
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

void FitnessGuidedFunction::setup(const Configuration& config,
                                  const PrototypeManager& pm)
{
    setup_impl(config, pm, true);
}

void FitnessGuidedFunction::setup_impl(const Configuration& config,
                                       const PrototypeManager& pm,
                                       bool allow_bound_config)
{
    const std::string cls = class_name();

    auto parse_required_child = [&](const Configuration& child_config,
                                    const char* key) -> FunctionPtr {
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

    auto parse_optional_child = [&](const char* key) -> FunctionPtr {
        auto child_config = config.get_config(key);
        if (child_config.is_null()) {
            return nullptr;
        }
        if (!child_config.is_object()) {
            throw std::invalid_argument(
                cls + " optional \"" + key + "\" must be a valid Function or null.");
        }
        auto fn = make_and_setup_type<Function<Object>>(child_config, pm);
        if (!fn) {
            throw std::invalid_argument(
                cls + " optional \"" + key + "\" must be a valid Function or null.");
        }
        fn->set_function_name(key);
        return fn;
    };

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
    Configuration best_input_config = min_config;
    if (!best_config.is_null()) {
        parsed_mode = BestInputMode::Best;
        parsed_best_name = "best";
        best_input_config = best_config;
    }
    else if (!max_config.is_null()) {
        parsed_mode = BestInputMode::Max;
        parsed_best_name = "max";
        best_input_config = max_config;
    }

    auto object = parse_required_child(config.get_config("object"), "object");
    auto best_fn = parse_required_child(best_input_config, parsed_best_name);
    auto average = parse_required_child(config.get_config("average"), "average");
    auto current = parse_required_child(config.get_config("current"), "current");
    auto tau = parse_required_child(config.get_config("tau"), "tau");

    FunctionPtr lower_bound_fn = nullptr;
    FunctionPtr upper_bound_fn = nullptr;
    if (allow_bound_config) {
        lower_bound_fn = parse_optional_child("lower_bound");
        upper_bound_fn = parse_optional_child("upper_bound");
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
        if (!std::isfinite(lower_bound_)) {
            throw std::invalid_argument(
                std::string(class_name()) + " requires finite lower_bound.");
        }
        if (lower_bound_ == 0.0) {
            return object_ * ratio;
        }
        return lower_bound_ + (object_ - lower_bound_) * ratio;
    }
    else if (random < tau_ && Problem::is_better_or_equal(problem_kind_, average_, current_)) {
        if (!std::isfinite(lower_bound_) ||
            !std::isfinite(upper_bound_) ||
            lower_bound_ > upper_bound_ ||
            !std::isfinite(upper_bound_ - lower_bound_)) {
            throw std::invalid_argument(
                std::string(class_name()) +
                " requires finite bounds with lower_bound <= upper_bound and finite span.");
        }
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
    auto prepare_and_generate = [&](const char* key) -> Object {
        auto fn = get_function(key);
        if (!fn) {
            throw std::logic_error(
                std::string(class_name()) + " is missing \"" + key + "\" Function.");
        }
        fn->prepare();
        return fn->generate();
    };

    object_ = prepare_and_generate("object");
    best_ = prepare_and_generate(best_input_name());
    average_ = prepare_and_generate("average");
    current_ = prepare_and_generate("current");
    tau_ = prepare_and_generate("tau");

    lower_bound_ = has_lower_bound_child_
        ? prepare_and_generate("lower_bound")
        : default_lower_bound_;
    upper_bound_ = has_upper_bound_child_
        ? prepare_and_generate("upper_bound")
        : default_upper_bound_;
}

unsigned int FitnessGuidedFunction::number_of_parameters() const
{
    return 0;
}

}
