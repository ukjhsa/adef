#ifndef SDE_F_CONTROL_MECHANISM_H
#define SDE_F_CONTROL_MECHANISM_H

#include <cstddef>
#include <memory>
#include <unordered_set>
#include "ControlMechanism.h"
#include "ParameterRepairPolicy.h"
#include "cp/ControlParameter.h"

namespace adef {

class Repository;

/**
@brief SdeFControlMechanism adjusts the object according to
the procedure of the F value in the SDE algorithm.

The difference between this and ControlMechanism:
- Default out-of-range repair policy is @c "fractional"
  (@c std::abs(x - std::trunc(x))) when @c "repair_policy" is omitted in JSON,
  applied uniformly across initialization and generate() without overriding
  generate(). Explicit @c "repair_policy" settings in JSON override this default.
- update_generation() / update_individual() / update(): expose a synchronous
  parent-generation snapshot of ControlParameter to ControlUpdate so same-generation
  F writes never affect subsequent individuals in the same generation.

@par Requirement
Take out parameters from Parameters:
- type @c std::size_t and name "target_index" in
generate(), select(), and update().
.

@par The configuration
Inherits all configurations from ControlMechanism, with @c "repair_policy"
defaulting to @c "fractional".@n
See setup() for the details.
*/
class SdeFControlMechanism : public ControlMechanism<double>
{
public:

    using T = double;
/// The type of the object.
    using Object = typename ControlMechanism<T>::Object;

    SdeFControlMechanism();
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

    void update(std::shared_ptr<Repository> repos) override;

    void update_generation(std::shared_ptr<Repository> repos) override;

    void update_individual(std::shared_ptr<Repository> repos) override;

protected:

    ParameterRepairPolicy default_repair_policy() const noexcept override;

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
