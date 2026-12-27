#include <memory>
#include <string>
#include <stdexcept>
#include "cm/cu/MinFitnessControlUpdate.h"
#include "cm/cp/BaseControlParameter.h"
#include "cm/cf/func/BaseFunction.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"

namespace adef {

namespace {

constexpr const char* kMinKey = "min";

}

void MinFitnessControlUpdate::setup(const Configuration& config,
                                    const PrototypeManager& pm)
{
    (void)config;
    (void)pm;
}

void MinFitnessControlUpdate::update(std::shared_ptr<Repository> repos,
                                     std::shared_ptr<BaseControlParameter> parameter,
                                     std::shared_ptr<BaseFunction> function) const
{
    (void)parameter;
    const PopulationFitnessSummary summary = repos->population_fitness_summary();
    if (summary.count == 0) {
        throw std::out_of_range("Population is empty");
    }
    const bool recorded = function->record({ summary.min }, kMinKey);
    if (!recorded) {
        throw std::runtime_error(
            "No functions accept parameters \"min\" "
            "in the \"" + function->function_name() + "\"");
    }
}

}
