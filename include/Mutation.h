#ifndef MUTATION_H
#define MUTATION_H

#include <memory>
#include "Prototype.h"
#include "EvolutionaryState.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;

class Mutation : public Prototype, public EvolutionaryState
{
public:

    virtual ~Mutation() = default;
    Mutation& operator=(const Mutation& rhs) = delete;

    std::shared_ptr<Mutation> clone() const
    {
        return std::dynamic_pointer_cast<Mutation>(clone_impl());
    }

    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override = 0;

    virtual void mutate(std::shared_ptr<Repository> repos) const = 0;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override = 0;
};

}

#endif

