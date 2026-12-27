#include <cstddef>
#include <memory>
#include <utility>
#include <vector>
#include "cm/SdeFControlMechanism.h"
#include "cm/cp/ControlParameter.h"
#include "cm/cp/SingleControlParameter.h"
#include "Repository.h"
#include "Parameters.h"

namespace adef {

namespace {

class SnapshotControlParameter : public ControlParameter<double>
{
public:
    void capture(const ControlParameter<double>& source)
    {
        ignore_index_ =
            (dynamic_cast<const SingleControlParameter<double>*>(&source) != nullptr);
        const auto count = source.number_of_objects();
        objects_.resize(count);
        for (std::size_t idx = 0; idx < count; ++idx) {
            objects_[idx] = source.load(idx);
        }
    }

    void setup(const Configuration& /*config*/, const PrototypeManager& /*pm*/) override
    {
    }

    void save(const Object& object, std::size_t index) override
    {
        if (ignore_index_) {
            objects_.at(0) = object;
        }
        else {
            objects_.at(index) = object;
        }
    }

    Object load(std::size_t index) const override
    {
        return ignore_index_ ? objects_.at(0) : objects_.at(index);
    }

    std::size_t number_of_objects() const override
    {
        return objects_.size();
    }

    bool is_already_generated(std::size_t /*index*/) const override
    {
        return false;
    }

    void reset_already_generated(std::size_t /*index*/) override
    {
    }

private:
    std::vector<Object> objects_;
    bool ignore_index_ = false;

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<SnapshotControlParameter>(*this);
    }
};

} // namespace

SdeFControlMechanism::SdeFControlMechanism()
{
    repair_policy_ = ParameterRepairPolicy::fractional();
}

SdeFControlMechanism::SdeFControlMechanism(Config config) :
    ControlMechanism<double>(std::move(config), ParameterRepairPolicy::fractional())
{
}

SdeFControlMechanism::SdeFControlMechanism(const SdeFControlMechanism& rhs) :
    ControlMechanism<double>(rhs),
    parent_parameter_snapshot_(rhs.parent_parameter_snapshot_
        ? rhs.parent_parameter_snapshot_->clone()
        : nullptr),
    snapshot_prepared_indices_(rhs.snapshot_prepared_indices_)
{
}

void SdeFControlMechanism::init(std::shared_ptr<Repository> repos)
{
    ControlMechanism<double>::init(repos);
    refresh_parent_parameter_snapshot();
}

ParameterRepairPolicy SdeFControlMechanism::default_repair_policy() const noexcept
{
    return ParameterRepairPolicy::fractional();
}

void SdeFControlMechanism::on_parameter_changed()
{
    parent_parameter_snapshot_.reset();
    snapshot_prepared_indices_.clear();
}

void SdeFControlMechanism::prepare(std::shared_ptr<Repository> repos)
{
    std::size_t index = 0;
    const bool track_index = static_cast<bool>(parameter_);
    if (track_index) {
        index = repos->parameters()->take_out<std::size_t>("target_index");
        if (!parent_parameter_snapshot_ ||
            snapshot_prepared_indices_.find(index) != snapshot_prepared_indices_.end()) {
            refresh_parent_parameter_snapshot();
        }
    }
    ControlMechanism<double>::prepare(repos);
    if (track_index) {
        snapshot_prepared_indices_.insert(index);
    }
}

void SdeFControlMechanism::prepare_generation(std::shared_ptr<Repository> repos)
{
    refresh_parent_parameter_snapshot();
    ControlMechanism<double>::prepare_generation(repos);
}

void SdeFControlMechanism::prepare_individual(std::shared_ptr<Repository> repos)
{
    if (!parent_parameter_snapshot_ && parameter_) {
        refresh_parent_parameter_snapshot();
    }
    ControlMechanism<double>::prepare_individual(repos);
}

std::shared_ptr<BaseControlParameter> SdeFControlMechanism::resolve_update_parameter() const
{
    return parent_parameter_snapshot_ ? parent_parameter_snapshot_ : parameter_;
}

void SdeFControlMechanism::refresh_parent_parameter_snapshot()
{
    if (!parameter_) {
        parent_parameter_snapshot_.reset();
        snapshot_prepared_indices_.clear();
        return;
    }

    auto snapshot =
        std::dynamic_pointer_cast<SnapshotControlParameter>(parent_parameter_snapshot_);
    if (!snapshot) {
        snapshot = std::make_shared<SnapshotControlParameter>();
        parent_parameter_snapshot_ = snapshot;
    }
    snapshot->capture(*parameter_);
    snapshot_prepared_indices_.clear();
}

}
