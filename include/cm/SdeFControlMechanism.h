#ifndef SDE_F_CONTROL_MECHANISM_H
#define SDE_F_CONTROL_MECHANISM_H

#include <memory>
#include <cstddef>
#include <cmath>
#include <unordered_set>
#include "ControlMechanism.h"
#include "cp/ControlParameter.h"
#include "cf/ControlFunction.h"
#include "cr/ControlRange.h"
#include "Repository.h"
#include "Parameters.h"
#include "cf/func/Function.h"

namespace adef {

class Repository;

/**
@brief SdeFControlMechanism adjusts the object according to
the procedure of the F value in the SDE algorithm.

The difference between this and ControlMechanism:
- generate(): if the object is invalid, then truncate the constant part.
- update_generation() / update_individual() / update(): expose a synchronous
  parent-generation snapshot of ControlParameter to ControlUpdate so same-generation
  F writes never affect subsequent individuals in the same generation.

@par Requirement
Take out parameters from Parameters:
- type @c std::size_t and name "target_index" in
generate(), select(), and update().
.

@par The configuration
SdeFControlMechanism has no extra configurations.@n
See setup() for the details.
*/
class SdeFControlMechanism : public ControlMechanism<double>
{
public:

    using T = double;
/// The type of the object.
    using Object = typename ControlMechanism<T>::Object;

    SdeFControlMechanism() = default;
    SdeFControlMechanism(const SdeFControlMechanism& rhs);

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<SdeFControlMechanism> clone() const
    {
        return std::dynamic_pointer_cast<SdeFControlMechanism>(clone_impl());
    }

    void init(std::shared_ptr<Repository> repos) override;

    Object generate(std::shared_ptr<Repository> repos) override;

    void update(std::shared_ptr<Repository> repos) override;

    void update_generation(std::shared_ptr<Repository> repos) override;

    void update_individual(std::shared_ptr<Repository> repos) override;

protected:

    std::shared_ptr<BaseControlParameter> resolve_update_parameter() const override;

private:

    void refresh_parent_parameter_snapshot();

/// Synchronous parent-generation F snapshot read by ControlUpdate.
    std::shared_ptr<ControlParameter<Object>> parent_parameter_snapshot_;
/// Tracks indices updated in the current legacy update() pass to detect generation rollover.
    std::unordered_set<std::size_t> snapshot_updated_indices_;

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<SdeFControlMechanism>(*this);
    }
};

}

#endif // SDE_F_CONTROL_MECHANISM_H
