#include <cstddef>
#include <memory>
#include <random>
#include "DEBinomial.h"
#include "Random.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "Individual.h"

namespace adef {

namespace {

constexpr double kProbabilityLowerBound = 0.0;
constexpr double kProbabilityUpperBound = 1.0;

}

void DEBinomial::setup(const Configuration&, const PrototypeManager&)
{
}

void DEBinomial::init(std::shared_ptr<Repository> repos)
{
    random_ = repos->random();
}

std::shared_ptr<Individual> DEBinomial::crossover(
    std::shared_ptr<const Individual> mutant_vector,
    std::shared_ptr<const Individual> target_vector,
    double crossover_rate) const
{
    auto trial = target_vector->clone();

    const std::size_t dimension_count = mutant_vector->dimension_of_variable();
    if (dimension_count == 0) {
        return trial;
    }

    const std::size_t guaranteed_mutant_dim = random_->uniform_index(dimension_count);
    std::uniform_real_distribution<> unit_uniform(
        kProbabilityLowerBound, kProbabilityUpperBound);
    for (std::size_t dimension = 0; dimension < dimension_count; ++dimension) {
        const double random_probability = random_->generate(unit_uniform);
        if (random_probability < crossover_rate || dimension == guaranteed_mutant_dim) {
            trial->variables(dimension) = mutant_vector->variables(dimension);
        }
    }
    return trial;
}

}
