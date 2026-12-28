#ifndef CURRENT_FITNESS_CONTROL_UPDATE_H
#define CURRENT_FITNESS_CONTROL_UPDATE_H

#include <memory>
#include "ControlUpdate.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;
class BaseControlParameter;
class BaseFunction;

/**
@brief Reads @c std::size_t @c "target_index" from Parameters and records that
individual's fitness into the target BaseFunction under @c "current"
(PreReproduction, Individual scope). No extra JSON config keys.
*/
class CurrentFitnessControlUpdate : public ControlUpdate
{
public:

    std::shared_ptr<CurrentFitnessControlUpdate> clone() const
    {
        return std::dynamic_pointer_cast<CurrentFitnessControlUpdate>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override;

    UpdatePhase update_phase() const override
    {
        return UpdatePhase::PreReproduction;
    }

    UpdateScope update_scope() const override
    {
        return UpdateScope::Individual;
    }

    void update(std::shared_ptr<Repository> repos,
                std::shared_ptr<BaseControlParameter> parameter,
                std::shared_ptr<BaseFunction> function) const override;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<CurrentFitnessControlUpdate>(*this);
    }
};

}

#endif
