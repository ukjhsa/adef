#ifndef CONTROL_SELECTION_H
#define CONTROL_SELECTION_H

#include <memory>
#include "Prototype.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;
class BaseControlParameter;
class BaseFunction;

/**
@brief Abstract strategy invoked by ControlMechanism::select() to record
parent/offspring trial feedback into a BaseFunction.

No extra JSON configuration keys.
*/
class ControlSelection : public Prototype
{
public:

    virtual ~ControlSelection() = default;

    std::shared_ptr<ControlSelection> clone() const
    {
        return std::dynamic_pointer_cast<ControlSelection>(clone_impl());
    }

    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override = 0;
/**
@brief Evaluate parent/offspring trial feedback and record parameter updates
into @p function.
*/
    virtual void select(std::shared_ptr<Repository> repos,
                        std::shared_ptr<BaseControlParameter> parameter,
                        std::shared_ptr<BaseFunction> function) const = 0;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override = 0;
};

}

#endif
