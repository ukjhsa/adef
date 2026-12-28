#include <memory>
#include "Evaluator.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "Problem.h"
#include "Population.h"
#include "Statistics.h"

namespace adef {

void Evaluator::setup(const Configuration&, const PrototypeManager&)
{
}

void Evaluator::init(std::shared_ptr<Repository>)
{
}

void Evaluator::evaluate(std::shared_ptr<Population> pop,
                         std::shared_ptr<const Problem> problem,
                         std::shared_ptr<Statistics> statistics) const
{
    const auto population_size = pop->population_size();
    for (std::size_t index = 0; index < population_size; ++index) {
        problem->evaluate(pop->at(index));
        statistics->increase_number_of_fitness_evaluations();
    }
}

}
