#ifndef BETTER_OFFSPRING_CONTROL_SELECTION_H
#define BETTER_OFFSPRING_CONTROL_SELECTION_H

#include <memory>
#include <cstddef>
#include <string>
#include <stdexcept>
#include "ControlSelection.h"
#include "cm/ControlledObject.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "Problem.h"
#include "Parameters.h"
#include "Individual.h"
#include "cm/cp/BaseControlParameter.h"
#include "cm/cp/ControlParameter.h"
#include "cm/cf/func/BaseFunction.h"
#include "cm/cf/func/Function.h"
#include "Population.h"

namespace adef {

/**
@brief Records parent/offspring trial outcomes into the target BaseFunction
under @c "object" when offspring is better than or equal to parent per
Problem::problem_type() (@c <= for MIN, @c >= for MAX; defaults to MIN when
Repository::problem() is null).

Requires @c Parameters key @c "target_index" (@c std::size_t) and records into
the target BaseFunction under @c "object". No extra JSON configuration keys.
*/
template<typename T>
class BetterOffspringControlSelection : public ControlSelection
{
public:

    using Object = typename ControlledObject<T>::Object;

    std::shared_ptr<BetterOffspringControlSelection> clone() const
    {
        return std::dynamic_pointer_cast<BetterOffspringControlSelection>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        (void)config;
        (void)pm;
    }

/**
@exception std::invalid_argument if @p repos or its parameters/population/offspring
           slots are null.
@exception std::runtime_error if @p parameter has an incompatible Object type,
           @p function is null, or @p function rejects @c "object".
*/
    void select(std::shared_ptr<Repository> repos,
                std::shared_ptr<BaseControlParameter> parameter,
                std::shared_ptr<BaseFunction> function) const override
    {
        auto typed_parameter = validate_and_resolve_parameter(repos, parameter, function);

        const std::size_t target_index =
            repos->parameters()->take_out<std::size_t>(kTargetIndexKey);
        auto parent = repos->population()->at(target_index);
        auto offspring = repos->offspring()->at(target_index);
        const Problem::ProblemKind problem_kind =
            repos->problem() ? repos->problem()->problem_type() : Problem::MIN;

        if (Problem::is_better_or_equal(problem_kind, offspring->fitness(), parent->fitness())) {
            const bool recorded = function->record(
                {typed_parameter->load(target_index)}, parent, offspring, kObjectKey);
            if (!recorded) {
                throw std::runtime_error(
                    "No functions accept parameters \"object\" "
                    "in the \"" + function->function_name() + "\"");
            }
        }
    }

private:

    static constexpr const char* kTargetIndexKey = "target_index";
    static constexpr const char* kObjectKey = "object";

    static std::shared_ptr<ControlParameter<Object>> validate_and_resolve_parameter(
        const std::shared_ptr<Repository>& repos,
        const std::shared_ptr<BaseControlParameter>& parameter,
        const std::shared_ptr<BaseFunction>& function)
    {
        if (!repos || !repos->parameters() || !repos->population() || !repos->offspring()) {
            throw std::invalid_argument(
                "BetterOffspringControlSelection received an incomplete Repository");
        }
        auto typed_parameter = std::dynamic_pointer_cast<ControlParameter<Object>>(parameter);
        if (!typed_parameter) {
            throw std::runtime_error(
                "BetterOffspringControlSelection received an incompatible ControlParameter");
        }
        if (!function) {
            throw std::runtime_error(
                "BetterOffspringControlSelection received a null BaseFunction");
        }
        return typed_parameter;
    }

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<BetterOffspringControlSelection>(*this);
    }
};

using IntegerBetterOffspringControlSelection = BetterOffspringControlSelection<int>;
using RealBetterOffspringControlSelection = BetterOffspringControlSelection<double>;
using IntegerControlBetterOffspringControlSelection = BetterOffspringControlSelection<std::shared_ptr<IntegerFunction>>;
using RealControlBetterOffspringControlSelection = BetterOffspringControlSelection<std::shared_ptr<RealFunction>>;

}

#endif
