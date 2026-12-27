#ifndef DE_VARIANT_Z_H
#define DE_VARIANT_Z_H

#include <memory>
#include "Prototype.h"

namespace adef {

class Individual;
class Repository;

/// Strategy interface for DE crossover (the 'z' in DE/x/y/z).
class DEVariantZ : public Prototype
{
public:

    virtual ~DEVariantZ() = default;

    std::shared_ptr<DEVariantZ> clone() const
    {
        return std::dynamic_pointer_cast<DEVariantZ>(clone_impl());
    }

    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override = 0;

    virtual void init(std::shared_ptr<Repository> repos) = 0;

    virtual std::shared_ptr<Individual> crossover(
        std::shared_ptr<const Individual> mutant_vector,
        std::shared_ptr<const Individual> target_vector,
        double crossover_rate) const = 0;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override = 0;
};

}

#endif
