#include <utility>
#include "cm/cf/func/IsadeFFunction.h"

namespace adef {

namespace {

constexpr const char* kClassName = "IsadeFFunction";
constexpr double kFixedLowerBound = 0.1;
constexpr double kFixedUpperBound = 1.0;
constexpr bool kAllowBoundConfig = false;

}

IsadeFFunction::IsadeFFunction() :
    FitnessGuidedFunction(kFixedLowerBound, kFixedUpperBound)
{
}

IsadeFFunction::IsadeFFunction(Config config) :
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

bool IsadeFFunction::allows_bound_override() const noexcept
{
    return kAllowBoundConfig;
}

const char* IsadeFFunction::class_name() const noexcept
{
    return kClassName;
}

void IsadeFFunction::setup(const Configuration& config, const PrototypeManager& pm)
{
    setup_impl(config, pm, kAllowBoundConfig);
}

}
