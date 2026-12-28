#ifndef ENVIRONMENTAL_SELECTION_H
#define ENVIRONMENTAL_SELECTION_H

#include <memory>
#include "Prototype.h"
#include "EvolutionaryState.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;

class EnvironmentalSelection : public Prototype, public EvolutionaryState
{
public:

    virtual ~EnvironmentalSelection() = default;

    std::shared_ptr<EnvironmentalSelection> clone() const
    {
        return std::dynamic_pointer_cast<EnvironmentalSelection>(clone_impl());
    }

    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override = 0;

    virtual void select(std::shared_ptr<Repository> repos) const = 0;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override = 0;
};

}

#endif
