#include "cm/cf/func/IsadeCrFunction.h"

namespace adef {

IsadeCrFunction::IsadeCrFunction() :
    FitnessGuidedFunction(0.0, 1.0)
{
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
