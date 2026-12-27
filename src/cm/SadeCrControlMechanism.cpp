#include <cstddef>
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

namespace {

constexpr const char* kTargetIndexParameterKey = "target_index";
constexpr const char* kMeanSubfunctionKey = "mean";

}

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
    const auto target_index =
        repos->parameters()->take_out<std::size_t>(kTargetIndexParameterKey);
    auto root_function = function_->at(target_index);
    if (!root_function) {
        throw std::logic_error(
            "SadeCrControlMechanism received a null Function at target_index.");
    }
    auto mean_function = root_function->get_function(kMeanSubfunctionKey);
    selection_->select(repos, parameter_, mean_function);
}

std::shared_ptr<BaseFunction> SadeCrControlMechanism::resolve_update_target(
    std::shared_ptr<BaseFunction> root) const
{
    return root ? root->get_function(kMeanSubfunctionKey) : nullptr;
}

}
