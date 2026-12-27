#include <memory>
#include <stdexcept>
#include <vector>
#include <string>
#include <algorithm>
#include "cm/cf/func/BaseFunction.h"
#include "Repository.h"
#include "Random.h"

namespace adef {

BaseFunction::BaseFunction() : name_("root"), functions_()
{
}

BaseFunction::BaseFunction(const BaseFunction & rhs) : Prototype(rhs), name_(rhs.name_)
{
    functions_.reserve(rhs.functions_.size());
    for (auto&& func : rhs.functions_) {
        if (func) { functions_.push_back(func->clone()); }
        else { functions_.push_back(nullptr); }
    }
}

void BaseFunction::init(std::shared_ptr<Repository> repos)
{
    random_ = repos->random();
    for (auto& func : functions_) {
        if (func) {
            func->init(repos);
        }
    }
}

void BaseFunction::prepare()
{
    for (auto& func : functions_) {
        if (func) {
            func->prepare();
        }
    }
}

void BaseFunction::consolidate()
{
    for (auto& func : functions_) {
        if (func) {
            func->consolidate();
        }
    }
}

void BaseFunction::for_each_controlled_function(
    const std::function<void(BaseFunctionPtr)>& func) const
{
    for (const auto& child : functions_) {
        if (child) {
            child->for_each_controlled_function(func);
        }
    }
}

void BaseFunction::set_generation_window_mode(bool enabled)
{
    validate_generation_window_mode(enabled, memory_retention(), "BaseFunction");
    if (enabled) {
        for (const auto& child : functions_) {
            if (child && child->contains_learning_period_in_consolidate_chain()) {
                throw std::invalid_argument(
                    "Invalid BaseFunction configuration: generation-window mode cannot "
                    "propagate through a nested LearningPeriodFunction.");
            }
        }
    }
    for (auto& child : functions_) {
        if (child) {
            child->set_generation_window_mode(enabled);
        }
    }
}

MemoryRetention BaseFunction::memory_retention() const noexcept
{
    for (const auto& child : functions_) {
        if (child && child->memory_retention() == MemoryRetention::Rolling) {
            return MemoryRetention::Rolling;
        }
    }
    return MemoryRetention::Reset;
}

void BaseFunction::reset_generation_window()
{
    for (auto& child : functions_) {
        if (child) {
            child->reset_generation_window();
        }
    }
}

void BaseFunction::set_active_generation(int generation)
{
    for (auto& child : functions_) {
        if (child) {
            child->set_active_generation(generation);
        }
    }
}

void BaseFunction::evict_before_generation(int min_generation)
{
    for (auto& child : functions_) {
        if (child) {
            child->evict_before_generation(min_generation);
        }
    }
}

bool BaseFunction::contains_learning_period_in_consolidate_chain() const noexcept
{
    if (is_learning_period_function()) {
        return true;
    }
    for (const auto& child : functions_) {
        if (child && child->contains_learning_period_in_consolidate_chain()) {
            return true;
        }
    }
    return false;
}

void BaseFunction::add_function(BaseFunctionPtr function)
{
    functions_.push_back(function);
}

void BaseFunction::replace_named_child(const std::string& key, BaseFunctionPtr child)
{
    if (!child) {
        erase_named_child(key);
        return;
    }

    bool replaced = false;
    for (auto it = functions_.begin(); it != functions_.end(); ) {
        if (*it && (*it)->function_name() == key) {
            if (!replaced) {
                *it = child;
                replaced = true;
                ++it;
            }
            else {
                it = functions_.erase(it);
            }
        }
        else {
            ++it;
        }
    }
    if (!replaced) {
        functions_.push_back(std::move(child));
    }
}

void BaseFunction::erase_named_child(const std::string& key)
{
    functions_.erase(
        std::remove_if(
            functions_.begin(),
            functions_.end(),
            [&key](const BaseFunctionPtr& target) {
                return target && target->function_name() == key;
            }),
        functions_.end());
}

BaseFunction::BaseFunctionPtr BaseFunction::get_function(const std::string & name) const
{
    auto it = std::find_if(
        functions_.begin(),
        functions_.end(),
        [&](const BaseFunctionPtr& target) {
        if (target && target->function_name() == name) { return true; }
        else { return false; }
    });
    if (it != functions_.end()) {
        return *it;
    }
    else {
        return nullptr;
    }
}

BaseFunction::BaseFunctionPtrList BaseFunction::get_all_functions() const
{
    return functions_;
}

}
