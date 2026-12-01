#ifndef INDIRECT_CONTROL_MECHANISM_H
#define INDIRECT_CONTROL_MECHANISM_H

#include <cstddef>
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
@brief IndirectControlMechanism adjusts the object by
contained ControlMechanism with Object type %Function.

IndirectControlMechanism has no ControlFunction. It is obtained by
contained ControlMechanism with Object type %Function.

The difference between this and ControlMechanism:
- generate(): the function is obtained by contained ControlMechanism.
- select(): in addition to function,
            it calls select() of contained ControlMechanism.
- prepare() / prepare_generation() / prepare_individual(): coordinates
            pre-reproduction preparation with the contained ControlMechanism
            and prepares the selected leaf function.
- consolidate(): consolidates all managed/active leaf functions with any outer
            post-selection ControlUpdates and then consolidates the contained
            ControlMechanism.

@par Requirement
Take out parameters from Parameters:
- type @c std::size_t and name "target_index" in
generate(), select(), prepare(), and prepare_individual().
.

Now ADEF support many kinds of IndirectControlMechanism:
- ::IntegerIndirectControlMechanism
- ::RealIndirectControlMechanism

@par The configuration
IndirectControlMechanism has configurations:
- member
    - name: "ControlRange"
    - value: object configurations which represents ControlRange.
- member
    - name: "ControlParameter"
    - value: object configurations which represents ControlParameter.
- member
    - name: "ControlSelection"
    - value: object configurations which represents ControlSelection.
- member
    - name: "ControlUpdate"
    - value: array configurations
        - element: object configurations which represents ControlUpdate.
- member
    - name: "ControlMechanism"
    - value: object configurations which represents ControlMechanism
             with Object type %Function.
- member (optional)
    - name: "repair_policy"
    - value: string (<tt>"resample"</tt> [default], <tt>"clamp"</tt>,
      <tt>"fractional"</tt>, <tt>"reflect"</tt>) or asymmetric object
      <tt>{"lower": "resample"|"clamp", "upper": "resample"|"clamp"}</tt>.
.
See setup() for the details.
*/
template<typename T>
class IndirectControlMechanism : public ControlMechanism<T>
{
public:

/// The type of the object.
    using Object = typename ControlMechanism<T>::Object;

    IndirectControlMechanism() = default;
    IndirectControlMechanism(const IndirectControlMechanism& rhs) :
        ControlMechanism<T>(rhs), cm_(rhs.cm_ ? rhs.cm_->clone() : nullptr)
    {
    }

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<IndirectControlMechanism> clone() const
    {
        return std::dynamic_pointer_cast<IndirectControlMechanism>(clone_impl());
    }
/**
@brief Set up the internal states.

If @em SomeThing is the ::RealIndirectControlMechanism and
has the following configuration:
- ControlRange: ::RealControlRange
- ControlParameter: ::RealSingleControlParameter
- ControlSelection: NonInfoControlSelection
- ControlUpdate: GenerationControlUpdate
- ControlMechanism: ::RealControlControlMechanism
.
its configuration should be
- JSON configuration
@code
"SomeThing" : {
    "classname" : "RealIndirectControlMechanism",
    "ControlRange" : {
        "classname" : "RealControlRange",
        ...skip...
    },
    "ControlParameter" : {
        "classname" : "RealSingleControlParameter",
        ...skip...
    },
    "ControlSelection" : {
        "classname" : "NonInfoControlSelection",
        ...skip...
    },
    "ControlUpdate" : [
        {
            "classname" : "GenerationControlUpdate",
            ...skip...
        }
    ],
    "ControlMechanism" : {
        "classname" : "RealControlControlMechanism",
        ...skip...
    }
}
@endcode
.
*/
    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        auto parsed_range = make_and_setup_type<ControlRange<Object>>(
            "ControlRange", config, pm);
        if (!parsed_range) {
            throw std::invalid_argument(
                "IndirectControlMechanism requires a compatible ControlRange.");
        }
        auto parsed_parameter = make_and_setup_type<ControlParameter<Object>>(
            "ControlParameter", config, pm);
        if (!parsed_parameter) {
            throw std::invalid_argument(
                "IndirectControlMechanism requires a compatible ControlParameter.");
        }
        const auto parsed_policy = parse_repair_policy(
            config, this->default_repair_policy());
        validate_repair_policy(parsed_policy, *parsed_range);
        this->validate_initial_value(*parsed_parameter, *parsed_range);

        // ControlFunction does NOT exist.
        // all operators related to function is obtained by cm.
        auto parsed_selection = make_and_setup_type<ControlSelection>(
            "ControlSelection", config, pm);
        if (!parsed_selection) {
            throw std::invalid_argument(
                "IndirectControlMechanism requires a compatible ControlSelection.");
        }

        auto updates_config = config.get_config("ControlUpdate");
        auto updates_size = updates_config.get_array_size();
        std::vector<typename ControlMechanism<T>::CUPtr> parsed_updates;
        parsed_updates.reserve(updates_size);
        for (decltype(updates_size) idx = 0; idx < updates_size; ++idx) {
            auto update_config = updates_config.get_config(idx);
            auto update = make_and_setup_type<ControlUpdate>(update_config, pm);
            if (!update) {
                throw std::invalid_argument(
                    "IndirectControlMechanism requires compatible ControlUpdate entries.");
            }
            parsed_updates.push_back(update);
        }

        auto parsed_cm = make_and_setup_type<typename decltype(cm_)::element_type>(
            "ControlMechanism", config, pm);
        if (!parsed_cm) {
            throw std::invalid_argument(
                "IndirectControlMechanism requires a compatible inner ControlMechanism.");
        }

        range_ = std::move(parsed_range);
        parameter_ = std::move(parsed_parameter);
        this->repair_policy_ = parsed_policy;
        selection_ = std::move(parsed_selection);
        updates_ = std::move(parsed_updates);
        cm_ = std::move(parsed_cm);
    }

    void init(std::shared_ptr<Repository> repos) override
    {
        this->init_parameter(repos);
        if (cm_) { cm_->init(repos); }
    }

    Object generate(std::shared_ptr<Repository> repos) override
    {
        auto index = repos->parameters()->take_out<std::size_t>("target_index");

        if (parameter_->is_already_generated(index))
        {
            return parameter_->load(index);
        }
        else {
            auto func = cm_->generate(repos);
            if (!func) {
                throw std::runtime_error(
                    "IndirectControlMechanism inner ControlMechanism returned null Function.");
            }
            auto object = this->generate_valid_object(*func);
            parameter_->save(object, index);
            return object;
        }
    }

    void select(std::shared_ptr<Repository> repos) override
    {
        selection_->select(repos, parameter_, cm_->generate(repos));

        cm_->select(repos);
    }

    void prepare(std::shared_ptr<Repository> repos) override
    {
        if (!cm_) {
            return;
        }
        cm_->prepare(repos);

        auto index = repos->parameters()->take_out<std::size_t>("target_index");
        this->prepare_function(repos, cm_->generate(repos));
        if (parameter_) {
            parameter_->reset_already_generated(index);
        }
    }

    void prepare_generation(std::shared_ptr<Repository> repos) override
    {
        if (cm_) {
            cm_->prepare_generation(repos);
        }
        if (parameter_ && !this->has_pre_reproduction_individual_updates()) {
            parameter_->reset_all_already_generated();
        }
    }

    void prepare_individual(std::shared_ptr<Repository> repos) override
    {
        if (!cm_) {
            return;
        }

        auto index = repos->parameters()->take_out<std::size_t>("target_index");
        const bool outer_has_individual = this->has_pre_reproduction_individual_updates();
        if (!outer_has_individual && parameter_ && parameter_->is_already_generated(index)) {
            return;
        }

        cm_->prepare_individual(repos);

        this->prepare_function(repos, cm_->generate(repos));
        if (outer_has_individual && parameter_) {
            parameter_->reset_already_generated(index);
        }
    }

    void consolidate(std::shared_ptr<Repository> repos) override
    {
        if (!cm_) {
            return;
        }

        std::vector<std::shared_ptr<BaseFunction>> unique_leaves;
        std::unordered_set<const BaseFunction*> seen_leaves;
        constexpr std::size_t kHashThreshold = 16;
        auto add_unique_leaf = [&](const auto& leaf) {
            if (!leaf) {
                return;
            }
            const BaseFunction* raw = leaf.get();
            if (!seen_leaves.empty()) {
                if (!seen_leaves.insert(raw).second) {
                    return;
                }
            }
            else {
                for (const auto& existing : unique_leaves) {
                    if (existing.get() == raw) {
                        return;
                    }
                }
                if (unique_leaves.size() >= kHashThreshold) {
                    seen_leaves.reserve(unique_leaves.size() * 2);
                    for (const auto& existing : unique_leaves) {
                        seen_leaves.insert(existing.get());
                    }
                    seen_leaves.insert(raw);
                }
            }
            unique_leaves.push_back(leaf);
        };

        cm_->for_each_controlled_function(
            [&](std::shared_ptr<BaseFunction> leaf) {
                add_unique_leaf(leaf);
            });
        cm_->for_each_generated_object(
            [&](const std::shared_ptr<Function<Object>>& leaf) {
                add_unique_leaf(leaf);
            });

        const bool has_post = this->has_post_selection_updates();
        auto update_param = has_post ? this->resolve_consolidate_parameter() : nullptr;
        for (const auto& leaf : unique_leaves) {
            this->consolidate_function(repos, leaf, has_post, update_param);
        }

        cm_->consolidate(repos);
    }

private:

/// The component of type %Function<Object>
    std::shared_ptr<ControlMechanism<std::shared_ptr<Function<Object>>>> cm_;

    using ControlMechanism<T>::range_;
    using ControlMechanism<T>::parameter_;
    using ControlMechanism<T>::selection_;
    using ControlMechanism<T>::updates_;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<IndirectControlMechanism>(*this);
    }
};

/**
@brief IntegerIndirectControlMechanism is the IndirectControlMechanism that
controls the integer number.
*/
using IntegerIndirectControlMechanism = IndirectControlMechanism<int>;
/**
@brief RealIndirectControlMechanism is the IndirectControlMechanism that
controls the real number.
*/
using RealIndirectControlMechanism = IndirectControlMechanism<double>;

}

#endif // INDIRECT_CONTROL_MECHANISM_H
