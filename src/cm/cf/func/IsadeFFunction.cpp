#include "cm/cf/func/IsadeFFunction.h"

namespace adef {

IsadeFFunction::IsadeFFunction() :
    FitnessGuidedFunction(0.1, 1.0)
{
}

const char* IsadeFFunction::class_name() const noexcept
{
    return "IsadeFFunction";
}

void IsadeFFunction::setup(const Configuration& config, const PrototypeManager& pm)
{
    setup_impl(config, pm, false);
}

}
