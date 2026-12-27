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
@brief ControlMechanism represents the mechanism of adjusting the object.
@tparam T The type of the object.

ControlMechanism defines interfaces to adjust the object across two explicit
update phases:
- prepare_generation() / prepare_individual() / prepare(): pre-reproduction
  preparation before parameter generation in generation G (G >= 1).
- generate(): generate the new object by the given mechanism.
- select(): record parent-offspring feedback during environmental selection.
- consolidate(): post-selection feedback consolidation after all select() calls
  for generation G have finished.

@par Requirement
Take out parameters from Parameters:
- type @c std::size_t and name "target_index" in
generate(), select(), prepare(), and prepare_individual() (when
pre-reproduction individual-scoped ControlUpdates exist).
.
For more parameters, see each member classes.

@par The configuration
ControlMechanism has extra configurations:
- member
    - name: "ControlRange"
    - value: object configurations which represents ControlRange.
- member
    - name: "ControlParameter"
    - value: object configurations which represents ControlParameter.
- member
    - name: "ControlFunction"
    - value: object configurations which represents ControlFunction.
- member
    - name: "ControlSelection"
    - value: object configurations which represents ControlSelection.
- member
    - name: "ControlUpdate"
    - value: array configurations
        - element: object configurations which represents ControlUpdate.
- member (optional)
    - name: "repair_policy"
    - value: string (<tt>"resample"</tt> [default], <tt>"clamp"</tt>,
      <tt>"fractional"</tt>, <tt>"reflect"</tt>) or asymmetric object
      <tt>{"lower": "resample"|"clamp", "upper": "resample"|"clamp"}</tt>.
.
See setup() for the details.
*/
template<typename T>
class ControlMechanism : public BaseControlMechanism
{
public:

/// The type of the object.
    using Object = typename ControlledObject<T>::Object;
/// The type of pointer to the ControlRange.
    using CRPtr = std::shared_ptr<ControlRange<Object>>;
/// The type of pointer to the ControlParameter.
    using CPPtr = std::shared_ptr<ControlParameter<Object>>;
/// The type of pointer to the ControlFunction.
    using CFPtr = std::shared_ptr<ControlFunction>;
/// The type of pointer to the ControlSelection.
    using CSPtr = std::shared_ptr<ControlSelection>;
/// The type of pointer to the ControlUpdate.
    using CUPtr = std::shared_ptr<ControlUpdate>;

/**
@brief Aggregate configuration for direct C++ construction of ControlMechanism.

All provided @c std::shared_ptr components are stored directly without cloning.
@c updates defaults to empty; @c repair_policy defaults to @c std::nullopt
(resolved to default_repair_policy(), i.e. ParameterRepairPolicy::resample()
for ControlMechanism / SadeCrControlMechanism and ParameterRepairPolicy::fractional()
for SdeFControlMechanism).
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
@brief Construct a ControlMechanism directly from a Config aggregate.
@param config Configuration containing non-null range, parameter, function,
       selection, non-null updates entries, and optional repair_policy.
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
        for (auto&& update : rhs.updates_) {
            if (update) { updates_.push_back(update->clone()); }
            else { updates_.push_back(nullptr); }
        }
    }
    virtual ~ControlMechanism() = default;
    ControlMechanism& operator=(const ControlMechanism& rhs) = delete;

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<ControlMechanism> clone() const
    {
        return std::dynamic_pointer_cast<ControlMechanism>(clone_impl());
    }
/**
@brief Set up the internal states.

If @em SomeThing is the ::RealControlMechanism and
has the following configuration:
- ControlRange: ::RealControlRange
- ControlParameter: ::RealMultipleControlParameter
- ControlFunction: SingleControlFunction
- ControlSelection: NonInfoControlSelection
- ControlUpdate: GenerationControlUpdate
.
its configuration should be
- JSON configuration
@code
"SomeThing" : {
    "classname" : "RealControlMechanism",
    "ControlRange" : {
        "classname" : "RealControlRange",
        ...skip...
    },
    "ControlParameter" : {
        "classname" : "RealMultipleControlParameter",
        ...skip...
    },
    "ControlFunction" : {
        "classname" : "SingleControlFunction",
        "Function" : {
            ...skip...
        }
    },
    "ControlSelection" : {
        "classname" : "NonInfoControlSelection"
    },
    "ControlUpdate" : [
        {
            "classname" : "GenerationControlUpdate"
        }
    ]
}
@endcode
.
*/
    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override
    {
        auto parsed_range = make_and_setup_type<ControlRange<Object>>(
            "ControlRange", config, pm);
        if (!parsed_range) {
            throw std::invalid_argument(
                "ControlMechanism requires a compatible ControlRange.");
        }
        auto parsed_parameter = make_and_setup_type<ControlParameter<Object>>(
            "ControlParameter", config, pm);
        if (!parsed_parameter) {
            throw std::invalid_argument(
                "ControlMechanism requires a compatible ControlParameter.");
        }
        const auto parsed_policy = parse_repair_policy(config, default_repair_policy());
        validate_repair_policy(parsed_policy, *parsed_range);
        validate_initial_value(*parsed_parameter, *parsed_range);

        auto parsed_function = make_and_setup_type<ControlFunction>(
            "ControlFunction", config, pm);
        if (!parsed_function) {
            throw std::invalid_argument(
                "ControlMechanism requires a compatible ControlFunction.");
        }
        auto parsed_selection = make_and_setup_type<ControlSelection>(
            "ControlSelection", config, pm);
        if (!parsed_selection) {
            throw std::invalid_argument(
                "ControlMechanism requires a compatible ControlSelection.");
        }

        auto updates_config = config.get_config("ControlUpdate");
        auto updates_size = updates_config.get_array_size();
        std::vector<CUPtr> parsed_updates;
        parsed_updates.reserve(updates_size);
        for (decltype(updates_size) idx = 0; idx < updates_size; ++idx) {
            auto update_config = updates_config.get_config(idx);
            auto update = make_and_setup_type<ControlUpdate>(update_config, pm);
            if (!update) {
                throw std::invalid_argument(
                    "ControlMechanism requires compatible ControlUpdate entries.");
            }
            parsed_updates.push_back(update);
        }

        range_ = std::move(parsed_range);
        parameter_ = std::move(parsed_parameter);
        repair_policy_ = parsed_policy;
        function_ = std::move(parsed_function);
        selection_ = std::move(parsed_selection);
        updates_ = std::move(parsed_updates);
        on_parameter_changed();
    }
/**
@brief Set the ControlRange (stored directly without cloning), validating
compatibility with repair_policy() and any configured constant initial value.
@exception std::invalid_argument if @p range is null, incompatible with
           repair_policy(), or rejects parameter()->constant_initial_value()
           (preserving prior state).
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
/**
@brief Return the configured ControlRange (or @c nullptr if unset).
*/
    CRPtr range() const noexcept
    {
        return range_;
    }
/**
@brief Set the ControlParameter (stored directly without cloning), validating
any constant initial value against range() when set.
@exception std::invalid_argument if @p parameter is null or its constant
           initial value lies outside range() (preserving prior state).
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
/**
@brief Return the configured ControlParameter (or @c nullptr if unset).
*/
    CPPtr parameter() const noexcept
    {
        return parameter_;
    }
/**
@brief Set the ControlFunction (stored directly without cloning).
@exception std::invalid_argument if this mechanism does not own a ControlFunction
           (e.g., IndirectControlMechanism) or @p function is null (preserving prior state).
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
/**
@brief Return the configured ControlFunction (or @c nullptr if unset).
*/
    CFPtr function() const noexcept
    {
        return function_;
    }
/**
@brief Set the ControlSelection (stored directly without cloning).
@exception std::invalid_argument if @p selection is null (preserving prior state).
*/
    void set_selection(CSPtr selection)
    {
        if (!selection) {
            throw std::invalid_argument(
                "ControlMechanism requires a non-null ControlSelection.");
        }
        selection_ = std::move(selection);
    }
/**
@brief Return the configured ControlSelection (or @c nullptr if unset).
*/
    CSPtr selection() const noexcept
    {
        return selection_;
    }
/**
@brief Atomically replace the ControlUpdate list (elements stored directly without cloning).
@exception std::invalid_argument if any element in @p updates is null (preserving prior state).
*/
    void set_updates(std::vector<CUPtr> updates)
    {
        for (const auto& update : updates) {
            if (!update) {
                throw std::invalid_argument(
                    "ControlMechanism does not allow null ControlUpdate entries.");
            }
        }
        updates_ = std::move(updates);
    }
/**
@brief Return the configured ControlUpdate entries.
*/
    const std::vector<CUPtr>& updates() const noexcept
    {
        return updates_;
    }
/**
@brief Return the configured out-of-range repair policy.
*/
    const ParameterRepairPolicy& repair_policy() const noexcept
    {
        return repair_policy_;
    }
/**
@brief Set the out-of-range repair policy, validating against ControlRange when set.
@exception std::invalid_argument if @a policy is invalid or incompatible with
           the controlled type or current ControlRange (preserving prior state).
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
/**
@brief Initialize this state from other states.
@param repos The Repository to get initialization informations.
*/
    virtual void init(std::shared_ptr<Repository> repos) override
    {
        init_parameter(repos);
        if (function_) { function_->init(repos); }
    }
/**
@brief Generate the new object by the given mechanism.
*/
    virtual Object generate(std::shared_ptr<Repository> repos)
    {
        if (!parameter_) {
            throw std::logic_error(
                "ControlMechanism has no ControlParameter configured.");
        }
        auto index = repos->parameters()->take_out<std::size_t>("target_index");

        if (parameter_->is_already_generated(index))
        {
            return parameter_->load(index);
        }
        else {
            if (!function_) {
                throw std::logic_error(
                    "ControlMechanism has no ControlFunction configured.");
            }
            auto func = std::dynamic_pointer_cast<Function<Object>>(function_->at(index));
            if (!func) {
                throw std::runtime_error(
                    "ControlMechanism function is null or has incompatible type.");
            }
            auto object = generate_valid_object(*func);
            parameter_->save(object, index);
            return object;
        }
    }
/**
@brief Update internal states by the relation between parent and offspring.
*/
    virtual void select(std::shared_ptr<Repository> repos) override
    {
        if (!selection_ || !parameter_ || !function_) {
            throw std::logic_error(
                "ControlMechanism is missing required components for select().");
        }
        auto index = repos->parameters()->take_out<std::size_t>("target_index");
        selection_->select(repos, parameter_, function_->at(index));
    }
/**
@brief Perform standalone pre-reproduction preparation for the current target_index.

Applies all UpdatePhase::PreReproduction ControlUpdate instances, calls
Function::prepare(), and resets the already-generated flag for target_index.
Does not execute post-selection ControlUpdate instances or Function::consolidate().

@note Subclasses of ControlMechanism that customize preparation behavior should
override resolve_update_target(), resolve_update_parameter(), or both
prepare_generation() and prepare_individual(), because ControlMechanism's
two-tier preparation methods do not dispatch through prepare(). Direct subclasses
of BaseControlMechanism automatically fall back to prepare() via
BaseControlMechanism::prepare_individual().
*/
    virtual void prepare(std::shared_ptr<Repository> repos) override
    {
        auto index = repos->parameters()->take_out<std::size_t>("target_index");
        if (function_) {
            prepare_function(repos, function_->at(index));
        }
        if (parameter_) {
            parameter_->reset_already_generated(index);
        }
    }
/**
@brief Perform pre-reproduction generation-level preparation once before the
per-individual loop.

Applies UpdatePhase::PreReproduction generation-scoped ControlUpdate instances
across all unique functions. When no UpdatePhase::PreReproduction
individual-scoped ControlUpdate exists, also calls Function::prepare() once per
unique function and resets all already-generated parameter flags.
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
                    auto target = resolve_update_target(root);
                    for (auto& update : updates_) {
                        if (update &&
                            update->update_phase() == UpdatePhase::PreReproduction &&
                            update->update_scope() == UpdateScope::Generation) {
                            update->update(repos, update_param, target);
                        }
                    }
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
@brief Perform pre-reproduction individual-level preparation inside the
per-individual loop.

No-op when no UpdatePhase::PreReproduction individual-scoped ControlUpdate
exists. Otherwise applies UpdatePhase::PreReproduction individual-scoped
ControlUpdate instances, calls Function::prepare(), and resets the
already-generated flag for the current target_index.
*/
    virtual void prepare_individual(std::shared_ptr<Repository> repos) override
    {
        if (!has_pre_reproduction_individual_updates()) {
            return;
        }

        auto index = repos->parameters()->take_out<std::size_t>("target_index");
        if (function_) {
            auto root = function_->at(index);
            if (root) {
                auto target = resolve_update_target(root);
                auto update_param = resolve_update_parameter();
                for (auto& update : updates_) {
                    if (update &&
                        update->update_phase() == UpdatePhase::PreReproduction &&
                        update->update_scope() == UpdateScope::Individual) {
                        update->update(repos, update_param, target);
                    }
                }

                root->prepare();
            }
        }
        if (parameter_) {
            parameter_->reset_already_generated(index);
        }
    }
/**
@brief Perform post-selection feedback consolidation once after all select()
calls for a completed generation have finished.

Applies UpdatePhase::PostSelection ControlUpdate instances across all unique
managed functions and calls Function::consolidate() once per unique function.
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
/**
@brief Invoke @a func for each BaseFunction held as a controlled object within
all unique functions managed by this ControlMechanism.
*/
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
/**
@brief Invoke @a func for each parameter slot currently marked as already
generated in the current generation.
*/
    void for_each_generated_object(
        const std::function<void(const Object&)>& func) const
    {
        if (!parameter_) {
            return;
        }
        const auto count = parameter_->number_of_objects();
        for (std::size_t idx = 0; idx < count; ++idx) {
            if (parameter_->is_already_generated(idx)) {
                func(parameter_->load(idx));
            }
        }
    }

protected:

/**
@brief Construct a ControlMechanism from Config using an explicit fallback repair policy.

Subclasses with custom default policies (such as SdeFControlMechanism) pass
their fallback policy explicitly because virtual dispatch is unavailable during
base-class construction.
*/
    ControlMechanism(Config config, const ParameterRepairPolicy& fallback_policy)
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
        for (const auto& update : config.updates) {
            if (!update) {
                throw std::invalid_argument(
                    "ControlMechanism does not allow null ControlUpdate entries.");
            }
        }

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

/**
@brief Return whether this mechanism supports direct ControlFunction ownership.
*/
    virtual bool supports_control_function() const noexcept
    {
        return true;
    }

/**
@brief Hook invoked whenever parameter_ is replaced via setup() or set_parameter().
*/
    virtual void on_parameter_changed()
    {
    }

/**
@brief Return the default out-of-range repair policy used when omitted in JSON.
*/
    virtual ParameterRepairPolicy default_repair_policy() const noexcept
    {
        return ParameterRepairPolicy::resample();
    }

/**
@brief Validate an explicitly configured constant initial_value against @a range.
*/
    static void validate_initial_value(const ControlParameter<Object>& parameter,
                                       const ControlRange<Object>& range)
    {
        if (const auto constant_init = parameter.constant_initial_value();
            constant_init.has_value() && !range.is_valid(*constant_init)) {
            throw std::invalid_argument(
                "ControlParameter initial_value is outside ControlRange.");
        }
    }

/**
@brief Initialize parameter_ storage, constant validation, and Function-based initial_value.
*/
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
        if (auto init_fn = parameter_->initial_value_function()) {
            init_fn->init(repos);
            const auto count = parameter_->number_of_objects();
            for (std::size_t idx = 0; idx < count; ++idx) {
                init_fn->prepare();
                const auto value = generate_valid_object(*init_fn);
                parameter_->set_initial_object(value, idx);
            }
        }
        else if (const auto constant_init = parameter_->constant_initial_value();
                 constant_init.has_value()) {
            const auto count = parameter_->number_of_objects();
            for (std::size_t idx = 0; idx < count; ++idx) {
                parameter_->set_initial_object(*constant_init, idx);
            }
        }
    }

/**
@brief Generate a valid object from @a func under range_ and repair_policy_.
*/
    Object generate_valid_object(Function<Object>& func) const
    {
        if (!range_) {
            throw std::logic_error(
                "ControlMechanism has no ControlRange configured.");
        }
        return generate_with_repair_policy(func, *range_, repair_policy_);
    }

/**
@brief Resolve the BaseFunction target that receives ControlUpdate::update().
*/
    virtual std::shared_ptr<BaseFunction> resolve_update_target(
        std::shared_ptr<BaseFunction> root) const
    {
        return root;
    }

/**
@brief Resolve the BaseControlParameter view passed to pre-reproduction ControlUpdate::update().
*/
    virtual std::shared_ptr<BaseControlParameter> resolve_update_parameter() const
    {
        return parameter_;
    }

/**
@brief Resolve the BaseControlParameter view passed to post-selection ControlUpdate::update().
*/
    virtual std::shared_ptr<BaseControlParameter> resolve_consolidate_parameter() const
    {
        return parameter_;
    }

/**
@brief Check whether updates_ contains any pre-reproduction generation-scoped ControlUpdate.
*/
    bool has_pre_reproduction_generation_updates() const
    {
        for (const auto& update : updates_) {
            if (update &&
                update->update_phase() == UpdatePhase::PreReproduction &&
                update->update_scope() == UpdateScope::Generation) {
                return true;
            }
        }
        return false;
    }

/**
@brief Check whether updates_ contains any pre-reproduction individual-scoped ControlUpdate.
*/
    bool has_pre_reproduction_individual_updates() const
    {
        for (const auto& update : updates_) {
            if (update &&
                update->update_phase() == UpdatePhase::PreReproduction &&
                update->update_scope() == UpdateScope::Individual) {
                return true;
            }
        }
        return false;
    }

/**
@brief Check whether updates_ contains any pre-reproduction ControlUpdate.
*/
    bool has_pre_reproduction_updates() const
    {
        for (const auto& update : updates_) {
            if (update && update->update_phase() == UpdatePhase::PreReproduction) {
                return true;
            }
        }
        return false;
    }

/**
@brief Apply all pre-reproduction ControlUpdate instances to @a root and call root->prepare().
*/
    void prepare_function(const std::shared_ptr<Repository>& repos,
                          const std::shared_ptr<BaseFunction>& root) const
    {
        if (!root) {
            return;
        }
        if (has_pre_reproduction_updates()) {
            auto target = resolve_update_target(root);
            auto update_param = resolve_update_parameter();
            for (const auto& update : updates_) {
                if (update && update->update_phase() == UpdatePhase::PreReproduction) {
                    update->update(repos, update_param, target);
                }
            }
        }
        root->prepare();
    }

/**
@brief Apply all post-selection ControlUpdate instances to @a root and call root->consolidate().
*/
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
            auto target = resolve_update_target(root);
            for (const auto& update : updates_) {
                if (update && update->update_phase() == UpdatePhase::PostSelection) {
                    update->update(repos, update_param, target);
                }
            }
        }
        root->consolidate();
    }

/**
@brief Check whether updates_ contains any post-selection ControlUpdate.
*/
    bool has_post_selection_updates() const
    {
        for (const auto& update : updates_) {
            if (update && update->update_phase() == UpdatePhase::PostSelection) {
                return true;
            }
        }
        return false;
    }

/// The range.
    CRPtr range_;

/// The parameter.
    CPPtr parameter_;

/// The function.
    CFPtr function_;

/// The selection.
    CSPtr selection_;

/// The updates.
    std::vector<CUPtr> updates_;

/// Configured out-of-range repair policy.
    ParameterRepairPolicy repair_policy_ = ParameterRepairPolicy::resample();

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<ControlMechanism>(*this);
    }
};

/**
@brief IntegerControlMechanism is the ControlMechanism that
controls the integer number.
*/
using IntegerControlMechanism = ControlMechanism<int>;
/**
@brief RealControlMechanism is the ControlMechanism that
controls the real number.
*/
using RealControlMechanism = ControlMechanism<double>;
/**
@brief IntegerControlControlMechanism is the ControlMechanism that
controls the ::IntegerFunction.
*/
using IntegerControlControlMechanism = ControlMechanism<std::shared_ptr<IntegerFunction>>;
/**
@brief RealControlControlMechanism is the ControlMechanism that
controls the ::RealFunction.
*/
using RealControlControlMechanism = ControlMechanism<std::shared_ptr<RealFunction>>;

}

#endif
