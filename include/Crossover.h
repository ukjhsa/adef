#ifndef CROSSOVER_H
#define CROSSOVER_H

#include <memory>
#include "Prototype.h"
#include "EvolutionaryState.h"

namespace adef {

class Repository;

class Crossover : public Prototype, public EvolutionaryState
{
public:

    virtual ~Crossover() = default;
    Crossover& operator=(const Crossover& rhs) = delete;

    std::shared_ptr<Crossover> clone() const
    {
        return std::dynamic_pointer_cast<Crossover>(clone_impl());
    }

    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override = 0;

    virtual void crossover(std::shared_ptr<Repository> repos) const = 0;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override = 0;
};

}

#endif
