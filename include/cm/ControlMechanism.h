#ifndef CONTROL_MECHANISM_H
#define CONTROL_MECHANISM_H

#include <cstddef>
#include <functional>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>
#include "BaseControlMechanism.h"
#include "ParameterRepairPolicy.h"
#include "cp/ControlParameter.h"
#include "cf/ControlFunction.h"
#include "cr/ControlRange.h"
#include "cs/ControlSelection.h"
#include "cu/ControlUpdate.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "Parameters.h"
#include "cf/func/BaseFunction.h"
#include "cf/func/Function.h"

namespace adef {

/**
@brief Parameter control mechanism coordinating generation, feedback selection, and two-phase updates.

Lifecycle per generation:
- prepare_generation() / prepare_individual() (or standalone prepare()): pre-reproduction updates.
- generate(): produces and caches a valid object per target_index.
- select(): records parent-offspring feedback during environmental selection.
- consolidate(): applies post-selection updates and consolidates unique managed functions.

@par Parameters requirement
Reads @c "target_index" (@c std::size_t) from Repository::parameters() in
generate(), select(), prepare(), and prepare_individual() (when pre-reproduction
individual-scoped ControlUpdates exist).

@par JSON configuration
- @c "ControlRange": ControlRange<Object> object.
- @c "ControlParameter": ControlParameter<Object> object.
- @c "ControlFunction": ControlFunction object.
- @c "ControlSelection": ControlSelection object.
- @c "ControlUpdate": array of ControlUpdate objects.
- @c "repair_policy" (optional): @c "resample" (default), @c "clamp",
  @c "fractional", @c "reflect", or @c {"lower": "resample"|"clamp", "upper": "resample"|"clamp"}.
*/
template<typename T>
class ControlMechanism : public BaseControlMechanism
{
public:

    using Object = typename ControlledObject<T>::Object;
    using CRPtr = std::shared_ptr<ControlRange<Object>>;
    using CPPtr = std::shared_ptr<ControlParameter<Object>>;
    using CFPtr = std::shared_ptr<ControlFunction>;
    using CSPtr = std::shared_ptr<ControlSelection>;
    using CUPtr = std::shared_ptr<ControlUpdate>;

    /**
    @brief Direct-construction configuration; shared pointers are stored without cloning.

    @c updates defaults to empty; @c repair_policy defaults to @c std::nullopt
    (resolved via default_repair_policy()).
    */
    struct Config
    {
        CRPtr range;
        CPPtr parameter;
        CFPtr function;
        CSPtr selection;
        std::vector<CUPtr> updates;
        std::optional<ParameterRepairPolicy> repair_policy;
    };

    ControlMechanism() = default;

    /**
    @exception std::invalid_argument if any required component or update entry is
               null, @c repair_policy is incompatible with @c range, or a constant
               initial value on @c parameter lies outside @c range.
    */
    explicit ControlMechanism(Config config) :
        ControlMechanism(std::move(config), ParameterRepairPolicy::resample())
    {
    }
    ControlMechanism(const ControlMechanism& rhs) :
        BaseControlMechanism(rhs),
        repair_policy_(rhs.repair_policy_)
    {
        if (rhs.range_) { range_ = rhs.range_->clone(); }
        if (rhs.parameter_) { parameter_ = rhs.parameter_->clone(); }
        if (rhs.function_) { function_ = rhs.function_->clone(); }
        if (rhs.selection_) { selection_ = rhs.selection_->clone(); }

        updates_.reserve(rhs.updates_.size());
        for (const auto& update : rhs.updates_) {
            updates_.push_back(update ? update->clone() : nullptr);
        }
    }
    virtual ~ControlMechanism() = default;
    ControlMechanism& operator=(const ControlMechanism& rhs) = delete;

    std::shared_ptr<ControlMechanism> clone() const
    {
        return std::dynamic_pointer_cast<ControlMechanism>(clone_impl());
    }

    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override
    {
        auto parsed_range = parse_required_component<ControlRange<Object>>(
            "ControlRange", config, pm,
            "ControlMechanism requires a compatible ControlRange.");
        auto parsed_parameter = parse_required_component<ControlParameter<Object>>(
            "ControlParameter", config, pm,
            "ControlMechanism requires a compatible ControlParameter.");
        const auto parsed_policy = parse_repair_policy(config, default_repair_policy());
        validate_repair_policy(parsed_policy, *parsed_range);
        validate_initial_value(*parsed_parameter, *parsed_range);

        auto parsed_function = parse_required_component<ControlFunction>(
            "ControlFunction", config, pm,
            "ControlMechanism requires a compatible ControlFunction.");
        auto parsed_selection = parse_required_component<ControlSelection>(
            "ControlSelection", config, pm,
            "ControlMechanism requires a compatible ControlSelection.");
        auto parsed_updates = parse_updates(config, pm);

        range_ = std::move(parsed_range);
        parameter_ = std::move(parsed_parameter);
        repair_policy_ = parsed_policy;
        function_ = std::move(parsed_function);
        selection_ = std::move(parsed_selection);
        updates_ = std::move(parsed_updates);
        on_parameter_changed();
    }

    /**
    @brief Stores @p range directly without cloning, preserving prior state on failure.
    @exception std::invalid_argument if @p range is null, incompatible with
               repair_policy(), or rejects parameter()->constant_initial_value().
    */
    void set_range(CRPtr range)
    {
        if (!range) {
            throw std::invalid_argument(
                "ControlMechanism requires a non-null ControlRange.");
        }
        validate_repair_policy(repair_policy_, *range);
        if (parameter_) {
            validate_initial_value(*parameter_, *range);
        }
        range_ = std::move(range);
    }

    CRPtr range() const noexcept
    {
        return range_;
    }

    /**
    @brief Stores @p parameter directly without cloning, preserving prior state on failure.
    @exception std::invalid_argument if @p parameter is null or its constant
               initial value lies outside range().
    */
    void set_parameter(CPPtr parameter)
    {
        if (!parameter) {
            throw std::invalid_argument(
                "ControlMechanism requires a non-null ControlParameter.");
        }
        if (range_) {
            validate_initial_value(*parameter, *range_);
        }
        parameter_ = std::move(parameter);
        on_parameter_changed();
    }

    CPPtr parameter() const noexcept
    {
        return parameter_;
    }

    /**
    @brief Stores @p function directly without cloning, preserving prior state on failure.
    @exception std::invalid_argument if direct ControlFunction ownership is unsupported
               or @p function is null.
    */
    void set_function(CFPtr function)
    {
        if (!supports_control_function()) {
            throw std::invalid_argument(
                "This ControlMechanism does not support a direct ControlFunction.");
        }
        if (!function) {
            throw std::invalid_argument(
                "ControlMechanism requires a non-null ControlFunction.");
        }
        function_ = std::move(function);
    }

    CFPtr function() const noexcept
    {
        return function_;
    }

    /**
    @brief Stores @p selection directly without cloning, preserving prior state on failure.
    @exception std::invalid_argument if @p selection is null.
    */
    void set_selection(CSPtr selection)
    {
        if (!selection) {
            throw std::invalid_argument(
                "ControlMechanism requires a non-null ControlSelection.");
        }
        selection_ = std::move(selection);
    }

    CSPtr selection() const noexcept
    {
        return selection_;
    }

    /**
    @brief Atomically replaces updates without cloning, preserving prior state on failure.
    @exception std::invalid_argument if any entry in @p updates is null.
    */
    void set_updates(std::vector<CUPtr> updates)
    {
        validate_updates(updates);
        updates_ = std::move(updates);
    }

    const std::vector<CUPtr>& updates() const noexcept
    {
        return updates_;
    }

    const ParameterRepairPolicy& repair_policy() const noexcept
    {
        return repair_policy_;
    }

    /**
    @brief Sets the repair policy, validating against range() when set and preserving prior state on failure.
    @exception std::invalid_argument if @p policy is invalid or incompatible with @c Object or range().
    */
    void set_repair_policy(const ParameterRepairPolicy& policy)
    {
        if (range_) {
            validate_repair_policy(policy, *range_);
        }
        else {
            validate_repair_policy_without_range<Object>(policy);
        }
        repair_policy_ = policy;
    }

    virtual void init(std::shared_ptr<Repository> repos) override
    {
        init_parameter(repos);
        if (function_) { function_->init(repos); }
    }

    /**
    @exception std::logic_error if parameter, function, or range is unconfigured.
    @exception std::runtime_error if the resolved function is null or incompatible,
               or repair fails.
    */
    virtual Object generate(std::shared_ptr<Repository> repos)
    {
        if (!parameter_) {
            throw std::logic_error(
                "ControlMechanism has no ControlParameter configured.");
        }
        const auto target_index = take_target_index(repos);

        if (parameter_->is_already_generated(target_index)) {
            return parameter_->load(target_index);
        }
        if (!function_) {
            throw std::logic_error(
                "ControlMechanism has no ControlFunction configured.");
        }
        auto typed_function =
            std::dynamic_pointer_cast<Function<Object>>(function_->at(target_index));
        if (!typed_function) {
            throw std::runtime_error(
                "ControlMechanism function is null or has incompatible type.");
        }
        auto generated_object = generate_valid_object(*typed_function);
        parameter_->save(generated_object, target_index);
        return generated_object;
    }

    /**
    @exception std::logic_error if selection, parameter, or function is unconfigured.
    */
    virtual void select(std::shared_ptr<Repository> repos) override
    {
        if (!selection_ || !parameter_ || !function_) {
            throw std::logic_error(
                "ControlMechanism is missing required components for select().");
        }
        const auto target_index = take_target_index(repos);
        selection_->select(repos, parameter_, function_->at(target_index));
    }

    /**
    @brief Standalone pre-reproduction preparation for target_index; does not run post-selection updates.
    @note prepare_generation() and prepare_individual() do not dispatch through prepare().
          Subclasses customizing preparation should override resolve_update_target(),
          resolve_update_parameter(), or both two-tier methods.
    */
    virtual void prepare(std::shared_ptr<Repository> repos) override
    {
        const auto target_index = take_target_index(repos);
        if (function_) {
            prepare_function(repos, function_->at(target_index));
        }
        if (parameter_) {
            parameter_->reset_already_generated(target_index);
        }
    }

    /**
    @brief Applies generation-scoped pre-reproduction updates across unique functions.

    When no individual-scoped pre-reproduction update exists, also calls
    Function::prepare() once per unique function and resets all already-generated flags.
    */
    virtual void prepare_generation(std::shared_ptr<Repository> repos) override
    {
        const bool has_individual = has_pre_reproduction_individual_updates();
        const bool has_generation = has_pre_reproduction_generation_updates();
        if (!has_generation && has_individual) {
            return;
        }

        if (function_) {
            auto update_param = has_generation ? resolve_update_parameter() : nullptr;
            function_->for_each_function([&](std::shared_ptr<BaseFunction> root) {
                if (has_generation) {
                    apply_updates(repos, update_param, resolve_update_target(root),
                                  UpdatePhase::PreReproduction, UpdateScope::Generation);
                }
                if (!has_individual) {
                    root->prepare();
                }
            });
        }

        if (!has_individual && parameter_) {
            parameter_->reset_all_already_generated();
        }
    }

    /**
    @brief No-op unless individual-scoped pre-reproduction updates exist; otherwise
           applies them, prepares the target function, and resets target_index.
    */
    virtual void prepare_individual(std::shared_ptr<Repository> repos) override
    {
        if (!has_pre_reproduction_individual_updates()) {
            return;
        }

        const auto target_index = take_target_index(repos);
        if (function_) {
            auto root = function_->at(target_index);
            if (root) {
                apply_updates(repos, resolve_update_parameter(), resolve_update_target(root),
                              UpdatePhase::PreReproduction, UpdateScope::Individual);
                root->prepare();
            }
        }
        if (parameter_) {
            parameter_->reset_already_generated(target_index);
        }
    }

    /**
    @brief Applies post-selection updates and calls Function::consolidate() once per unique function.
    */
    virtual void consolidate(std::shared_ptr<Repository> repos) override
    {
        if (!function_) {
            return;
        }

        const bool has_post = has_post_selection_updates();
        auto update_param = has_post ? resolve_consolidate_parameter() : nullptr;
        function_->for_each_function([&](std::shared_ptr<BaseFunction> root) {
            consolidate_function(repos, root, has_post, update_param);
        });
    }

    /// Visits each BaseFunction held as a controlled object across all unique managed functions.
    void for_each_controlled_function(
        const std::function<void(std::shared_ptr<BaseFunction>)>& func) const
    {
        if (!function_) {
            return;
        }
        function_->for_each_function([&](std::shared_ptr<BaseFunction> root) {
            if (root) {
                root->for_each_controlled_function(func);
            }
        });
    }

    /// Visits each parameter slot currently marked as already generated in this generation.
    void for_each_generated_object(
        const std::function<void(const Object&)>& func) const
    {
        if (!parameter_) {
            return;
        }
        const auto object_count = parameter_->number_of_objects();
        for (std::size_t idx = 0; idx < object_count; ++idx) {
            if (parameter_->is_already_generated(idx)) {
                func(parameter_->load(idx));
            }
        }
    }

protected:

    ControlMechanism(Config config, const ParameterRepairPolicy& fallback_policy)
    {
        validate_config(config);

        const ParameterRepairPolicy resolved_policy =
            config.repair_policy.value_or(fallback_policy);
        validate_repair_policy(resolved_policy, *config.range);
        validate_initial_value(*config.parameter, *config.range);

        range_ = std::move(config.range);
        parameter_ = std::move(config.parameter);
        function_ = std::move(config.function);
        selection_ = std::move(config.selection);
        updates_ = std::move(config.updates);
        repair_policy_ = resolved_policy;
    }

    virtual bool supports_control_function() const noexcept
    {
        return true;
    }

    virtual void on_parameter_changed()
    {
    }

    virtual ParameterRepairPolicy default_repair_policy() const noexcept
    {
        return ParameterRepairPolicy::resample();
    }

    static void validate_initial_value(const ControlParameter<Object>& parameter,
                                       const ControlRange<Object>& range)
    {
        if (const auto constant_init = parameter.constant_initial_value();
            constant_init.has_value() && !range.is_valid(*constant_init)) {
            throw std::invalid_argument(
                "ControlParameter initial_value is outside ControlRange.");
        }
    }

    void init_parameter(std::shared_ptr<Repository> repos)
    {
        if (!parameter_) {
            return;
        }
        if (range_) {
            validate_repair_policy(repair_policy_, *range_);
            validate_initial_value(*parameter_, *range_);
        }
        parameter_->init(repos);
        if (auto initial_function = parameter_->initial_value_function()) {
            initialize_objects_from_function(repos, *initial_function);
        }
        else if (const auto constant_init = parameter_->constant_initial_value();
                 constant_init.has_value()) {
            initialize_objects_with_constant(*constant_init);
        }
    }

    Object generate_valid_object(Function<Object>& func) const
    {
        if (!range_) {
            throw std::logic_error(
                "ControlMechanism has no ControlRange configured.");
        }
        return generate_with_repair_policy(func, *range_, repair_policy_);
    }

    virtual std::shared_ptr<BaseFunction> resolve_update_target(
        std::shared_ptr<BaseFunction> root) const
    {
        return root;
    }

    virtual std::shared_ptr<BaseControlParameter> resolve_update_parameter() const
    {
        return parameter_;
    }

    virtual std::shared_ptr<BaseControlParameter> resolve_consolidate_parameter() const
    {
        return parameter_;
    }

    bool has_pre_reproduction_generation_updates() const
    {
        return has_matching_update(UpdatePhase::PreReproduction, UpdateScope::Generation);
    }

    bool has_pre_reproduction_individual_updates() const
    {
        return has_matching_update(UpdatePhase::PreReproduction, UpdateScope::Individual);
    }

    bool has_pre_reproduction_updates() const
    {
        return has_matching_update(UpdatePhase::PreReproduction);
    }

    void prepare_function(const std::shared_ptr<Repository>& repos,
                          const std::shared_ptr<BaseFunction>& root) const
    {
        if (!root) {
            return;
        }
        if (has_pre_reproduction_updates()) {
            apply_updates(repos, resolve_update_parameter(), resolve_update_target(root),
                          UpdatePhase::PreReproduction);
        }
        root->prepare();
    }

    void consolidate_function(
        const std::shared_ptr<Repository>& repos,
        const std::shared_ptr<BaseFunction>& root,
        bool has_post,
        const std::shared_ptr<BaseControlParameter>& update_param) const
    {
        if (!root) {
            return;
        }
        if (has_post) {
            apply_updates(repos, update_param, resolve_update_target(root),
                          UpdatePhase::PostSelection);
        }
        root->consolidate();
    }

    bool has_post_selection_updates() const
    {
        return has_matching_update(UpdatePhase::PostSelection);
    }

    CRPtr range_;
    CPPtr parameter_;
    CFPtr function_;
    CSPtr selection_;
    std::vector<CUPtr> updates_;
    ParameterRepairPolicy repair_policy_ = ParameterRepairPolicy::resample();

private:

    static constexpr const char* kTargetIndexKey = "target_index";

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
                    "ControlMechanism requires compatible ControlUpdate entries.");
            }
            parsed_updates.push_back(std::move(update));
        }
        return parsed_updates;
    }

    static void validate_updates(const std::vector<CUPtr>& updates)
    {
        for (const auto& update : updates) {
            if (!update) {
                throw std::invalid_argument(
                    "ControlMechanism does not allow null ControlUpdate entries.");
            }
        }
    }

    static void validate_config(const Config& config)
    {
        if (!config.range) {
            throw std::invalid_argument(
                "ControlMechanism requires a non-null ControlRange.");
        }
        if (!config.parameter) {
            throw std::invalid_argument(
                "ControlMechanism requires a non-null ControlParameter.");
        }
        if (!config.function) {
            throw std::invalid_argument(
                "ControlMechanism requires a non-null ControlFunction.");
        }
        if (!config.selection) {
            throw std::invalid_argument(
                "ControlMechanism requires a non-null ControlSelection.");
        }
        validate_updates(config.updates);
    }

    void initialize_objects_from_function(const std::shared_ptr<Repository>& repos,
                                          Function<Object>& initial_function)
    {
        initial_function.init(repos);
        const auto object_count = parameter_->number_of_objects();
        for (std::size_t idx = 0; idx < object_count; ++idx) {
            initial_function.prepare();
            const auto value = generate_valid_object(initial_function);
            parameter_->set_initial_object(value, idx);
        }
    }

    void initialize_objects_with_constant(const Object& initial_value)
    {
        const auto object_count = parameter_->number_of_objects();
        for (std::size_t idx = 0; idx < object_count; ++idx) {
            parameter_->set_initial_object(initial_value, idx);
        }
    }

    bool has_matching_update(UpdatePhase phase) const
    {
        for (const auto& update : updates_) {
            if (update && update->update_phase() == phase) {
                return true;
            }
        }
        return false;
    }

    bool has_matching_update(UpdatePhase phase, UpdateScope scope) const
    {
        for (const auto& update : updates_) {
            if (update &&
                update->update_phase() == phase &&
                update->update_scope() == scope) {
                return true;
            }
        }
        return false;
    }

    void apply_updates(const std::shared_ptr<Repository>& repos,
                       const std::shared_ptr<BaseControlParameter>& update_param,
                       const std::shared_ptr<BaseFunction>& target,
                       UpdatePhase phase) const
    {
        for (const auto& update : updates_) {
            if (update && update->update_phase() == phase) {
                update->update(repos, update_param, target);
            }
        }
    }

    void apply_updates(const std::shared_ptr<Repository>& repos,
                       const std::shared_ptr<BaseControlParameter>& update_param,
                       const std::shared_ptr<BaseFunction>& target,
                       UpdatePhase phase,
                       UpdateScope scope) const
    {
        for (const auto& update : updates_) {
            if (update &&
                update->update_phase() == phase &&
                update->update_scope() == scope) {
                update->update(repos, update_param, target);
            }
        }
    }

    virtual std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<ControlMechanism>(*this);
    }
};

using IntegerControlMechanism = ControlMechanism<int>;
using RealControlMechanism = ControlMechanism<double>;
using IntegerControlControlMechanism = ControlMechanism<std::shared_ptr<IntegerFunction>>;
using RealControlControlMechanism = ControlMechanism<std::shared_ptr<RealFunction>>;

}

#endif
