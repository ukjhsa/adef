#include <utility>
#include "cm/cf/func/IsadeCrFunction.h"

namespace adef {

IsadeCrFunction::IsadeCrFunction() :
    FitnessGuidedFunction(0.0, 1.0)
{
}

IsadeCrFunction::IsadeCrFunction(Config config) :
    FitnessGuidedFunction(0.0, 1.0)
{
    configure_from_parts(std::move(config.object),
                         std::move(config.best_input),
                         config.best_input_mode,
                         std::move(config.average),
                         std::move(config.current),
                         std::move(config.tau),
                         nullptr,
                         nullptr,
                         false);
}

bool IsadeCrFunction::allows_bound_override() const noexcept
{
    return false;
}

const char* IsadeCrFunction::class_name() const noexcept
{
    return "IsadeCrFunction";
}

void IsadeCrFunction::setup(const Configuration& config, const PrototypeManager& pm)
{
    setup_impl(config, pm, false);
}

}
