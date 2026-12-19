#include "cm/cf/func/SdeFFunction.h"

namespace adef {

SdeFFunction::SdeFFunction() :
    DifferentialCombinationFunction("rand")
{
}

const char* SdeFFunction::class_name() const noexcept
{
    return "SdeFFunction";
}

void SdeFFunction::setup(const Configuration& config, const PrototypeManager& pm)
{
    setup_impl(config, pm, "rand");
}

}
