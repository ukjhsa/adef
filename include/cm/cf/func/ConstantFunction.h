#ifndef CONSTANT_FUNCTION_H
#define CONSTANT_FUNCTION_H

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
@brief Function that always generates a fixed constant object.

JSON keys:
- `"object"` (required): scalar value or Prototype object matching @c Object.
*/
template<typename T>
class ConstantFunction : public Function<T>
{
public:

    using Object = typename Function<T>::Object;

    ConstantFunction() = default;

    /**
    @brief Initializes with @p object; @c std::shared_ptr<Prototype> values must be non-null and are cloned.
    @exception std::invalid_argument if @p object is a null pointer or fails to clone.
    */
    explicit ConstantFunction(Object object)
    {
        set_object(std::move(object));
    }
    ConstantFunction(const ConstantFunction& rhs) = default;

    std::shared_ptr<ConstantFunction> clone() const
    {
        return std::dynamic_pointer_cast<ConstantFunction>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        auto parsed_object = Function<T>::parse_controlled_object(
            config.get_config("object"), pm, "ConstantFunction", "\"object\"");
        object_ = std::move(parsed_object);
    }

    /**
    @brief Replaces the constant object (strong exception guarantee); @c std::shared_ptr<Prototype> values are cloned.
    @exception std::invalid_argument if @p object is a null pointer or fails to clone.
    */
    void set_object(Object object)
    {
        if constexpr (is_shared_ptr<Object>::value) {
            if (!object) {
                throw std::invalid_argument(
                    "ConstantFunction requires a non-null \"object\".");
            }
            CO cloned = CO::create(object);
            if (!cloned.object) {
                throw std::invalid_argument(
                    "ConstantFunction failed to clone \"object\".");
            }
            object_ = std::move(cloned);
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

    bool record(const std::vector<std::any>&,
                const std::string& = "") override
    {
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
        return 0;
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
        return std::make_shared<ConstantFunction>(*this);
    }
};

using IntegerConstantFunction = ConstantFunction<int>;
using RealConstantFunction = ConstantFunction<double>;
using IntegerControlConstantFunction = ConstantFunction<std::shared_ptr<IntegerFunction>>;
using RealControlConstantFunction = ConstantFunction<std::shared_ptr<RealFunction>>;

}

#endif
