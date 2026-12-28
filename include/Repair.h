#ifndef REPAIR_H
#define REPAIR_H

#include <memory>
#include <cstddef>
#include "Prototype.h"
#include "EvolutionaryState.h"

namespace adef {

class Repository;
class Individual;
class Problem;

class Repair : public Prototype, public EvolutionaryState
{
public:

    virtual ~Repair() = default;

    std::shared_ptr<Repair> clone() const
    {
        return std::dynamic_pointer_cast<Repair>(clone_impl());
    }

    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override = 0;

    /// Repairs out-of-bounds decision variables in repos->offspring() in place.
    virtual void repair(std::shared_ptr<Repository> repos) const;

    virtual void repair(std::shared_ptr<Individual> individual,
                        std::shared_ptr<const Problem> problem) const;

    virtual void repair_function(std::shared_ptr<Individual> individual,
                                 std::size_t dimension,
                                 std::shared_ptr<const Problem> problem) const = 0;

protected:

    double find_nearest_bound(double gene,
                              std::shared_ptr<const Problem> problem,
                              std::size_t dimension) const;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override = 0;
};

}

#endif
