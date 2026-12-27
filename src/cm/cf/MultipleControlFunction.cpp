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
    for (auto&& func : rhs.functions_) {
        if (func) { functions_.push_back(func->clone()); }
        else { functions_.push_back(nullptr); }
    }
}

void MultipleControlFunction::setup(const Configuration& config, const PrototypeManager& pm)
{
    const auto size = config.get_uint_value("number_of_functions");
    auto function = make_and_setup_type<BaseFunction>("Function", config, pm);
    if (!function) {
        throw std::invalid_argument(
            "MultipleControlFunction requires a compatible \"Function\".");
    }

    std::vector<std::shared_ptr<BaseFunction>> parsed_functions;
    parsed_functions.reserve(size);
    for (unsigned int idx = 0; idx < size; ++idx) {
        auto cloned = function->clone();
        if (!cloned) {
            throw std::invalid_argument(
                "MultipleControlFunction failed to clone \"Function\" prototype.");
        }
        parsed_functions.push_back(std::move(cloned));
    }
    functions_ = std::move(parsed_functions);
}

void MultipleControlFunction::set_functions(
    unsigned int number_of_functions,
    std::shared_ptr<const BaseFunction> prototype)
{
    if (!prototype) {
        throw std::invalid_argument(
            "MultipleControlFunction requires a non-null Function prototype.");
    }

    std::vector<std::shared_ptr<BaseFunction>> next_functions;
    next_functions.reserve(number_of_functions);
    for (unsigned int idx = 0; idx < number_of_functions; ++idx) {
        auto cloned = prototype->clone();
        if (!cloned) {
            throw std::invalid_argument(
                "MultipleControlFunction failed to clone Function prototype.");
        }
        next_functions.push_back(std::move(cloned));
    }
    functions_ = std::move(next_functions);
}

void MultipleControlFunction::set_functions(
    std::vector<std::shared_ptr<BaseFunction>> functions)
{
    for (const auto& func : functions) {
        if (!func) {
            throw std::invalid_argument(
                "MultipleControlFunction does not allow null Function elements.");
        }
    }
    functions_ = std::move(functions);
}

void MultipleControlFunction::init(std::shared_ptr<Repository> repos)
{
    for (std::size_t idx = 0; idx < functions_.size(); ++idx)
    {
        if (!functions_[idx]) {
            throw std::logic_error(
                "MultipleControlFunction contains a null Function element.");
        }
        functions_[idx]->init(repos);
    }
}

std::shared_ptr<BaseFunction> MultipleControlFunction::at(std::size_t index)
{
    return functions_.at(index);
}

}
