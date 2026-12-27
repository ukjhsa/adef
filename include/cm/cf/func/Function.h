#ifndef FUNCTION_H
#define FUNCTION_H

#include <cmath>
#include <limits>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <vector>
#include <string>
#include <any>
#include <algorithm>
#include "BaseFunction.h"
#include "cm/ControlledObject.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Individual;

/**
@brief Composite formula interface producing controlled objects of type @c Object.

Supports named child components via add_function(), get_function(), and
set_function_name(). Default record() overloads delegate to the child named @p name.
*/
template<typename T>
class Function : public BaseFunction
{
public:

    using Object = typename ControlledObject<T>::Object;
    using FunctionPtr = std::shared_ptr<Function<Object>>;
    using FunctionPtrList = std::vector<FunctionPtr>;

protected:

    using CO = ControlledObject<Object>;
    using COCF = ControlledObject<FunctionPtr>;

public:

    virtual ~Function() = default;

    std::shared_ptr<Function> clone() const
    {
        return std::dynamic_pointer_cast<Function>(clone_impl());
    }

    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override = 0;

    virtual Object generate() = 0;

    virtual bool record(const std::vector<std::any>& params,
                        const std::string& name = "") override
    {
        auto child = BaseFunction::get_function(name);
        if (child) {
            return child->record(params, name);
        }
        return false;
    }

    virtual bool record(const std::vector<std::any>& params,
                        std::shared_ptr<const Individual> parent,
                        std::shared_ptr<const Individual> offspring,
                        const std::string& name = "") override
    {
        auto child = BaseFunction::get_function(name);
        if (child) {
            return child->record(params, parent, offspring, name);
        }
        return false;
    }

    using BaseFunction::add_function;

    /// Clones @p function and appends it to the child list.
    void add_function(const Function<Object>& function)
    {
        BaseFunction::add_function(function.clone());
    }

    void add_function(FunctionPtr function)
    {
        BaseFunction::add_function(function);
    }

    /// Returns the first child named @p name cast to Function<Object>, or nullptr.
    FunctionPtr get_function(const std::string& name) const
    {
        auto child = BaseFunction::get_function(name);
        return std::dynamic_pointer_cast<Function<Object>>(child);
    }

protected:

    template<typename ChildObject = Object>
    static std::shared_ptr<Function<ChildObject>> clone_named_child(
        const std::shared_ptr<Function<ChildObject>>& child,
        const char* key,
        const char* owner)
    {
        if (!child) {
            throw std::invalid_argument(
                std::string(owner) + " requires a non-null \"" + key + "\" Function.");
        }
        auto cloned = child->clone();
        if (!cloned) {
            throw std::invalid_argument(
                std::string(owner) + " failed to clone \"" + key + "\" Function.");
        }
        cloned->set_function_name(key);
        return cloned;
    }

    template<typename ChildObject = Object>
    static std::shared_ptr<Function<ChildObject>> parse_required_child(
        const Configuration& config,
        const PrototypeManager& pm,
        const char* key,
        const char* owner)
    {
        auto child = parse_optional_child<ChildObject>(config, pm, key, owner);
        if (!child) {
            throw std::invalid_argument(
                std::string(owner) + " requires a \"" + key + "\" Function.");
        }
        return child;
    }

    template<typename ChildObject = Object>
    static std::shared_ptr<Function<ChildObject>> parse_optional_child(
        const Configuration& config,
        const PrototypeManager& pm,
        const char* key,
        const char* owner)
    {
        auto child_config = config.get_config(key);
        if (child_config.is_null()) {
            return nullptr;
        }
        auto child = parse_prototype<Function<ChildObject>>(child_config, pm, key, owner);
        child->set_function_name(key);
        return child;
    }

    template<typename ChildObject = Object>
    ChildObject prepare_and_generate_child(const char* key, const char* owner) const
    {
        auto child = std::dynamic_pointer_cast<Function<ChildObject>>(
            BaseFunction::get_function(key));
        if (!child) {
            throw std::logic_error(
                std::string(owner) + " is missing \"" + key + "\" Function.");
        }
        child->prepare();
        return child->generate();
    }

    static unsigned int parse_required_uint(
        const Configuration& config,
        const char* key,
        const char* owner)
    {
        static_assert(std::numeric_limits<unsigned int>::digits <=
                          std::numeric_limits<double>::digits,
                      "double must losslessly represent unsigned int range");
        auto value_config = config.get_config(key);
        if (!value_config.is_number_integer()) {
            throw std::invalid_argument(
                std::string(owner) + " requires a non-negative integer for \"" + key + "\".");
        }
        const double raw_value = value_config.get_double_value();
        if (!is_in_integer_range<unsigned int>(raw_value)) {
            throw std::invalid_argument(
                std::string(owner) + " integer value for \"" + key +
                "\" is out of unsigned int range.");
        }
        return value_config.get_uint_value();
    }

    static CO parse_controlled_object(const Configuration& value_config,
                                      const PrototypeManager& pm,
                                      const char* owner,
                                      const char* field_desc)
    {
        if constexpr (is_shared_ptr<Object>::value) {
            CO parsed;
            parsed.object = parse_prototype<typename Object::element_type>(
                value_config, pm, field_desc, owner);
            return parsed;
        }
        else if constexpr (std::is_same_v<Object, bool>) {
            if (!value_config.is_boolean()) {
                throw std::invalid_argument(
                    std::string(owner) + " requires a boolean value for " + field_desc + ".");
            }
            return CO::create(value_config, pm);
        }
        else if constexpr (std::is_integral_v<Object>) {
            if (!value_config.is_number_integer()) {
                throw std::invalid_argument(
                    std::string(owner) + " requires an integer value for " + field_desc + ".");
            }
            const double raw_value = value_config.get_double_value();
            if (!is_in_integer_range<Object>(raw_value)) {
                throw std::invalid_argument(
                    std::string(owner) + " integer value for " + field_desc +
                    " is out of representable range.");
            }
            return CO::create(value_config, pm);
        }
        else if constexpr (std::is_floating_point_v<Object>) {
            if (!value_config.is_number()) {
                throw std::invalid_argument(
                    std::string(owner) + " requires a numeric value for " + field_desc + ".");
            }
            return CO::create(value_config, pm);
        }
        else {
            return CO::create(value_config, pm);
        }
    }

    template<typename Expected>
    static std::shared_ptr<Expected> parse_prototype(
        const Configuration& config,
        const PrototypeManager& pm,
        const char* field,
        const char* owner)
    {
        const auto classname = extract_required_classname(config, field, owner);
        auto instance = instantiate_typed_prototype_before_setup<Expected>(
            pm, classname, field, owner);
        setup_typed_prototype(*instance, config, pm, field, owner);
        return instance;
    }

private:

    template<typename TargetInt>
    static bool is_in_integer_range(double raw_value) noexcept
    {
        return std::isfinite(raw_value) &&
               raw_value >= static_cast<double>(std::numeric_limits<TargetInt>::min()) &&
               raw_value <= static_cast<double>(std::numeric_limits<TargetInt>::max());
    }

    static std::string extract_required_classname(
        const Configuration& config,
        const char* field,
        const char* owner)
    {
        if (!config.is_object()) {
            throw std::invalid_argument(
                std::string(owner) + " requires an object for " + field + ".");
        }
        const auto name_config = config.get_config("classname");
        const auto classname =
            name_config.is_string() ? name_config.get_string_value() : std::string{};
        if (classname.empty()) {
            throw std::invalid_argument(
                std::string(owner) + " requires a non-empty classname for " + field + ".");
        }
        return classname;
    }

    template<typename Expected>
    static std::shared_ptr<Expected> instantiate_typed_prototype_before_setup(
        const PrototypeManager& pm,
        const std::string& classname,
        const char* field,
        const char* owner)
    {
        std::shared_ptr<Expected> instance;
        try {
            instance = pm.make_type<Expected>(classname);
        }
        catch (const std::logic_error& error) {
            throw std::invalid_argument(
                std::string(owner) + " invalid " + field + ": " + error.what());
        }
        if (!instance) {
            throw std::invalid_argument(
                std::string(owner) + " incompatible classname for " + field + ": " + classname);
        }
        return instance;
    }

    template<typename Expected>
    static void setup_typed_prototype(
        Expected& instance,
        const Configuration& config,
        const PrototypeManager& pm,
        const char* field,
        const char* owner)
    {
        try {
            instance.setup(config, pm);
        }
        catch (const std::domain_error& error) {
            throw std::invalid_argument(
                std::string(owner) + " invalid " + field + ": " + error.what());
        }
    }

    virtual std::shared_ptr<Prototype> clone_impl() const override = 0;
};

using IntegerFunction = Function<int>;
using RealFunction = Function<double>;
using IntegerControlFunction = Function<std::shared_ptr<IntegerFunction>>;
using RealControlFunction = Function<std::shared_ptr<RealFunction>>;

}

#endif
