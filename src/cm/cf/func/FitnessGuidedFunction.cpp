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

namespace {

constexpr const char* kClassName = "FitnessGuidedFunction";
constexpr const char* kObjectKey = "object";
constexpr const char* kBestKey = "best";
constexpr const char* kMinKey = "min";
constexpr const char* kMaxKey = "max";
constexpr const char* kAverageKey = "average";
constexpr const char* kCurrentKey = "current";
constexpr const char* kTauKey = "tau";
constexpr const char* kLowerBoundKey = "lower_bound";
constexpr const char* kUpperBoundKey = "upper_bound";

constexpr double kDefaultLowerBound = 0.0;
constexpr double kDefaultUpperBound = 1.0;
constexpr double kInitialCachedValue = 0.0;
constexpr double kDefaultTau = 0.1;
constexpr double kOverflowRescaleFactor = 0.5;
constexpr bool kAllowBoundConfig = true;

struct ParsedBestInput
{
    FitnessGuidedFunction::BestInputMode mode;
    const char* key;
};

Problem::ProblemKind default_problem_kind_for(
    FitnessGuidedFunction::BestInputMode mode) noexcept
{
    return (mode == FitnessGuidedFunction::BestInputMode::Max)
        ? Problem::MAX
        : Problem::MIN;
}

ParsedBestInput parse_best_input_config(const Configuration& config, const char* owner)
{
    const auto best_config = config.get_config(kBestKey);
    const auto min_config = config.get_config(kMinKey);
    const auto max_config = config.get_config(kMaxKey);

    const int configured_count =
        (!best_config.is_null() ? 1 : 0) +
        (!min_config.is_null() ? 1 : 0) +
        (!max_config.is_null() ? 1 : 0);
    if (configured_count == 0) {
        throw std::invalid_argument(
            std::string(owner) + " requires exactly one of \"best\", \"min\", or \"max\".");
    }
    if (configured_count > 1) {
        throw std::invalid_argument(
            std::string(owner) + " accepts only one of \"best\", \"min\", or \"max\".");
    }

    if (!best_config.is_null()) {
        return { FitnessGuidedFunction::BestInputMode::Best, kBestKey };
    }
    if (!max_config.is_null()) {
        return { FitnessGuidedFunction::BestInputMode::Max, kMaxKey };
    }
    return { FitnessGuidedFunction::BestInputMode::Min, kMinKey };
}

void validate_problem_direction_compatibility(FitnessGuidedFunction::BestInputMode mode,
                                              Problem::ProblemKind problem_kind,
                                              const std::string& owner)
{
    if (mode == FitnessGuidedFunction::BestInputMode::Min &&
        problem_kind == Problem::MAX) {
        throw std::invalid_argument(
            owner + " configured with \"min\" does not support "
            "maximization problems; configure \"best\" with "
            "BestFitnessControlUpdate (or \"max\" with "
            "MaxFitnessControlUpdate).");
    }
    if (mode == FitnessGuidedFunction::BestInputMode::Max &&
        problem_kind == Problem::MIN) {
        throw std::invalid_argument(
            owner + " configured with \"max\" does not support "
            "minimization problems; configure \"best\" with "
            "BestFitnessControlUpdate (or \"min\" with "
            "MinFitnessControlUpdate).");
    }
}

void validate_sampling_bounds(double lower_bound, double upper_bound, const char* owner)
{
    if (!std::isfinite(lower_bound) ||
        !std::isfinite(upper_bound) ||
        lower_bound > upper_bound ||
        !std::isfinite(upper_bound - lower_bound)) {
        throw std::invalid_argument(
            std::string(owner) +
            " requires finite bounds with lower_bound <= upper_bound and finite span.");
    }
}

double compute_normalized_fitness_ratio(Problem::ProblemKind problem_kind,
                                        double current,
                                        double average,
                                        double best)
{
    const double fitness_span = Problem::improvement(problem_kind, average, best);
    if (std::isinf(fitness_span)) {
        const double rescaled_span = Problem::improvement(
            problem_kind, average * kOverflowRescaleFactor, best * kOverflowRescaleFactor);
        if (rescaled_span > 0.0 && std::isfinite(rescaled_span) && std::isfinite(current)) {
            return Problem::improvement(
                       problem_kind,
                       current * kOverflowRescaleFactor,
                       best * kOverflowRescaleFactor) /
                   rescaled_span;
        }
        return 0.0;
    }
    if (fitness_span > 0.0 && std::isfinite(current)) {
        return Problem::improvement(problem_kind, current, best) / fitness_span;
    }
    return 0.0;
}

double interpolate_toward_lower_bound_safely(double lower_bound,
                                             double retained_value,
                                             double ratio)
{
    if (lower_bound == 0.0) {
        return retained_value * ratio;
    }
    // Opposite signs can make (retained_value - lower_bound) overflow even when the bound span is finite.
    if (std::signbit(lower_bound) != std::signbit(retained_value)) {
        return (1.0 - ratio) * lower_bound + ratio * retained_value;
    }
    return lower_bound + (retained_value - lower_bound) * ratio;
}

}

FitnessGuidedFunction::FitnessGuidedFunction(Object default_lower_bound,
                                             Object default_upper_bound) :
    lower_bound_(default_lower_bound),
    upper_bound_(default_upper_bound),
    default_lower_bound_(default_lower_bound),
    default_upper_bound_(default_upper_bound)
{
}

FitnessGuidedFunction::FitnessGuidedFunction(Config config) :
    FitnessGuidedFunction(kDefaultLowerBound, kDefaultUpperBound)
{
    configure_from_parts(std::move(config.object),
                         std::move(config.best_input),
                         config.best_input_mode,
                         std::move(config.average),
                         std::move(config.current),
                         std::move(config.tau),
                         std::move(config.lower_bound),
                         std::move(config.upper_bound),
                         kAllowBoundConfig);
}

bool FitnessGuidedFunction::allows_bound_override() const noexcept
{
    return true;
}

const char* FitnessGuidedFunction::class_name() const noexcept
{
    return kClassName;
}

const char* FitnessGuidedFunction::best_input_name_for_mode(BestInputMode mode,
                                                            const char* cls)
{
    switch (mode) {
    case BestInputMode::Best:
        return kBestKey;
    case BestInputMode::Min:
        return kMinKey;
    case BestInputMode::Max:
        return kMaxKey;
    }
    throw std::invalid_argument(
        std::string(cls) + " received an invalid BestInputMode enumerator.");
}

const char* FitnessGuidedFunction::best_input_name() const noexcept
{
    switch (best_input_mode_) {
    case BestInputMode::Best:
        return kBestKey;
    case BestInputMode::Min:
        return kMinKey;
    case BestInputMode::Max:
        return kMaxKey;
    }
    return kMinKey;
}

void FitnessGuidedFunction::install_children_and_reset(BestInputMode mode,
                                                       FunctionPtr object_fn,
                                                       FunctionPtr best_fn,
                                                       FunctionPtr average_fn,
                                                       FunctionPtr current_fn,
                                                       FunctionPtr tau_fn,
                                                       FunctionPtr lower_bound_fn,
                                                       FunctionPtr upper_bound_fn)
{
    const bool has_lower_bound = (lower_bound_fn != nullptr);
    const bool has_upper_bound = (upper_bound_fn != nullptr);

    functions_.clear();
    add_function(std::move(object_fn));
    add_function(std::move(best_fn));
    add_function(std::move(average_fn));
    add_function(std::move(current_fn));
    add_function(std::move(tau_fn));
    if (lower_bound_fn) {
        add_function(std::move(lower_bound_fn));
    }
    if (upper_bound_fn) {
        add_function(std::move(upper_bound_fn));
    }

    has_lower_bound_child_ = has_lower_bound;
    has_upper_bound_child_ = has_upper_bound;
    best_input_mode_ = mode;
    problem_kind_ = default_problem_kind_for(mode);
    object_ = kInitialCachedValue;
    best_ = kInitialCachedValue;
    average_ = kInitialCachedValue;
    current_ = kInitialCachedValue;
    tau_ = kDefaultTau;
    lower_bound_ = default_lower_bound_;
    upper_bound_ = default_upper_bound_;
}

void FitnessGuidedFunction::replace_bound_child(const char* key,
                                                FunctionPtr bound_fn,
                                                bool& has_child,
                                                Object& cached_value,
                                                Object default_value)
{
    if (!allows_bound_override()) {
        throw std::invalid_argument(
            std::string(class_name()) +
            " uses fixed bounds and does not allow overriding \"" + key + "\".");
    }
    if (!bound_fn) {
        erase_named_child(key);
        has_child = false;
        cached_value = default_value;
        return;
    }
    auto cloned = clone_named_child(bound_fn, key, class_name());
    replace_named_child(key, std::move(cloned));
    has_child = true;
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
    const char* owner = class_name();
    const char* best_key = best_input_name_for_mode(best_input_mode, owner);

    auto cloned_object = clone_named_child(object, kObjectKey, owner);
    auto cloned_best = clone_named_child(best_input, best_key, owner);
    auto cloned_average = clone_named_child(average, kAverageKey, owner);
    auto cloned_current = clone_named_child(current, kCurrentKey, owner);
    auto cloned_tau = clone_named_child(tau, kTauKey, owner);

    FunctionPtr cloned_lower_bound = nullptr;
    FunctionPtr cloned_upper_bound = nullptr;
    if (allow_bound_config) {
        if (lower_bound) {
            cloned_lower_bound = clone_named_child(lower_bound, kLowerBoundKey, owner);
        }
        if (upper_bound) {
            cloned_upper_bound = clone_named_child(upper_bound, kUpperBoundKey, owner);
        }
    }

    install_children_and_reset(best_input_mode,
                               std::move(cloned_object),
                               std::move(cloned_best),
                               std::move(cloned_average),
                               std::move(cloned_current),
                               std::move(cloned_tau),
                               std::move(cloned_lower_bound),
                               std::move(cloned_upper_bound));
}

void FitnessGuidedFunction::set_object(FunctionPtr object)
{
    auto cloned = clone_named_child(object, kObjectKey, class_name());
    replace_named_child(kObjectKey, std::move(cloned));
}

void FitnessGuidedFunction::set_best_input(FunctionPtr best_input, BestInputMode mode)
{
    const char* owner = class_name();
    const char* best_key = best_input_name_for_mode(mode, owner);
    auto cloned = clone_named_child(best_input, best_key, owner);

    erase_named_child(kBestKey);
    erase_named_child(kMinKey);
    erase_named_child(kMaxKey);
    add_function(std::move(cloned));

    best_input_mode_ = mode;
    problem_kind_ = default_problem_kind_for(mode);
}

void FitnessGuidedFunction::set_average(FunctionPtr average)
{
    auto cloned = clone_named_child(average, kAverageKey, class_name());
    replace_named_child(kAverageKey, std::move(cloned));
}

void FitnessGuidedFunction::set_current(FunctionPtr current)
{
    auto cloned = clone_named_child(current, kCurrentKey, class_name());
    replace_named_child(kCurrentKey, std::move(cloned));
}

void FitnessGuidedFunction::set_tau(FunctionPtr tau)
{
    auto cloned = clone_named_child(tau, kTauKey, class_name());
    replace_named_child(kTauKey, std::move(cloned));
}

void FitnessGuidedFunction::set_lower_bound(FunctionPtr lower_bound)
{
    replace_bound_child(kLowerBoundKey,
                        std::move(lower_bound),
                        has_lower_bound_child_,
                        lower_bound_,
                        default_lower_bound_);
}

void FitnessGuidedFunction::set_upper_bound(FunctionPtr upper_bound)
{
    replace_bound_child(kUpperBoundKey,
                        std::move(upper_bound),
                        has_upper_bound_child_,
                        upper_bound_,
                        default_upper_bound_);
}

void FitnessGuidedFunction::setup(const Configuration& config,
                                  const PrototypeManager& pm)
{
    setup_impl(config, pm, kAllowBoundConfig);
}

void FitnessGuidedFunction::setup_impl(const Configuration& config,
                                       const PrototypeManager& pm,
                                       bool allow_bound_config)
{
    const char* owner = class_name();
    const ParsedBestInput parsed_best = parse_best_input_config(config, owner);

    auto object_fn = parse_required_child(config, pm, kObjectKey, owner);
    auto best_fn = parse_required_child(config, pm, parsed_best.key, owner);
    auto average_fn = parse_required_child(config, pm, kAverageKey, owner);
    auto current_fn = parse_required_child(config, pm, kCurrentKey, owner);
    auto tau_fn = parse_required_child(config, pm, kTauKey, owner);

    FunctionPtr lower_bound_fn = nullptr;
    FunctionPtr upper_bound_fn = nullptr;
    if (allow_bound_config) {
        lower_bound_fn = parse_optional_child(config, pm, kLowerBoundKey, owner);
        upper_bound_fn = parse_optional_child(config, pm, kUpperBoundKey, owner);
    }

    install_children_and_reset(parsed_best.mode,
                               std::move(object_fn),
                               std::move(best_fn),
                               std::move(average_fn),
                               std::move(current_fn),
                               std::move(tau_fn),
                               std::move(lower_bound_fn),
                               std::move(upper_bound_fn));
}

void FitnessGuidedFunction::init(std::shared_ptr<Repository> repos)
{
    const std::string owner = class_name();
    if (!repos) {
        throw std::invalid_argument(owner + "::init received a null Repository");
    }

    Problem::ProblemKind resolved_kind = default_problem_kind_for(best_input_mode_);
    if (repos->problem()) {
        resolved_kind = repos->problem()->problem_type();
        (void)Problem::worst_fitness(resolved_kind);
        validate_problem_direction_compatibility(best_input_mode_, resolved_kind, owner);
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
    validate_sampling_bounds(lower_bound_, upper_bound_, class_name());

    std::uniform_real_distribution<> unit_uniform;
    const double update_draw = random_->generate(unit_uniform);
    if (update_draw < tau_ && Problem::is_better(problem_kind_, current_, average_)) {
        const Object ratio = compute_normalized_fitness_ratio(
            problem_kind_, current_, average_, best_);
        return interpolate_toward_lower_bound_safely(lower_bound_, object_, ratio);
    }
    if (update_draw < tau_ && Problem::is_better_or_equal(problem_kind_, average_, current_)) {
        if (lower_bound_ == upper_bound_) {
            return lower_bound_;
        }
        std::uniform_real_distribution<> bound_uniform(lower_bound_, upper_bound_);
        return random_->generate(bound_uniform);
    }
    return object_;
}

void FitnessGuidedFunction::prepare()
{
    const char* owner = class_name();
    object_ = prepare_and_generate_child(kObjectKey, owner);
    best_ = prepare_and_generate_child(best_input_name(), owner);
    average_ = prepare_and_generate_child(kAverageKey, owner);
    current_ = prepare_and_generate_child(kCurrentKey, owner);
    tau_ = prepare_and_generate_child(kTauKey, owner);

    lower_bound_ = has_lower_bound_child_
        ? prepare_and_generate_child(kLowerBoundKey, owner)
        : default_lower_bound_;
    upper_bound_ = has_upper_bound_child_
        ? prepare_and_generate_child(kUpperBoundKey, owner)
        : default_upper_bound_;
}

unsigned int FitnessGuidedFunction::number_of_parameters() const
{
    return 0;
}

}
