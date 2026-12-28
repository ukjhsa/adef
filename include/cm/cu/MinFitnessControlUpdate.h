#ifndef MIN_FITNESS_CONTROL_UPDATE_H
#define MIN_FITNESS_CONTROL_UPDATE_H

#include <memory>
#include "ControlUpdate.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;
class BaseControlParameter;
class BaseFunction;

/**
@brief Records the current population's minimum fitness into the target
BaseFunction under @c "min" (PreReproduction, Generation scope). No extra JSON
config keys.
*/
class MinFitnessControlUpdate : public ControlUpdate
{
public:

    std::shared_ptr<MinFitnessControlUpdate> clone() const
    {
        return std::dynamic_pointer_cast<MinFitnessControlUpdate>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override;

    UpdatePhase update_phase() const override
    {
        return UpdatePhase::PreReproduction;
    }

    UpdateScope update_scope() const override
    {
        return UpdateScope::Generation;
    }

    void update(std::shared_ptr<Repository> repos,
                std::shared_ptr<BaseControlParameter> parameter,
                std::shared_ptr<BaseFunction> function) const override;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<MinFitnessControlUpdate>(*this);
    }
};

}

#endif
