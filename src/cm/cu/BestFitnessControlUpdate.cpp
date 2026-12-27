#include <memory>
#include <stdexcept>
#include <string>
#include "cm/cu/BestFitnessControlUpdate.h"
#include "cm/cp/BaseControlParameter.h"
#include "cm/cf/func/BaseFunction.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "Problem.h"

namespace adef {

namespace {

constexpr const char* kBestKey = "best";

double select_best_fitness(const PopulationFitnessSummary& summary,
                           Problem::ProblemKind problem_kind)
{
    switch (problem_kind) {
    case Problem::MIN:
        return summary.min;
    case Problem::MAX:
        return summary.max;
    default:
        throw std::domain_error("The problem type error.");
    }
}

}

void BestFitnessControlUpdate::setup(const Configuration& config,
                                     const PrototypeManager& pm)
{
    (void)config;
    (void)pm;
}

void BestFitnessControlUpdate::update(std::shared_ptr<Repository> repos,
                                      std::shared_ptr<BaseControlParameter> parameter,
                                      std::shared_ptr<BaseFunction> function) const
{
    (void)parameter;
    if (!repos) {
        throw std::invalid_argument(
            "BestFitnessControlUpdate received a null Repository");
    }
    if (!function) {
        throw std::invalid_argument(
            "BestFitnessControlUpdate received a null BaseFunction");
    }

    const PopulationFitnessSummary summary = repos->population_fitness_summary();
    if (summary.count == 0) {
        throw std::out_of_range("Population is empty");
    }

    const Problem::ProblemKind problem_kind =
        repos->problem() ? repos->problem()->problem_type() : Problem::MIN;
    const double best_fitness = select_best_fitness(summary, problem_kind);

    const bool recorded = function->record({ best_fitness }, kBestKey);
    if (!recorded) {
        throw std::runtime_error(
            "No functions accept parameters \"best\" "
            "in the \"" + function->function_name() + "\"");
    }
}

}
