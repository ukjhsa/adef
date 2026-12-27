#ifndef INDIRECT_CONTROL_MECHANISM_H
#define INDIRECT_CONTROL_MECHANISM_H

#include <cstddef>
#include <optional>
#include <stdexcept>
#include <unordered_set>
#include <utility>
#include <vector>
#include "ControlMechanism.h"
#include "cp/ControlParameter.h"
#include "cr/ControlRange.h"
#include "cs/ControlSelection.h"
#include "cu/ControlUpdate.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "Parameters.h"
#include "cf/func/Function.h"

namespace adef {

/**
@brief ControlMechanism whose generating Function<Object> is produced by an inner ControlMechanism.

Does not own a ControlFunction (set_function() is deleted). Coordinates
prepare_generation() / prepare_individual() / prepare(), select(), and
consolidate() across both the inner mechanism and the selected leaf functions.

@par Parameters requirement
Reads @c "target_index" (@c std::size_t) from Repository::parameters() in
generate(), select(), prepare(), and prepare_individual().

@par JSON configuration
- @c "ControlRange": ControlRange<Object> object.
- @c "ControlParameter": ControlParameter<Object> object.
- @c "ControlSelection": ControlSelection object.
- @c "ControlUpdate": array of ControlUpdate objects.
- @c "ControlMechanism": inner ControlMechanism<std::shared_ptr<Function<Object>>> object.
- @c "repair_policy" (optional): @c "resample" (default), @c "clamp",
  @c "fractional", @c "reflect", or @c {"lower": "resample"|"clamp", "upper": "resample"|"clamp"}.
*/
template<typename T>
class IndirectControlMechanism : public ControlMechanism<T>
{
public:

    using Object = typename ControlMechanism<T>::Object;
    using CRPtr = typename ControlMechanism<T>::CRPtr;
    using CPPtr = typename ControlMechanism<T>::CPPtr;
    using CSPtr = typename ControlMechanism<T>::CSPtr;
    using CUPtr = typename ControlMechanism<T>::CUPtr;
    using InnerCMPtr = std::shared_ptr<ControlMechanism<std::shared_ptr<Function<Object>>>>;

    /**
    @brief Direct-construction configuration; shared pointers are stored without cloning.

    @c updates defaults to empty; @c repair_policy defaults to @c std::nullopt
    (resolved to ParameterRepairPolicy::resample()).
    */
    struct Config
    {
        CRPtr range;
        CPPtr parameter;
        CSPtr selection;
        std::vector<CUPtr> updates;
        InnerCMPtr inner_mechanism;
        std::optional<ParameterRepairPolicy> repair_policy;
    };

    IndirectControlMechanism() = default;

    /**
    @exception std::invalid_argument if any required component or update entry is
               null, @c repair_policy is incompatible with @c range, or a constant
               initial value on @c parameter lies outside @c range.
    */
    explicit IndirectControlMechanism(Config config)
    {
        validate_config(config);

        const ParameterRepairPolicy resolved_policy =
            config.repair_policy.value_or(ParameterRepairPolicy::resample());
        validate_repair_policy(resolved_policy, *config.range);
        this->validate_initial_value(*config.parameter, *config.range);

        range_ = std::move(config.range);
        parameter_ = std::move(config.parameter);
        selection_ = std::move(config.selection);
        updates_ = std::move(config.updates);
        inner_mechanism_ = std::move(config.inner_mechanism);
        this->repair_policy_ = resolved_policy;
    }
    IndirectControlMechanism(const IndirectControlMechanism& rhs) :
        ControlMechanism<T>(rhs),
        inner_mechanism_(rhs.inner_mechanism_ ? rhs.inner_mechanism_->clone() : nullptr)
    {
    }

    void set_function(typename ControlMechanism<T>::CFPtr) = delete;

    std::shared_ptr<IndirectControlMechanism> clone() const
    {
        return std::dynamic_pointer_cast<IndirectControlMechanism>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        auto parsed_range = parse_required_component<ControlRange<Object>>(
            "ControlRange", config, pm,
            "IndirectControlMechanism requires a compatible ControlRange.");
        auto parsed_parameter = parse_required_component<ControlParameter<Object>>(
            "ControlParameter", config, pm,
            "IndirectControlMechanism requires a compatible ControlParameter.");
        const auto parsed_policy = parse_repair_policy(
            config, this->default_repair_policy());
        validate_repair_policy(parsed_policy, *parsed_range);
        this->validate_initial_value(*parsed_parameter, *parsed_range);

        auto parsed_selection = parse_required_component<ControlSelection>(
            "ControlSelection", config, pm,
            "IndirectControlMechanism requires a compatible ControlSelection.");
        auto parsed_updates = parse_updates(config, pm);
        auto parsed_inner = parse_required_component<typename InnerCMPtr::element_type>(
            "ControlMechanism", config, pm,
            "IndirectControlMechanism requires a compatible inner ControlMechanism.");

        range_ = std::move(parsed_range);
        parameter_ = std::move(parsed_parameter);
        this->repair_policy_ = parsed_policy;
        selection_ = std::move(parsed_selection);
        updates_ = std::move(parsed_updates);
        inner_mechanism_ = std::move(parsed_inner);
        this->on_parameter_changed();
    }

    /**
    @brief Stores @p inner_mechanism directly without cloning, preserving prior state on failure.
    @exception std::invalid_argument if @p inner_mechanism is null.
    */
    void set_inner_mechanism(InnerCMPtr inner_mechanism)
    {
        if (!inner_mechanism) {
            throw std::invalid_argument(
                "IndirectControlMechanism requires a non-null inner ControlMechanism.");
        }
        inner_mechanism_ = std::move(inner_mechanism);
    }

    InnerCMPtr inner_mechanism() const noexcept
    {
        return inner_mechanism_;
    }

    void init(std::shared_ptr<Repository> repos) override
    {
        this->init_parameter(repos);
        if (inner_mechanism_) { inner_mechanism_->init(repos); }
    }

    Object generate(std::shared_ptr<Repository> repos) override
    {
        if (!parameter_) {
            throw std::logic_error(
                "IndirectControlMechanism has no ControlParameter configured.");
        }
        const auto target_index = take_target_index(repos);

        if (parameter_->is_already_generated(target_index)) {
            return parameter_->load(target_index);
        }
        if (!inner_mechanism_) {
            throw std::logic_error(
                "IndirectControlMechanism has no inner ControlMechanism configured.");
        }
        auto leaf_function = inner_mechanism_->generate(repos);
        if (!leaf_function) {
            throw std::runtime_error(
                "IndirectControlMechanism inner ControlMechanism returned null Function.");
        }
        auto generated_object = this->generate_valid_object(*leaf_function);
        parameter_->save(generated_object, target_index);
        return generated_object;
    }

    void select(std::shared_ptr<Repository> repos) override
    {
        if (!selection_ || !parameter_ || !inner_mechanism_) {
            throw std::logic_error(
                "IndirectControlMechanism is missing required components for select().");
        }
        selection_->select(repos, parameter_, inner_mechanism_->generate(repos));

        inner_mechanism_->select(repos);
    }

    void prepare(std::shared_ptr<Repository> repos) override
    {
        if (!inner_mechanism_) {
            return;
        }
        inner_mechanism_->prepare(repos);

        const auto target_index = take_target_index(repos);
        this->prepare_function(repos, inner_mechanism_->generate(repos));
        if (parameter_) {
            parameter_->reset_already_generated(target_index);
        }
    }

    void prepare_generation(std::shared_ptr<Repository> repos) override
    {
        if (inner_mechanism_) {
            inner_mechanism_->prepare_generation(repos);
        }
        if (parameter_ && !this->has_pre_reproduction_individual_updates()) {
            parameter_->reset_all_already_generated();
        }
    }

    void prepare_individual(std::shared_ptr<Repository> repos) override
    {
        if (!inner_mechanism_) {
            return;
        }

        const auto target_index = take_target_index(repos);
        const bool outer_has_individual = this->has_pre_reproduction_individual_updates();
        if (!outer_has_individual && parameter_ && parameter_->is_already_generated(target_index)) {
            return;
        }

        inner_mechanism_->prepare_individual(repos);

        this->prepare_function(repos, inner_mechanism_->generate(repos));
        if (outer_has_individual && parameter_) {
            parameter_->reset_already_generated(target_index);
        }
    }

    void consolidate(std::shared_ptr<Repository> repos) override
    {
        if (!inner_mechanism_) {
            return;
        }

        const auto unique_leaves = collect_unique_leaf_functions();
        const bool has_post = this->has_post_selection_updates();
        auto update_param = has_post ? this->resolve_consolidate_parameter() : nullptr;
        for (const auto& leaf : unique_leaves) {
            this->consolidate_function(repos, leaf, has_post, update_param);
        }

        inner_mechanism_->consolidate(repos);
    }

protected:

    bool supports_control_function() const noexcept override
    {
        return false;
    }

private:

    static constexpr const char* kTargetIndexKey = "target_index";
    static constexpr std::size_t kHashSetPromotionThreshold = 16;

    static std::size_t take_target_index(const std::shared_ptr<Repository>& repos)
    {
        return repos->parameters()->take_out<std::size_t>(kTargetIndexKey);
    }

    template<typename Component>
    static std::shared_ptr<Component> parse_required_component(
        const char* key,
        const Configuration& config,
        const PrototypeManager& pm,
        const char* error_message)
    {
        auto component = make_and_setup_type<Component>(key, config, pm);
        if (!component) {
            throw std::invalid_argument(error_message);
        }
        return component;
    }

    static std::vector<CUPtr> parse_updates(const Configuration& config,
                                            const PrototypeManager& pm)
    {
        auto updates_config = config.get_config("ControlUpdate");
        const auto updates_count = updates_config.get_array_size();
        std::vector<CUPtr> parsed_updates;
        parsed_updates.reserve(updates_count);
        for (unsigned int idx = 0; idx < updates_count; ++idx) {
            auto update_config = updates_config.get_config(idx);
            auto update = make_and_setup_type<ControlUpdate>(update_config, pm);
            if (!update) {
                throw std::invalid_argument(
                    "IndirectControlMechanism requires compatible ControlUpdate entries.");
            }
            parsed_updates.push_back(std::move(update));
        }
        return parsed_updates;
    }

    static void validate_config(const Config& config)
    {
        if (!config.range) {
            throw std::invalid_argument(
                "IndirectControlMechanism requires a non-null ControlRange.");
        }
        if (!config.parameter) {
            throw std::invalid_argument(
                "IndirectControlMechanism requires a non-null ControlParameter.");
        }
        if (!config.selection) {
            throw std::invalid_argument(
                "IndirectControlMechanism requires a non-null ControlSelection.");
        }
        if (!config.inner_mechanism) {
            throw std::invalid_argument(
                "IndirectControlMechanism requires a non-null inner ControlMechanism.");
        }
        for (const auto& update : config.updates) {
            if (!update) {
                throw std::invalid_argument(
                    "IndirectControlMechanism does not allow null ControlUpdate entries.");
            }
        }
    }

    template<typename Leaf>
    static void append_unique_leaf(
        const std::shared_ptr<Leaf>& leaf,
        std::vector<std::shared_ptr<BaseFunction>>& unique_leaves,
        std::unordered_set<const BaseFunction*>& seen_leaves)
    {
        if (!leaf) {
            return;
        }
        const BaseFunction* raw_leaf = leaf.get();
        if (!seen_leaves.empty()) {
            if (!seen_leaves.insert(raw_leaf).second) {
                return;
            }
        }
        else {
            for (const auto& existing : unique_leaves) {
                if (existing.get() == raw_leaf) {
                    return;
                }
            }
            if (unique_leaves.size() >= kHashSetPromotionThreshold) {
                seen_leaves.reserve(unique_leaves.size() * 2);
                for (const auto& existing : unique_leaves) {
                    seen_leaves.insert(existing.get());
                }
                seen_leaves.insert(raw_leaf);
            }
        }
        unique_leaves.push_back(leaf);
    }

    std::vector<std::shared_ptr<BaseFunction>> collect_unique_leaf_functions() const
    {
        std::vector<std::shared_ptr<BaseFunction>> unique_leaves;
        std::unordered_set<const BaseFunction*> seen_leaves;

        inner_mechanism_->for_each_controlled_function(
            [&](std::shared_ptr<BaseFunction> leaf) {
                append_unique_leaf(leaf, unique_leaves, seen_leaves);
            });
        inner_mechanism_->for_each_generated_object(
            [&](const std::shared_ptr<Function<Object>>& leaf) {
                append_unique_leaf(leaf, unique_leaves, seen_leaves);
            });

        return unique_leaves;
    }

    InnerCMPtr inner_mechanism_;

    using ControlMechanism<T>::range_;
    using ControlMechanism<T>::parameter_;
    using ControlMechanism<T>::selection_;
    using ControlMechanism<T>::updates_;

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<IndirectControlMechanism>(*this);
    }
};

using IntegerIndirectControlMechanism = IndirectControlMechanism<int>;
using RealIndirectControlMechanism = IndirectControlMechanism<double>;

}

#endif
