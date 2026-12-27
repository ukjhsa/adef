#ifndef DE_BINOMIAL_H
#define DE_BINOMIAL_H

#include <memory>
#include "DEVariantZ.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;
class Individual;
class Random;

/// Binomial DE crossover (DE/x/y/bin).
class DEBinomial : public DEVariantZ
{
public:

    std::shared_ptr<DEBinomial> clone() const
    {
        return std::dynamic_pointer_cast<DEBinomial>(clone_impl());
    }

    void setup(const Configuration& config,
               const PrototypeManager& pm) override;

    void init(std::shared_ptr<Repository> repos) override;

    std::shared_ptr<Individual> crossover(
        std::shared_ptr<const Individual> mutant_vector,
        std::shared_ptr<const Individual> target_vector,
        double crossover_rate) const override;

protected:

    std::shared_ptr<Random> random_;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<DEBinomial>(*this);
    }
};

}

#endif
