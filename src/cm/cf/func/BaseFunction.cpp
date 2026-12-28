#include <memory>
#include <stdexcept>
#include <vector>
#include <string>
#include <algorithm>
#include "cm/cf/func/BaseFunction.h"
#include "Repository.h"
#include "Random.h"

namespace adef {

namespace {

constexpr const char* kDefaultFunctionName = "root";

template<typename Children, typename Action>
void for_each_non_null_child(Children& children, Action&& action)
{
    for (auto& child : children) {
        if (child) {
            action(*child);
        }
    }
}

void ensure_no_nested_learning_period(const BaseFunction::BaseFunctionPtrList& children)
{
    for (const auto& child : children) {
        if (child && child->contains_learning_period_in_consolidate_chain()) {
            throw std::invalid_argument(
                "Invalid BaseFunction configuration: generation-window mode cannot "
                "propagate through a nested LearningPeriodFunction.");
        }
    }
}

}

BaseFunction::BaseFunction() : name_(kDefaultFunctionName), functions_()
{
}

BaseFunction::BaseFunction(const BaseFunction& rhs) : Prototype(rhs), name_(rhs.name_)
{
    functions_.reserve(rhs.functions_.size());
    for (const auto& child : rhs.functions_) {
        functions_.push_back(child ? child->clone() : nullptr);
    }
}

void BaseFunction::init(std::shared_ptr<Repository> repos)
{
    random_ = repos->random();
    for_each_non_null_child(functions_, [&repos](BaseFunction& child) {
        child.init(repos);
    });
}

void BaseFunction::prepare()
{
    for_each_non_null_child(functions_, [](BaseFunction& child) {
        child.prepare();
    });
}

void BaseFunction::consolidate()
{
    for_each_non_null_child(functions_, [](BaseFunction& child) {
        child.consolidate();
    });
}

void BaseFunction::for_each_controlled_function(
    const std::function<void(BaseFunctionPtr)>& func) const
{
    for_each_non_null_child(functions_, [&func](const BaseFunction& child) {
        child.for_each_controlled_function(func);
    });
}

void BaseFunction::set_generation_window_mode(bool enabled)
{
    validate_generation_window_mode(enabled, memory_retention(), "BaseFunction");
    if (enabled) {
        ensure_no_nested_learning_period(functions_);
    }
    for_each_non_null_child(functions_, [enabled](BaseFunction& child) {
        child.set_generation_window_mode(enabled);
    });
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
    for_each_non_null_child(functions_, [](BaseFunction& child) {
        child.reset_generation_window();
    });
}

void BaseFunction::set_active_generation(int generation)
{
    for_each_non_null_child(functions_, [generation](BaseFunction& child) {
        child.set_active_generation(generation);
    });
}

void BaseFunction::evict_before_generation(int min_generation)
{
    for_each_non_null_child(functions_, [min_generation](BaseFunction& child) {
        child.evict_before_generation(min_generation);
    });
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

    bool has_replaced = false;
    for (auto child_it = functions_.begin(); child_it != functions_.end(); ) {
        if (*child_it && (*child_it)->function_name() == key) {
            if (!has_replaced) {
                *child_it = child;
                has_replaced = true;
                ++child_it;
            }
            else {
                child_it = functions_.erase(child_it);
            }
        }
        else {
            ++child_it;
        }
    }
    if (!has_replaced) {
        functions_.push_back(std::move(child));
    }
}

void BaseFunction::erase_named_child(const std::string& key)
{
    functions_.erase(
        std::remove_if(
            functions_.begin(),
            functions_.end(),
            [&key](const BaseFunctionPtr& child) {
                return child && child->function_name() == key;
            }),
        functions_.end());
}

BaseFunction::BaseFunctionPtr BaseFunction::get_function(const std::string& name) const
{
    const auto child_it = std::find_if(
        functions_.begin(),
        functions_.end(),
        [&name](const BaseFunctionPtr& child) {
            return child && child->function_name() == name;
        });
    return child_it != functions_.end() ? *child_it : nullptr;
}

BaseFunction::BaseFunctionPtrList BaseFunction::get_all_functions() const
{
    return functions_;
}

}
