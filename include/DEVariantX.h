#ifndef DE_VARIANT_X_H
#define DE_VARIANT_X_H

#include <memory>
#include <cstddef>
#include <vector>
#include "Prototype.h"

namespace adef {

class Individual;
class Population;

/// Strategy interface for selecting the DE mutation base vector (the 'x' in DE/x/y/z).
class DEVariantX : public Prototype
{
public:

    virtual ~DEVariantX() = default;

    std::shared_ptr<DEVariantX> clone() const
    {
        return std::dynamic_pointer_cast<DEVariantX>(clone_impl());
    }

    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override = 0;

    virtual unsigned int number_of_indexes() const = 0;

    virtual std::shared_ptr<Individual> base_vector(
        std::size_t target_index,
        const std::vector<std::size_t>& random_indexes,
        std::shared_ptr<const Population> population) const = 0;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override = 0;
};

}

#endif
