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
@brief SDE F control mechanism with fractional default repair and synchronous parent-generation snapshots.

Defaults @c "repair_policy" to ParameterRepairPolicy::fractional() when omitted
in JSON or @c std::nullopt in Config. Pre-reproduction ControlUpdates read from
a frozen parent-generation snapshot of ControlParameter so same-generation F
writes do not leak to subsequent individuals.

@par Parameters requirement
Reads @c "target_index" (@c std::size_t) from Repository::parameters() in
generate(), select(), prepare(), and prepare_individual().
*/
class SdeFControlMechanism : public ControlMechanism<double>
{
public:

    using T = double;
    using Object = typename ControlMechanism<T>::Object;
    using Config = ControlMechanism<double>::Config;

    SdeFControlMechanism();

    /**
    @brief Resolves @c std::nullopt @c config.repair_policy to ParameterRepairPolicy::fractional().
    @exception std::invalid_argument if any required component or update entry is
               null, the resolved repair policy is incompatible with @c range, or
               a constant initial value lies outside @c range.
    */
    explicit SdeFControlMechanism(Config config);
    SdeFControlMechanism(const SdeFControlMechanism& rhs);

    std::shared_ptr<SdeFControlMechanism> clone() const
    {
        return std::dynamic_pointer_cast<SdeFControlMechanism>(clone_impl());
    }

    void init(std::shared_ptr<Repository> repos) override;

    void prepare(std::shared_ptr<Repository> repos) override;

    void prepare_generation(std::shared_ptr<Repository> repos) override;

    void prepare_individual(std::shared_ptr<Repository> repos) override;

protected:

    ParameterRepairPolicy default_repair_policy() const noexcept override;

    void on_parameter_changed() override;

    std::shared_ptr<BaseControlParameter> resolve_update_parameter() const override;

private:

    bool needs_snapshot_refresh_for(std::size_t target_index) const;
    void refresh_parent_parameter_snapshot();

    std::shared_ptr<ControlParameter<Object>> parent_parameter_snapshot_;
    std::unordered_set<std::size_t> snapshot_prepared_indices_;

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<SdeFControlMechanism>(*this);
    }
};

}

#endif
