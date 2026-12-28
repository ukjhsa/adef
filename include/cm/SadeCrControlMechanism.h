#ifndef SADE_CR_CONTROL_MECHANISM_H
#define SADE_CR_CONTROL_MECHANISM_H

#include <memory>
#include "ControlMechanism.h"

namespace adef {

class BaseFunction;
class Repository;

/**
@brief SaDE Cr control mechanism that routes select() and ControlUpdates to the @c "mean" sub-function.

@par Parameters requirement
Reads @c "target_index" (@c std::size_t) from Repository::parameters() in
generate(), select(), prepare(), and prepare_individual().
*/
class SadeCrControlMechanism : public ControlMechanism<double>
{
public:

    using T = double;
    using Object = typename ControlMechanism<T>::Object;
    using Config = ControlMechanism<double>::Config;

    SadeCrControlMechanism() = default;

    /**
    @exception std::invalid_argument if any required component or update entry is
               null, @c repair_policy is incompatible with @c range, or a constant
               initial value lies outside @c range.
    */
    explicit SadeCrControlMechanism(Config config);
    SadeCrControlMechanism(const SadeCrControlMechanism& rhs) = default;

    std::shared_ptr<SadeCrControlMechanism> clone() const
    {
        return std::dynamic_pointer_cast<SadeCrControlMechanism>(clone_impl());
    }

    void select(std::shared_ptr<Repository> repos) override;

protected:

    std::shared_ptr<BaseFunction> resolve_update_target(
        std::shared_ptr<BaseFunction> root) const override;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<SadeCrControlMechanism>(*this);
    }
};

}

#endif
