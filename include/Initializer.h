#ifndef INITIALIZER_H
#define INITIALIZER_H

#include <memory>
#include "Prototype.h"
#include "EvolutionaryState.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;
class Random;
class Problem;
class Population;
class Individual;

/// Initializes population individuals uniformly within the problem's decision-space bounds.
class Initializer : public Prototype, public EvolutionaryState
{
public:

    virtual ~Initializer() = default;
    Initializer& operator=(const Initializer& rhs) = delete;

    std::shared_ptr<Initializer> clone() const
    {
        return std::dynamic_pointer_cast<Initializer>(clone_impl());
    }

    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override;

    virtual void init(std::shared_ptr<Repository> repos) override;

    virtual void initialize(std::shared_ptr<Repository> repos) const;
    virtual void initialization_function(
                                 std::shared_ptr<const Problem> problem,
                                 std::shared_ptr<Individual> individual) const;

protected:

    std::shared_ptr<Random> random_;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<Initializer>(*this);
    }
};

}

#endif

