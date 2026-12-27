#include <cstddef>
#include <memory>
#include <stdexcept>
#include "Repair.h"
#include "Repository.h"
#include "Population.h"
#include "Individual.h"
#include "Problem.h"

namespace adef {

void Repair::repair(std::shared_ptr<Repository> repos) const
{
    auto offspring = repos->offspring();
    const auto population_size = offspring->population_size();
    for (std::size_t individual_index = 0;
         individual_index < population_size;
         ++individual_index) {
        repair(offspring->at(individual_index), repos->problem());
    }
}

void Repair::repair(std::shared_ptr<Individual> individual,
                    std::shared_ptr<const Problem> problem) const
{
    const auto dimension_count = problem->dimension_of_decision_space();
    for (std::size_t dimension = 0; dimension < dimension_count; ++dimension) {
        if (!individual->is_valid(dimension, problem)) {
            repair_function(individual, dimension, problem);
        }
    }
}

double Repair::find_nearest_bound(double gene,
                                  std::shared_ptr<const Problem> problem,
                                  std::size_t dimension) const
{
    const double lower_bound = problem->lower_bound_of_decision_space(dimension);
    const double upper_bound = problem->upper_bound_of_decision_space(dimension);

    if (gene < lower_bound) {
        return lower_bound;
    }
    if (gene > upper_bound) {
        return upper_bound;
    }
    throw std::logic_error("find_nearest_bound error");
}

}
