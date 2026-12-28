#include <cstddef>
#include <memory>
#include <string>
#include <stdexcept>
#include "cm/cu/CurrentFitnessControlUpdate.h"
#include "cm/cp/BaseControlParameter.h"
#include "cm/cf/func/BaseFunction.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "Population.h"
#include "Parameters.h"
#include "Individual.h"

namespace adef {

namespace {

constexpr const char* kTargetIndexKey = "target_index";
constexpr const char* kCurrentKey = "current";

}

void CurrentFitnessControlUpdate::setup(const Configuration& config,
                                        const PrototypeManager& pm)
{
    (void)config;
    (void)pm;
}

void CurrentFitnessControlUpdate::update(std::shared_ptr<Repository> repos,
                                         std::shared_ptr<BaseControlParameter> parameter,
                                         std::shared_ptr<BaseFunction> function) const
{
    (void)parameter;
    const std::size_t target_index =
        repos->parameters()->take_out<std::size_t>(kTargetIndexKey);
    const double current_fitness = repos->population()->at(target_index)->fitness();
    const bool recorded = function->record({ current_fitness }, kCurrentKey);
    if (!recorded) {
        throw std::runtime_error(
            "No functions accept parameters \"current\" "
            "in the \"" + function->function_name() + "\"");
    }
}

}
