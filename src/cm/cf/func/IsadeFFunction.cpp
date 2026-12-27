#include <utility>
#include "cm/cf/func/IsadeFFunction.h"

namespace adef {

IsadeFFunction::IsadeFFunction() :
    FitnessGuidedFunction(0.1, 1.0)
{
}

IsadeFFunction::IsadeFFunction(Config config) :
    FitnessGuidedFunction(0.1, 1.0)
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

bool IsadeFFunction::allows_bound_override() const noexcept
{
    return false;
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
