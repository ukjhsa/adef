#ifndef VARIABLE_FUNCTION_H
#define VARIABLE_FUNCTION_H

#include <memory>
#include <vector>
#include <string>
#include <any>
#include <stdexcept>
#include <utility>
#include "Function.h"
#include "cm/ControlledObject.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Individual.h"

namespace adef {

/**
@brief Function storing a mutable object replaced via record().

JSON keys:
- `"object"` (optional): initial scalar value or Prototype object matching @c Object; defaults to @c Object().
*/
template<typename T>
class VariableFunction : public Function<T>
{
public:

    using Object = typename Function<T>::Object;

    VariableFunction() = default;

    /**
    @brief Initializes with @p object; non-null @c std::shared_ptr<Prototype> values are cloned, null is permitted.
    @exception std::invalid_argument if a non-null pointer fails to clone.
    */
    explicit VariableFunction(Object object)
    {
        set_object(std::move(object));
    }
    VariableFunction(const VariableFunction& rhs) = default;

    std::shared_ptr<VariableFunction> clone() const
    {
        return std::dynamic_pointer_cast<VariableFunction>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        auto object_config = config.get_config("object");
        CO parsed_object{};
        if (object_config.is_null()) {
            parsed_object = CO::create(Object());
        }
        else {
            parsed_object = Function<T>::parse_controlled_object(
                object_config, pm, "VariableFunction", "\"object\"");
        }
        object_ = std::move(parsed_object);
    }

    /**
    @brief Replaces the stored object (strong exception guarantee); non-null @c std::shared_ptr<Prototype> values are cloned, null clears the slot.
    @exception std::invalid_argument if a non-null pointer fails to clone.
    */
    void set_object(Object object)
    {
        if constexpr (is_shared_ptr<Object>::value) {
            if (object) {
                CO cloned = CO::create(object);
                if (!cloned.object) {
                    throw std::invalid_argument(
                        "VariableFunction failed to clone \"object\".");
                }
                object_ = std::move(cloned);
            }
            else {
                object_ = CO::create(Object{});
            }
        }
        else {
            object_ = CO::create(object);
        }
    }

    const Object& object() const noexcept
    {
        return object_.object;
    }

    void init(std::shared_ptr<Repository> repos) override
    {
        BaseFunction::init(repos);
        with_controlled_function([&repos](const auto& controlled) {
            controlled->init(repos);
        });
    }

    Object generate() override
    {
        return object_.object;
    }

    bool record(const std::vector<std::any>& params,
                const std::string& = "") override
    {
        object_.object = std::any_cast<Object>(params.front());
        return true;
    }

    bool record(const std::vector<std::any>& params,
                std::shared_ptr<const Individual>,
                std::shared_ptr<const Individual>,
                const std::string& name = "") override
    {
        return record(params, name);
    }

    void for_each_controlled_function(
        const std::function<void(BaseFunction::BaseFunctionPtr)>& func) const override
    {
        BaseFunction::for_each_controlled_function(func);
        with_controlled_function(func);
    }

    unsigned int number_of_parameters() const override
    {
        return 1;
    }

private:

    using CO = ControlledObject<Object>;

    CO object_;

    template<typename Action>
    void with_controlled_function(Action&& action) const
    {
        if constexpr (is_shared_ptr<Object>::value) {
            if constexpr (std::is_convertible_v<typename Object::element_type*, BaseFunction*>) {
                if (object_.object) {
                    action(object_.object);
                }
            }
        }
    }

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<VariableFunction>(*this);
    }
};

using IntegerVariableFunction = VariableFunction<int>;
using RealVariableFunction = VariableFunction<double>;
using IntegerControlVariableFunction = VariableFunction<std::shared_ptr<IntegerFunction>>;
using RealControlVariableFunction = VariableFunction<std::shared_ptr<RealFunction>>;

}

#endif
