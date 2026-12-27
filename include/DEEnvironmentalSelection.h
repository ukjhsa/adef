#ifndef DE_ENVIRONMENTAL_SELECTION_H
#define DE_ENVIRONMENTAL_SELECTION_H

#include <memory>
#include "EnvironmentalSelection.h"
#include "Problem.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;
class Population;
class Individual;

/**
@brief Pairwise DE survivor selection between parents and offspring.

select() retrieves @c "f" and @c "cr" ControlMechanisms from
Repository::parameters(), stores @c "target_index" per individual, and invokes
their select() hooks before replacing parents with better-or-equal offspring.
*/
class DEEnvironmentalSelection : public EnvironmentalSelection
{
public:

    std::shared_ptr<DEEnvironmentalSelection> clone() const
    {
        return std::dynamic_pointer_cast<DEEnvironmentalSelection>(clone_impl());
    }

    void setup(const Configuration& config,
               const PrototypeManager& pm) override;

    void init(std::shared_ptr<Repository> repos) override;

    void select(std::shared_ptr<Repository> repos) const override;

private:

    std::shared_ptr<Individual> select(
        std::shared_ptr<const Individual> lhs,
        std::shared_ptr<const Individual> rhs,
        Problem::ProblemKind kind) const;

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<DEEnvironmentalSelection>(*this);
    }
};

}

#endif
