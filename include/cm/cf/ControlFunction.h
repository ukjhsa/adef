#ifndef CONTROL_FUNCTION_H
#define CONTROL_FUNCTION_H

#include <cstddef>
#include <functional>
#include <memory>
#include "Prototype.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;
class BaseFunction;

/// Abstract storage interface for one or more BaseFunction instances.
class ControlFunction : public Prototype
{
public:

    virtual ~ControlFunction() = default;

    std::shared_ptr<ControlFunction> clone() const
    {
        return std::dynamic_pointer_cast<ControlFunction>(clone_impl());
    }

    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override = 0;

    virtual void init(std::shared_ptr<Repository> repos) = 0;

    virtual std::shared_ptr<BaseFunction> at(std::size_t index) = 0;

    virtual std::size_t number_of_functions() const = 0;

    /// Invokes @p func once for each non-null unique managed function.
    virtual void for_each_function(
        const std::function<void(std::shared_ptr<BaseFunction>)>& func)
    {
        const auto count = number_of_functions();
        for (std::size_t index = 0; index < count; ++index) {
            auto function = at(index);
            if (function) {
                func(function);
            }
        }
    }

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override = 0;
};

}

#endif
