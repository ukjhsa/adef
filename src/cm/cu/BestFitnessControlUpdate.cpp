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

void BestFitnessControlUpdate::setup(const Configuration& /*config*/,
                                     const PrototypeManager& /*pm*/)
{
}

void BestFitnessControlUpdate::update(std::shared_ptr<Repository> repos,
                                      std::shared_ptr<BaseControlParameter> /*parameter*/,
                                      std::shared_ptr<BaseFunction> function) const
{
    if (!repos) {
        throw std::invalid_argument(
            "BestFitnessControlUpdate received a null Repository");
    }
    if (!function) {
        throw std::invalid_argument(
            "BestFitnessControlUpdate received a null BaseFunction");
    }

    const auto summary = repos->population_fitness_summary();
    if (summary.count == 0) {
        throw std::out_of_range("Population is empty");
    }

    const auto kind = repos->problem()
                          ? repos->problem()->problem_type()
                          : Problem::MIN;
    double best_fitness = 0.0;
    switch (kind) {
    case Problem::MIN:
        best_fitness = summary.min;
        break;
    case Problem::MAX:
        best_fitness = summary.max;
        break;
    default:
        throw std::domain_error("The problem type error.");
    }

    auto succ = function->record({ best_fitness }, "best");
    if (!succ) {
        throw std::runtime_error(
            "No functions accept parameters \"best\" "
            "in the \"" + function->function_name() + "\"");
    }
}

}
