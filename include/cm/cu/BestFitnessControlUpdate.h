#ifndef BEST_FITNESS_CONTROL_UPDATE_H
#define BEST_FITNESS_CONTROL_UPDATE_H

#include <memory>
#include "ControlUpdate.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;
class BaseControlParameter;
class BaseFunction;

/**
@brief Records the current population's best fitness per Problem::problem_type()
(minimum for MIN, maximum for MAX; defaults to MIN when Repository::problem()
is null) into the target BaseFunction under @c "best" (PreReproduction,
Generation scope). No extra JSON config keys.
*/
class BestFitnessControlUpdate : public ControlUpdate
{
public:

    std::shared_ptr<BestFitnessControlUpdate> clone() const
    {
        return std::dynamic_pointer_cast<BestFitnessControlUpdate>(clone_impl());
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
        return std::make_shared<BestFitnessControlUpdate>(*this);
    }
};

}

#endif
