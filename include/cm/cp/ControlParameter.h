#ifndef CONTROL_PARAMETER_H
#define CONTROL_PARAMETER_H

#include <cstddef>
#include <memory>
#include <optional>
#include "BaseControlParameter.h"
#include "cm/ControlledObject.h"

namespace adef {

class Configuration;
class PrototypeManager;
template<typename T> class Function;

/**
@brief Abstract storage interface for generated control objects and per-slot already-generated state.
*/
template<typename T>
class ControlParameter : public BaseControlParameter
{
public:

    using Object = typename ControlledObject<T>::Object;

    virtual ~ControlParameter() = default;

    std::shared_ptr<ControlParameter> clone() const
    {
        return std::dynamic_pointer_cast<ControlParameter>(clone_impl());
    }

    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override = 0;

    using BaseControlParameter::init;

    /// Returns the configured constant initial_value, or @c std::nullopt if omitted, Function-based, or unsupported.
    virtual std::optional<Object> constant_initial_value() const
    {
        return std::nullopt;
    }

    /// Returns the configured Function-based initial_value (executed by ControlMechanism::init()), or @c nullptr.
    virtual std::shared_ptr<Function<Object>> initial_value_function() const
    {
        return nullptr;
    }

    /// Stores an initial object at @p index without marking it as generated (defaults to save() + reset_already_generated()).
    virtual void set_initial_object(const Object& object, std::size_t index)
    {
        save(object, index);
        reset_already_generated(index);
    }

    virtual void save(const Object& object, std::size_t index) = 0;

    virtual Object load(std::size_t index) const = 0;

    virtual std::size_t number_of_objects() const = 0;

    virtual bool is_already_generated(std::size_t index) const = 0;

    virtual void reset_already_generated(std::size_t index) = 0;

    virtual void reset_all_already_generated()
    {
        const auto object_count = number_of_objects();
        for (std::size_t idx = 0; idx < object_count; ++idx) {
            reset_already_generated(idx);
        }
    }

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override = 0;
};

}

#endif
