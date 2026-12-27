#include <memory>
#include <stdexcept>
#include <utility>
#include "cm/SadeCrControlMechanism.h"
#include "cm/cp/BaseControlParameter.h"
#include "cm/cf/ControlFunction.h"
#include "cm/cf/func/BaseFunction.h"
#include "cm/cs/ControlSelection.h"
#include "cm/cu/ControlUpdate.h"
#include "Repository.h"
#include "Parameters.h"

namespace adef {

SadeCrControlMechanism::SadeCrControlMechanism(Config config) :
    ControlMechanism<double>(std::move(config))
{
}

void SadeCrControlMechanism::select(std::shared_ptr<Repository> repos)
{
    if (!selection_ || !parameter_ || !function_) {
        throw std::logic_error(
            "SadeCrControlMechanism is missing required components for select().");
    }
    auto index = repos->parameters()->take_out<std::size_t>("target_index");
    auto root = function_->at(index);
    if (!root) {
        throw std::logic_error(
            "SadeCrControlMechanism received a null Function at target_index.");
    }
    auto func = root->get_function("mean");
    selection_->select(repos, parameter_, func);
}

std::shared_ptr<BaseFunction> SadeCrControlMechanism::resolve_update_target(
    std::shared_ptr<BaseFunction> root) const
{
    return root ? root->get_function("mean") : nullptr;
}

}
