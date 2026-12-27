#ifndef SDE_F_CONTROL_UPDATE_H
#define SDE_F_CONTROL_UPDATE_H

#include <memory>
#include <vector>
#include "ControlUpdate.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;

/**
@brief Samples @c number_of_parameters() distinct population indices without
replacement and records their control parameter values into the target
BaseFunction (PreReproduction, Individual scope). No extra JSON config keys.
*/
class SdeFControlUpdate : public ControlUpdate
{
public:

    using Object = double;

    std::shared_ptr<SdeFControlUpdate> clone() const
    {
        return std::dynamic_pointer_cast<SdeFControlUpdate>(clone_impl());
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
        return std::make_shared<SdeFControlUpdate>(*this);
    }
};

}

#endif
