#include <memory>
#include <vector>
#include <string>
#include <cmath>
#include <random>
#include <stdexcept>
#include "cm/cf/func/IsadeFFunction.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "Problem.h"
#include "Random.h"
#include "Individual.h"

namespace adef {

const char* IsadeFFunction::best_input_name() const noexcept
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

void IsadeFFunction::setup(const Configuration& config, const PrototypeManager& pm)
{
    auto best_config = config.get_config("best");
    auto min_config = config.get_config("min");
    auto max_config = config.get_config("max");

    const int configured_count =
        (!best_config.is_null() ? 1 : 0) +
        (!min_config.is_null() ? 1 : 0) +
        (!max_config.is_null() ? 1 : 0);
    if (configured_count == 0) {
        throw std::invalid_argument(
            "IsadeFFunction requires exactly one of \"best\", \"min\", or \"max\".");
    }
    if (configured_count > 1) {
        throw std::invalid_argument(
            "IsadeFFunction accepts only one of \"best\", \"min\", or \"max\".");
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

    auto object_config = config.get_config("object");
    auto object = make_and_setup_type<Function<Object>>(object_config, pm);
    if (!object) {
        throw std::invalid_argument("IsadeFFunction requires a valid \"object\" Function.");
    }
    object->set_function_name("object");

    auto best_fn = make_and_setup_type<Function<Object>>(best_input_config, pm);
    if (!best_fn) {
        throw std::invalid_argument(
            std::string("IsadeFFunction requires a valid \"") +
            parsed_best_name + "\" Function.");
    }
    best_fn->set_function_name(parsed_best_name);

    auto average_config = config.get_config("average");
    auto average = make_and_setup_type<Function<Object>>(average_config, pm);
    if (!average) {
        throw std::invalid_argument("IsadeFFunction requires a valid \"average\" Function.");
    }
    average->set_function_name("average");

    auto current_config = config.get_config("current");
    auto current = make_and_setup_type<Function<Object>>(current_config, pm);
    if (!current) {
        throw std::invalid_argument("IsadeFFunction requires a valid \"current\" Function.");
    }
    current->set_function_name("current");

    auto tau_config = config.get_config("tau");
    auto tau = make_and_setup_type<Function<Object>>(tau_config, pm);
    if (!tau) {
        throw std::invalid_argument("IsadeFFunction requires a valid \"tau\" Function.");
    }
    tau->set_function_name("tau");

    functions_.clear();
    add_function(object);
    add_function(best_fn);
    add_function(average);
    add_function(current);
    add_function(tau);

    best_input_mode_ = parsed_mode;
    problem_kind_ = (parsed_mode == BestInputMode::Max) ? Problem::MAX : Problem::MIN;
    object_ = 0.0;
    best_ = 0.0;
    average_ = 0.0;
    current_ = 0.0;
    tau_ = 0.1;
}

void IsadeFFunction::init(std::shared_ptr<Repository> repos)
{
    if (!repos) {
        throw std::invalid_argument(
            "IsadeFFunction::init received a null Repository");
    }

    Problem::ProblemKind resolved_kind =
        (best_input_mode_ == BestInputMode::Max) ? Problem::MAX : Problem::MIN;
    if (repos->problem()) {
        resolved_kind = repos->problem()->problem_type();
        (void)Problem::worst_fitness(resolved_kind);
        if (best_input_mode_ == BestInputMode::Min &&
            resolved_kind == Problem::MAX) {
            throw std::invalid_argument(
                "IsadeFFunction configured with \"min\" does not support "
                "maximization problems; configure \"best\" with "
                "BestFitnessControlUpdate (or \"max\" with "
                "MaxFitnessControlUpdate).");
        }
        if (best_input_mode_ == BestInputMode::Max &&
            resolved_kind == Problem::MIN) {
            throw std::invalid_argument(
                "IsadeFFunction configured with \"max\" does not support "
                "minimization problems; configure \"best\" with "
                "BestFitnessControlUpdate (or \"min\" with "
                "MinFitnessControlUpdate).");
        }
    }

    BaseFunction::init(repos);
    problem_kind_ = resolved_kind;
}

IsadeFFunction::Object IsadeFFunction::generate()
{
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
        return 0.1 + (object_ - 0.1) * ratio;
    }
    else if (random < tau_ && Problem::is_better_or_equal(problem_kind_, average_, current_)) {
        std::uniform_real_distribution<> uniform(0.1, 1);
        return random_->generate(uniform);
    }
    else {
        return object_;
    }
}

void IsadeFFunction::prepare()
{
    auto object = get_function("object");
    object->prepare();
    object_ = object->generate();

    auto best = get_function(best_input_name());
    best->prepare();
    best_ = best->generate();

    auto average = get_function("average");
    average->prepare();
    average_ = average->generate();

    auto current = get_function("current");
    current->prepare();
    current_ = current->generate();

    auto tau = get_function("tau");
    tau->prepare();
    tau_ = tau->generate();
}

unsigned int IsadeFFunction::number_of_parameters() const
{
    return 0;
}

}
