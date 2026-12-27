#ifndef REFLECTIVE_REPAIR_H
#define REFLECTIVE_REPAIR_H

#include <memory>
#include <cstddef>
#include "Repair.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;
class Individual;
class Problem;

/// Repairs out-of-bounds variables by reflecting across the nearest boundary, falling back to clamping if still infeasible.
class ReflectiveRepair : public Repair
{
public:

    std::shared_ptr<ReflectiveRepair> clone() const
    {
        return std::dynamic_pointer_cast<ReflectiveRepair>(clone_impl());
    }

    void setup(const Configuration& config,
               const PrototypeManager& pm) override;

    void init(std::shared_ptr<Repository> repos) override;

    void repair_function(std::shared_ptr<Individual> individual,
                         std::size_t dim,
                         std::shared_ptr<const Problem> problem) const override;

private:

    void clamp_to_nearest_bound(std::shared_ptr<Individual> individual,
                                std::size_t dimension,
                                std::shared_ptr<const Problem> problem) const;

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<ReflectiveRepair>(*this);
    }
};

}

#endif
