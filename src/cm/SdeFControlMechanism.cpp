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

constexpr const char* kTargetIndexParameterKey = "target_index";

class SnapshotControlParameter : public ControlParameter<double>
{
public:
    void capture(const ControlParameter<double>& source)
    {
        is_single_slot_ =
            (dynamic_cast<const SingleControlParameter<double>*>(&source) != nullptr);
        const auto object_count = source.number_of_objects();
        objects_.resize(object_count);
        for (std::size_t idx = 0; idx < object_count; ++idx) {
            objects_[idx] = source.load(idx);
        }
    }

    void setup(const Configuration&, const PrototypeManager&) override
    {
    }

    void save(const Object& object, std::size_t index) override
    {
        objects_.at(resolve_slot_index(index)) = object;
    }

    Object load(std::size_t index) const override
    {
        return objects_.at(resolve_slot_index(index));
    }

    std::size_t number_of_objects() const override
    {
        return objects_.size();
    }

    bool is_already_generated(std::size_t) const override
    {
        return false;
    }

    void reset_already_generated(std::size_t) override
    {
    }

private:
    std::size_t resolve_slot_index(std::size_t index) const noexcept
    {
        return is_single_slot_ ? 0 : index;
    }

    std::vector<Object> objects_;
    bool is_single_slot_ = false;

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<SnapshotControlParameter>(*this);
    }
};

}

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
    std::size_t target_index = 0;
    const bool should_track_index = static_cast<bool>(parameter_);
    if (should_track_index) {
        target_index =
            repos->parameters()->take_out<std::size_t>(kTargetIndexParameterKey);
        if (needs_snapshot_refresh_for(target_index)) {
            refresh_parent_parameter_snapshot();
        }
    }
    ControlMechanism<double>::prepare(repos);
    if (should_track_index) {
        snapshot_prepared_indices_.insert(target_index);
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

bool SdeFControlMechanism::needs_snapshot_refresh_for(std::size_t target_index) const
{
    return !parent_parameter_snapshot_ ||
           snapshot_prepared_indices_.find(target_index) != snapshot_prepared_indices_.end();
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
