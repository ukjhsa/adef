#include <cstddef>
#include <memory>
#include "BoundedRepair.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "Individual.h"
#include "Problem.h"

namespace adef {

void BoundedRepair::setup(const Configuration&, const PrototypeManager&)
{
}

void BoundedRepair::init(std::shared_ptr<Repository>)
{
}

void BoundedRepair::repair_function(std::shared_ptr<Individual> individual,
                                    std::size_t dimension,
                                    std::shared_ptr<const Problem> problem) const
{
    const double infeasible_value = individual->variables(dimension);
    individual->variables(dimension) =
        Repair::find_nearest_bound(infeasible_value, problem, dimension);
}

}
