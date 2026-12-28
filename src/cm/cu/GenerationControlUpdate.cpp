#include <memory>
#include <string>
#include <limits>
#include <stdexcept>
#include "cm/cu/GenerationControlUpdate.h"
#include "cm/cp/BaseControlParameter.h"
#include "cm/cf/func/BaseFunction.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "Parameters.h"

namespace adef {

namespace {

constexpr const char* kGenerationKey = "generation";

int narrow_generation_to_int(unsigned int generation)
{
    if (generation > static_cast<unsigned int>(std::numeric_limits<int>::max())) {
        throw std::overflow_error(
            "Generation value exceeds the maximum representable int value");
    }
    return static_cast<int>(generation);
}

}

void GenerationControlUpdate::setup(const Configuration& config,
                                    const PrototypeManager& pm)
{
    (void)config;
    (void)pm;
}

void GenerationControlUpdate::update(std::shared_ptr<Repository> repos,
                                     std::shared_ptr<BaseControlParameter> parameter,
                                     std::shared_ptr<BaseFunction> function) const
{
    (void)parameter;
    const unsigned int generation =
        repos->parameters()->take_out<unsigned int>(kGenerationKey);
    const int narrowed_generation = narrow_generation_to_int(generation);
    const bool recorded = function->record({ narrowed_generation }, kGenerationKey);
    if (!recorded) {
        throw std::runtime_error(
            "No functions accept parameters \"" + std::string(kGenerationKey) + "\" "
            "in the \"" + function->function_name() + "\"");
    }
}

}
