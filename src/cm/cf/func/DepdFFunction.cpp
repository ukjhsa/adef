#include <stdexcept>
#include <utility>
#include "cm/cf/func/DepdFFunction.h"

namespace adef {

namespace {

constexpr const char* kClassName = "DepdFFunction";
constexpr bool kRequireLowerBound = true;

}

DepdFFunction::DepdFFunction(FunctionPtr min_fn,
                             FunctionPtr max_fn,
                             FunctionPtr lower_bound)
{
    configure_impl(
        std::move(min_fn), std::move(max_fn), std::move(lower_bound), kRequireLowerBound);
}

const char* DepdFFunction::class_name() const noexcept
{
    return kClassName;
}

void DepdFFunction::setup(const Configuration& config, const PrototypeManager& pm)
{
    setup_impl(config, pm, kRequireLowerBound);
}

void DepdFFunction::set_lower_bound(FunctionPtr lower_bound)
{
    if (!lower_bound) {
        throw std::invalid_argument(
            "DepdFFunction requires a non-null \"lower_bound\" Function.");
    }
    ExtremumRatioFunction::set_lower_bound(std::move(lower_bound));
}

}
