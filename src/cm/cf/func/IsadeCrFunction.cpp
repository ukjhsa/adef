#include <utility>
#include "cm/cf/func/IsadeCrFunction.h"

namespace adef {

namespace {

constexpr const char* kClassName = "IsadeCrFunction";
constexpr double kFixedLowerBound = 0.0;
constexpr double kFixedUpperBound = 1.0;
constexpr bool kAllowBoundConfig = false;

}

IsadeCrFunction::IsadeCrFunction() :
    FitnessGuidedFunction(kFixedLowerBound, kFixedUpperBound)
{
}

IsadeCrFunction::IsadeCrFunction(Config config) :
    FitnessGuidedFunction(kFixedLowerBound, kFixedUpperBound)
{
    configure_from_parts(std::move(config.object),
                         std::move(config.best_input),
                         config.best_input_mode,
                         std::move(config.average),
                         std::move(config.current),
                         std::move(config.tau),
                         nullptr,
                         nullptr,
                         kAllowBoundConfig);
}

bool IsadeCrFunction::allows_bound_override() const noexcept
{
    return kAllowBoundConfig;
}

const char* IsadeCrFunction::class_name() const noexcept
{
    return kClassName;
}

void IsadeCrFunction::setup(const Configuration& config, const PrototypeManager& pm)
{
    setup_impl(config, pm, kAllowBoundConfig);
}

}
