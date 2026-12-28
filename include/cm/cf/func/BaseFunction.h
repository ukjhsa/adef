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

/// Type-erased base interface for all control-parameter functions and composites.
class BaseFunction : public Prototype
{
public:

    using BaseFunctionPtr = std::shared_ptr<BaseFunction>;
    using BaseFunctionPtrList = std::vector<BaseFunctionPtr>;

    BaseFunction();
    BaseFunction(const BaseFunction& rhs);
    virtual ~BaseFunction() = default;

    std::shared_ptr<BaseFunction> clone() const
    {
        return std::dynamic_pointer_cast<BaseFunction>(clone_impl());
    }

    virtual void init(std::shared_ptr<Repository> repos);

    /// Records @p params into the named child component (or this function); returns false if unmatched.
    virtual bool record(const std::vector<std::any>& params,
                        const std::string& name = "") = 0;

    /// Records @p params with parent/offspring feedback into the named child (or this function); returns false if unmatched.
    virtual bool record(const std::vector<std::any>& params,
                        std::shared_ptr<const Individual> parent,
                        std::shared_ptr<const Individual> offspring,
                        const std::string& name = "") = 0;

    /// Pre-reproduction preparation before generate(); defaults to propagating to child components.
    virtual void prepare();

    /// Post-selection feedback consolidation after a completed generation; defaults to propagating to child components.
    virtual void consolidate();

    /// Invokes @p func for each BaseFunction stored as a controlled object within this subtree.
    virtual void for_each_controlled_function(
        const std::function<void(BaseFunctionPtr)>& func) const;

    /**
    @brief Enables or disables generation-tagged sliding-window retention across the child tree.
    @exception std::invalid_argument if incompatible with MemoryRetention::Rolling or a nested LearningPeriodFunction.
    */
    virtual void set_generation_window_mode(bool enabled);

    /// Returns MemoryRetention::Rolling if any child uses rolling retention, otherwise MemoryRetention::Reset.
    virtual MemoryRetention memory_retention() const noexcept;

    virtual void reset_generation_window();

    /// Sets the 1-indexed generation stamped onto subsequent record() entries in generation-window mode.
    virtual void set_active_generation(int generation);

    /// Evicts generation-tagged entries recorded strictly before @p min_generation.
    virtual void evict_before_generation(int min_generation);

    virtual bool is_learning_period_function() const noexcept
    {
        return false;
    }

    bool contains_learning_period_in_consolidate_chain() const noexcept;

    virtual unsigned int number_of_parameters() const = 0;

    void set_function_name(const std::string& name) { name_ = name; }

    const std::string& function_name() const { return name_; }

    void add_function(BaseFunctionPtr function);

    /// Returns the first child named @p name, or nullptr if not found.
    BaseFunctionPtr get_function(const std::string& name) const;

    BaseFunctionPtrList get_all_functions() const;

protected:

    void replace_named_child(const std::string& key, BaseFunctionPtr child);
    void erase_named_child(const std::string& key);

    std::string name_;
    BaseFunctionPtrList functions_;
    std::shared_ptr<Random> random_;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override = 0;
};

}

#endif
