#ifndef DE_REPRODUCTION_H
#define DE_REPRODUCTION_H

#include <memory>
#include "Reproduction.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;

/// Reproduces DE offspring by running mutation, crossover, and repair in sequence.
class DEReproduction : public Reproduction
{
public:

    std::shared_ptr<DEReproduction> clone() const
    {
        return std::dynamic_pointer_cast<DEReproduction>(clone_impl());
    }

    void setup(const Configuration& config,
               const PrototypeManager& pm) override;

    void init(std::shared_ptr<Repository> repos) override;

    void reproduce(std::shared_ptr<Repository> repos) const override;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<DEReproduction>(*this);
    }
};

}

#endif
