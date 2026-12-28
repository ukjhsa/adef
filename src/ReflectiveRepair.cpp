#include <cmath>
#include <cstddef>
#include <memory>
#include <stdexcept>
#include "ReflectiveRepair.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "Individual.h"
#include "Problem.h"

namespace adef {

namespace {

double reflect_across_bound(double value, double nearest_bound)
{
    const double distance_from_bound = std::abs(value - nearest_bound);
    if (value < nearest_bound) {
        return nearest_bound + distance_from_bound;
    }
    if (value > nearest_bound) {
        return nearest_bound - distance_from_bound;
    }
    throw std::logic_error("repair_function error");
}

}

void ReflectiveRepair::setup(const Configuration&, const PrototypeManager&)
{
}

void ReflectiveRepair::init(std::shared_ptr<Repository>)
{
}

void ReflectiveRepair::repair_function(
    std::shared_ptr<Individual> individual,
    std::size_t dimension,
    std::shared_ptr<const Problem> problem) const
{
    const double infeasible_value = individual->variables(dimension);
    const double nearest_bound =
        Repair::find_nearest_bound(infeasible_value, problem, dimension);

    individual->variables(dimension) =
        reflect_across_bound(infeasible_value, nearest_bound);

    if (!individual->is_valid(dimension, problem)) {
        clamp_to_nearest_bound(individual, dimension, problem);
    }
}

void ReflectiveRepair::clamp_to_nearest_bound(
    std::shared_ptr<Individual> individual,
    std::size_t dimension,
    std::shared_ptr<const Problem> problem) const
{
    const double reflected_value = individual->variables(dimension);
    individual->variables(dimension) =
        Repair::find_nearest_bound(reflected_value, problem, dimension);
}

}
