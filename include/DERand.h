#ifndef DE_RAND_H
#define DE_RAND_H

#include <cstddef>
#include <memory>
#include <vector>
#include "DEVariantX.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Individual;
class Population;

/// Selects a randomly sampled individual as the DE mutation base vector (DE/rand/y/z).
class DERand : public DEVariantX
{
public:

    std::shared_ptr<DERand> clone() const
    {
        return std::dynamic_pointer_cast<DERand>(clone_impl());
    }

    void setup(const Configuration& config,
               const PrototypeManager& pm) override;

    unsigned int number_of_indexes() const override;

    std::shared_ptr<Individual> base_vector(
        std::size_t target_index,
        const std::vector<std::size_t>& random_indexes,
        std::shared_ptr<const Population> population) const override;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<DERand>(*this);
    }
};

}

#endif
