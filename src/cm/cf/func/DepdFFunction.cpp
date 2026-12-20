#include "cm/cf/func/DepdFFunction.h"

namespace adef {

const char* DepdFFunction::class_name() const noexcept
{
    return "DepdFFunction";
}

void DepdFFunction::setup(const Configuration& config, const PrototypeManager& pm)
{
    setup_impl(config, pm, true);
}

}
