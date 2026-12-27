#ifndef REPRODUCTION_H
#define REPRODUCTION_H

#include <memory>
#include "Prototype.h"
#include "EvolutionaryState.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;

class Reproduction : public Prototype, public EvolutionaryState
{
public:

    virtual ~Reproduction() = default;

    std::shared_ptr<Reproduction> clone() const
    {
        return std::dynamic_pointer_cast<Reproduction>(clone_impl());
    }

    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override = 0;

    virtual void reproduce(std::shared_ptr<Repository> repos) const = 0;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override = 0;
};

}

#endif
