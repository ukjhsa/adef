#ifndef BASE_CONTROL_PARAMETER_H
#define BASE_CONTROL_PARAMETER_H

#include <memory>
#include "Prototype.h"

namespace adef {

class Repository;

class BaseControlParameter : public Prototype
{
public:

    virtual ~BaseControlParameter() = default;

    std::shared_ptr<BaseControlParameter> clone() const
    {
        return std::dynamic_pointer_cast<BaseControlParameter>(clone_impl());
    }

    /// Defaults to a no-op; ControlMechanism owns initial_value validation and Function execution.
    virtual void init(std::shared_ptr<Repository>) {}

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override = 0;
};

}

#endif
