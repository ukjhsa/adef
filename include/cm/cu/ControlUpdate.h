#ifndef CONTROL_UPDATE_H
#define CONTROL_UPDATE_H

#include <memory>
#include "Prototype.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;
class BaseControlParameter;
class BaseFunction;

/**
@brief Lifecycle phase in which a ControlUpdate executes: before reproduction
parameter generation (PreReproduction) or after all select() calls for the
generation finish (PostSelection).
*/
enum class UpdatePhase
{
    PreReproduction,
    PostSelection
};

/**
@brief Pre-reproduction granularity: invariant across a generation (Generation)
or varying per individual / having per-individual RNG side effects (Individual).
*/
enum class UpdateScope
{
    Generation,
    Individual
};

/**
@brief Abstract strategy for feeding evolutionary state into a BaseFunction.

Pre-reproduction updates run in ControlMechanism::prepare_generation(),
prepare_individual(), and prepare(); post-selection updates run in
ControlMechanism::consolidate(). No extra JSON configuration keys.
*/
class ControlUpdate : public Prototype
{
public:

    virtual ~ControlUpdate() = default;

    std::shared_ptr<ControlUpdate> clone() const
    {
        return std::dynamic_pointer_cast<ControlUpdate>(clone_impl());
    }

    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override = 0;
/**
@brief Lifecycle phase for this update (defaults to UpdatePhase::PreReproduction).
*/
    virtual UpdatePhase update_phase() const
    {
        return UpdatePhase::PreReproduction;
    }
/**
@brief Pre-reproduction granularity scope (defaults to UpdateScope::Individual).
*/
    virtual UpdateScope update_scope() const
    {
        return UpdateScope::Individual;
    }

    virtual void update(std::shared_ptr<Repository> repos,
                        std::shared_ptr<BaseControlParameter> parameter,
                        std::shared_ptr<BaseFunction> function) const = 0;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override = 0;
};

}

#endif
