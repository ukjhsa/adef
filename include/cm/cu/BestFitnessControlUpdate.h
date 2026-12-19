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
@brief BestFitnessControlUpdate updates internal states by
the best fitness value of the current population according to
Problem::problem_type() (minimum for MIN, maximum for MAX; defaults to
MIN when Repository::problem() is null).

@par Requirement
record parameters into Function:
- name "best"
.

@par The configuration
BestFitnessControlUpdate has no extra configurations.@n
See setup() for the details.
*/
class BestFitnessControlUpdate : public ControlUpdate
{
public:

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<BestFitnessControlUpdate> clone() const
    {
        return std::dynamic_pointer_cast<BestFitnessControlUpdate>(clone_impl());
    }
/**
@brief Set up the internal states.

If @em SomeThing is BestFitnessControlUpdate,@n
its configuration should be
- JSON configuration
@code
"SomeThing": {
    "classname" : "BestFitnessControlUpdate"
}
@endcode
.
*/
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

#endif // BEST_FITNESS_CONTROL_UPDATE_H
