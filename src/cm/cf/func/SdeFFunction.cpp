#include <utility>
#include "cm/cf/func/SdeFFunction.h"

namespace adef {

SdeFFunction::SdeFFunction() :
    DifferentialCombinationFunction("rand")
{
}

SdeFFunction::SdeFFunction(FunctionPtr rand_fn, unsigned int number_of_parameters) :
    DifferentialCombinationFunction("rand")
{
    configure_impl(std::move(rand_fn), number_of_parameters, "rand");
}

const char* SdeFFunction::class_name() const noexcept
{
    return "SdeFFunction";
}

void SdeFFunction::setup(const Configuration& config, const PrototypeManager& pm)
{
    setup_impl(config, pm, "rand");
}

void SdeFFunction::set_rand(FunctionPtr rand_fn)
{
    set_scale_impl(std::move(rand_fn));
}

}
