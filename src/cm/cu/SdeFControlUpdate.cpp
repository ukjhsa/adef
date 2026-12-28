#include <any>
#include <cstddef>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
#include "cm/cu/SdeFControlUpdate.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "Random.h"
#include "cm/cp/ControlParameter.h"
#include "cm/cf/func/Function.h"
#include "Population.h"

namespace adef {

namespace {

constexpr std::size_t kFirstPopulationIndex = 0;

std::vector<std::any> gather_sampled_parameters(
    const ControlParameter<SdeFControlUpdate::Object>& typed_parameter,
    const std::vector<std::size_t>& sampled_indices)
{
    std::vector<std::any> sampled_values;
    sampled_values.reserve(sampled_indices.size());
    for (const std::size_t population_index : sampled_indices) {
        sampled_values.push_back(typed_parameter.load(population_index));
    }
    return sampled_values;
}

}

void SdeFControlUpdate::setup(const Configuration& config,
                              const PrototypeManager& pm)
{
    (void)config;
    (void)pm;
}

void SdeFControlUpdate::update(std::shared_ptr<Repository> repos,
                               std::shared_ptr<BaseControlParameter> parameter,
                               std::shared_ptr<BaseFunction> function) const
{
    auto typed_parameter = std::dynamic_pointer_cast<ControlParameter<Object>>(parameter);
    auto typed_function = std::dynamic_pointer_cast<Function<Object>>(function);

    const std::size_t required_parameter_count = typed_function->number_of_parameters();
    const std::vector<std::size_t> sampled_indices =
        repos->random()->sample_exclusive_indices(
            required_parameter_count,
            kFirstPopulationIndex,
            repos->population()->population_size());

    const std::vector<std::any> sampled_values =
        gather_sampled_parameters(*typed_parameter, sampled_indices);
    const bool recorded = typed_function->record(sampled_values);
    if (!recorded) {
        throw std::runtime_error(
            "No functions accept parameters "
            "in the \"" + function->function_name() + "\"");
    }
}

}
