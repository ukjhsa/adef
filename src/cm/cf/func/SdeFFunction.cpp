#include <utility>
#include "cm/cf/func/SdeFFunction.h"

namespace adef {

namespace {

constexpr const char* kClassName = "SdeFFunction";
constexpr const char* kRandKey = "rand";

}

SdeFFunction::SdeFFunction() :
    DifferentialCombinationFunction(kRandKey)
{
}

SdeFFunction::SdeFFunction(FunctionPtr rand_fn, unsigned int number_of_parameters) :
    DifferentialCombinationFunction(kRandKey)
{
    configure_impl(std::move(rand_fn), number_of_parameters, kRandKey);
}

const char* SdeFFunction::class_name() const noexcept
{
    return kClassName;
}

void SdeFFunction::setup(const Configuration& config, const PrototypeManager& pm)
{
    setup_impl(config, pm, kRandKey);
}

void SdeFFunction::set_rand(FunctionPtr rand_fn)
{
    set_scale_impl(std::move(rand_fn));
}

}
