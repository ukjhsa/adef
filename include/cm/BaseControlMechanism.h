#ifndef BASE_CONTROL_MECHANISM_H
#define BASE_CONTROL_MECHANISM_H

#include <memory>
#include "Prototype.h"

namespace adef {

class Repository;

/**
@brief BaseControlMechanism defines interfaces of all ControlMechanism.
*/
class BaseControlMechanism : public Prototype
{
public:

    virtual ~BaseControlMechanism() = default;

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<BaseControlMechanism> clone() const
    {
        return std::dynamic_pointer_cast<BaseControlMechanism>(clone_impl());
    }

/**
@brief Initialize this state from other states.
@param repos The Repository to get initialization informations.
*/
    virtual void init(std::shared_ptr<Repository> repos) = 0;
/**
@brief Perform standalone pre-reproduction preparation for the current target_index.
*/
    virtual void prepare(std::shared_ptr<Repository> repos) = 0;
/**
@brief Perform pre-reproduction generation-level preparation once before the
per-individual reproduction loop.
*/
    virtual void prepare_generation(std::shared_ptr<Repository> /*repos*/)
    {
    }
/**
@brief Perform pre-reproduction individual-level preparation inside the
per-individual reproduction loop before generate().

Defaults to forwarding to prepare() for direct custom subclasses of
BaseControlMechanism that do not override the two-tier preparation lifecycle.
*/
    virtual void prepare_individual(std::shared_ptr<Repository> repos)
    {
        prepare(repos);
    }
/**
@brief Record parent-offspring feedback for the current individual during
environmental selection.
*/
    virtual void select(std::shared_ptr<Repository> repos) = 0;
/**
@brief Perform post-selection feedback consolidation once after all select()
calls for a completed generation have finished.
*/
    virtual void consolidate(std::shared_ptr<Repository> repos) = 0;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override = 0;
};

}

#endif // BASE_CONTROL_MECHANISM_H
