#ifndef BASE_CONTROL_MECHANISM_H
#define BASE_CONTROL_MECHANISM_H

#include <memory>
#include "Prototype.h"

namespace adef {

class Repository;

/**
@brief Abstract lifecycle interface for parameter control mechanisms.

Execution per generation follows two explicit update phases:
1. Pre-reproduction: prepare_generation() once, then prepare_individual() per
   individual before parameter generation (or standalone prepare()).
2. Post-selection: select() per individual during environmental selection, then
   consolidate() once after all select() calls complete.
*/
class BaseControlMechanism : public Prototype
{
public:

    virtual ~BaseControlMechanism() = default;

    std::shared_ptr<BaseControlMechanism> clone() const
    {
        return std::dynamic_pointer_cast<BaseControlMechanism>(clone_impl());
    }

    virtual void init(std::shared_ptr<Repository> repos) = 0;

    /// Standalone per-individual pre-reproduction preparation for target_index.
    virtual void prepare(std::shared_ptr<Repository> repos) = 0;

    /// Pre-reproduction preparation run once before the per-individual loop.
    virtual void prepare_generation(std::shared_ptr<Repository>)
    {
    }

    /// Pre-reproduction preparation run per individual; defaults to forwarding to prepare().
    virtual void prepare_individual(std::shared_ptr<Repository> repos)
    {
        prepare(repos);
    }

    /// Records parent-offspring feedback for the current individual during selection.
    virtual void select(std::shared_ptr<Repository> repos) = 0;

    /// Post-selection consolidation run once after all select() calls for a generation complete.
    virtual void consolidate(std::shared_ptr<Repository> repos) = 0;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override = 0;
};

}

#endif
