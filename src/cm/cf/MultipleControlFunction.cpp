#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>
#include "cm/cf/MultipleControlFunction.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "cm/cf/func/BaseFunction.h"

namespace adef {

namespace {

std::vector<std::shared_ptr<BaseFunction>> clone_function_slots(
    unsigned int slot_count,
    const BaseFunction& prototype,
    const char* clone_failure_message)
{
    std::vector<std::shared_ptr<BaseFunction>> slots;
    slots.reserve(slot_count);
    for (unsigned int slot_index = 0; slot_index < slot_count; ++slot_index) {
        auto cloned_slot = prototype.clone();
        if (!cloned_slot) {
            throw std::invalid_argument(clone_failure_message);
        }
        slots.push_back(std::move(cloned_slot));
    }
    return slots;
}

}

MultipleControlFunction::MultipleControlFunction(
    unsigned int number_of_functions,
    std::shared_ptr<const BaseFunction> prototype)
{
    set_functions(number_of_functions, std::move(prototype));
}

MultipleControlFunction::MultipleControlFunction(
    std::vector<std::shared_ptr<BaseFunction>> functions)
{
    set_functions(std::move(functions));
}

MultipleControlFunction::MultipleControlFunction(const MultipleControlFunction& rhs) :
    ControlFunction(rhs)
{
    functions_.reserve(rhs.functions_.size());
    for (const auto& function : rhs.functions_) {
        functions_.push_back(function ? function->clone() : nullptr);
    }
}

void MultipleControlFunction::setup(const Configuration& config, const PrototypeManager& pm)
{
    const auto slot_count = config.get_uint_value("number_of_functions");
    auto prototype_function = make_and_setup_type<BaseFunction>("Function", config, pm);
    if (!prototype_function) {
        throw std::invalid_argument(
            "MultipleControlFunction requires a compatible \"Function\".");
    }

    functions_ = clone_function_slots(
        slot_count,
        *prototype_function,
        "MultipleControlFunction failed to clone \"Function\" prototype.");
}

void MultipleControlFunction::set_functions(
    unsigned int number_of_functions,
    std::shared_ptr<const BaseFunction> prototype)
{
    if (!prototype) {
        throw std::invalid_argument(
            "MultipleControlFunction requires a non-null Function prototype.");
    }

    functions_ = clone_function_slots(
        number_of_functions,
        *prototype,
        "MultipleControlFunction failed to clone Function prototype.");
}

void MultipleControlFunction::set_functions(
    std::vector<std::shared_ptr<BaseFunction>> functions)
{
    for (const auto& function : functions) {
        if (!function) {
            throw std::invalid_argument(
                "MultipleControlFunction does not allow null Function elements.");
        }
    }
    functions_ = std::move(functions);
}

void MultipleControlFunction::init(std::shared_ptr<Repository> repos)
{
    for (std::size_t slot_index = 0; slot_index < functions_.size(); ++slot_index) {
        if (!functions_[slot_index]) {
            throw std::logic_error(
                "MultipleControlFunction contains a null Function element.");
        }
        functions_[slot_index]->init(repos);
    }
}

std::shared_ptr<BaseFunction> MultipleControlFunction::at(std::size_t index)
{
    return functions_.at(index);
}

}
