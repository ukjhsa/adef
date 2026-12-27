#ifndef GENERATION_CONTROL_UPDATE_H
#define GENERATION_CONTROL_UPDATE_H

#include <memory>
#include "ControlUpdate.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;
class BaseControlParameter;
class BaseFunction;

/**
@brief Reads @c unsigned @c int @c "generation" from Parameters and records it
as @c int into the target BaseFunction under @c "generation" (PostSelection,
Generation scope; throws @c std::overflow_error if value exceeds @c int range).
No extra JSON config keys.
*/
class GenerationControlUpdate : public ControlUpdate
{
public:

    std::shared_ptr<GenerationControlUpdate> clone() const
    {
        return std::dynamic_pointer_cast<GenerationControlUpdate>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override;

    UpdatePhase update_phase() const override
    {
        return UpdatePhase::PostSelection;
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
        return std::make_shared<GenerationControlUpdate>(*this);
    }
};

}

#endif
