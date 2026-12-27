#ifndef BASE_FUNCTION_H
#define BASE_FUNCTION_H

#include <functional>
#include <memory>
#include <vector>
#include <string>
#include <any>
#include "Prototype.h"
#include "MemoryRetention.h"

namespace adef {

class Repository;
class Individual;
class Random;

/**
@brief BaseFunction defines interfaces of all Function.
*/
class BaseFunction : public Prototype
{
public:

/// The type of pointer to BaseFunction.
    using BaseFunctionPtr = std::shared_ptr<BaseFunction>;
/// The type of the list of BaseFunction::BaseFunctionPtr.
    using BaseFunctionPtrList = std::vector<BaseFunctionPtr>;

    BaseFunction();
    BaseFunction(const BaseFunction& rhs);
    virtual ~BaseFunction() = default;

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<BaseFunction> clone() const
    {
        return std::dynamic_pointer_cast<BaseFunction>(clone_impl());
    }
/**
@brief Initialize this state from other states.
@param repos The Repository to get initialization informations.
*/
    virtual void init(std::shared_ptr<Repository> repos);

/**
@brief Record parameter into the given formula.
@param params Input parameter to be record.
@param name The name of the child component to be record.
@return @c true if the record success, otherwise @c false.
*/
    virtual bool record(const std::vector<std::any>& params,
                        const std::string& name = "") = 0;
/**
@brief Record parameter into the given formula.
@param params Input parameter to be record.
@param parent The parent individual.
@param offspring The offspring individual.
@param name The name of the child component to be record.
@return @c true if the record success, otherwise @c false.
*/
    virtual bool record(const std::vector<std::any>& params,
                        std::shared_ptr<const Individual> parent,
                        std::shared_ptr<const Individual> offspring,
                        const std::string& name = "") = 0;
/**
@brief Perform pre-reproduction preparation of internal states before generate().

Defaults to propagating prepare() to all child components in functions_.
Composite formula/distribution functions override this to prepare child
components and synchronize their inputs before generate() is called.
Feedback-driven leaf functions perform no work in prepare().
*/
    virtual void prepare();
/**
@brief Perform post-selection feedback consolidation after a completed generation.

Defaults to propagating consolidate() to all child components in functions_.
Feedback-driven and period-gating functions override this to consolidate
recorded parent-offspring outcomes and advance per-generation state.
*/
    virtual void consolidate();
/**
@brief Invoke @a func for each BaseFunction held as a controlled object within
this function subtree (e.g., candidate leaf functions stored inside a
ControlFunction-valued RouletteWheelSelectionFunction or RandomSelectionFunction).

Defaults to propagating recursively through child components in functions_.
*/
    virtual void for_each_controlled_function(
        const std::function<void(BaseFunctionPtr)>& func) const;
/**
@brief Configure whether this function retains generation-tagged sliding-window
memory across consolidate() calls instead of clearing memory on consolidate().

Defaults to validating against memory_retention() and propagating to all child
components in functions_.
*/
    virtual void set_generation_window_mode(bool enabled);
/**
@brief Return the configured post-consolidation sample memory retention policy.

Defaults to MemoryRetention::Rolling if any child component in functions_ uses
MemoryRetention::Rolling, or MemoryRetention::Reset otherwise.
*/
    virtual MemoryRetention memory_retention() const noexcept;
/**
@brief Reset generation-window tracking and clear any retained windowed entries.

Defaults to propagating reset_generation_window() to all child components in
functions_.
*/
    virtual void reset_generation_window();
/**
@brief Set the 1-indexed generation stamped onto subsequent record() entries
when generation-window mode is enabled.

Defaults to propagating set_active_generation() to all child components in
functions_.
*/
    virtual void set_active_generation(int generation);
/**
@brief Evict all generation-tagged entries recorded before @a min_generation
when generation-window mode is enabled.

Defaults to propagating evict_before_generation() to all child components in
functions_.
*/
    virtual void evict_before_generation(int min_generation);
/**
@brief Return whether this instance is a LearningPeriodFunction gating its own
consolidate() schedule.
*/
    virtual bool is_learning_period_function() const noexcept
    {
        return false;
    }
/**
@brief Return whether this instance or any child component in its consolidate()
chain (functions_) is a LearningPeriodFunction.
*/
    bool contains_learning_period_in_consolidate_chain() const noexcept;
/**
@brief Return the number of parameters to be recorded.
*/
    virtual unsigned int number_of_parameters() const = 0;
/**
@brief Set the name of the current Function.
*/
    void set_function_name(const std::string& name) { name_ = name; }
/**
@brief Return the name of the current Function.
*/
    const std::string& function_name() const { return name_; }
/**
@brief Add a component into the current composite.
*/
    void add_function(BaseFunctionPtr function);
/**
@brief Return the component of the current composite by its name.
@param name The name of the component.
@return The component to get or @c nullptr if no found.
*/
    BaseFunctionPtr get_function(const std::string& name) const;
/**
@brief Return all components of the current composite.
*/
    BaseFunctionPtrList get_all_functions() const;

protected:

/**
@brief Replace the first child component named @p key with @p child, removing any
duplicate entries with the same name, or append @p child if absent.

If @p child is null, removes all child components named @p key.
*/
    void replace_named_child(const std::string& key, BaseFunctionPtr child);
/**
@brief Remove all child components named @p key.
*/
    void erase_named_child(const std::string& key);

/// The name of the current Function.
    std::string name_;
/// The list of contained Function.
    BaseFunctionPtrList functions_;

    std::shared_ptr<Random> random_;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override = 0;
};

}

#endif // BASE_FUNCTION_H
