#include <memory>
#include <random>
#include <utility>
#include "Initializer.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "Random.h"
#include "Problem.h"
#include "Population.h"
#include "Individual.h"

namespace adef {

void Initializer::setup(const Configuration&, const PrototypeManager&)
{
}

void Initializer::init(std::shared_ptr<Repository> repos)
{
    random_ = repos->random();
}

void Initializer::initialize(std::shared_ptr<Repository> repos) const
{
    const auto problem = repos->problem();
    repos->population()->apply_to_each_individual(
        [this, &problem](std::shared_ptr<Individual> individual) {
            initialization_function(problem, std::move(individual));
        });
}

void Initializer::initialization_function(
                                  std::shared_ptr<const Problem> problem,
                                  std::shared_ptr<Individual> individual) const
{
    const unsigned int dimension_count = problem->dimension_of_decision_space();
    for (unsigned int dimension = 0; dimension < dimension_count; ++dimension) {
        std::uniform_real_distribution<> distribution(
            problem->lower_bound_of_decision_space(dimension),
            problem->upper_bound_of_decision_space(dimension));
        individual->variables(dimension) = random_->generate(distribution);
    }
}

}
