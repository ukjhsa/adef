#include <memory>
#include <random>
#include <stdexcept>
#include "problem/basic/QuarticFunctionWithNoise.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Individual.h"
#include "Random.h"

namespace adef {

namespace {

constexpr Problem::Object kNoiseLowerBound = 0.0;
constexpr Problem::Object kNoiseUpperBound = 1.0;

}

QuarticFunctionWithNoise::QuarticFunctionWithNoise() :
    Problem("Quartic Function with Noise")
{
    configure(kDefaultDimension);
}

QuarticFunctionWithNoise::QuarticFunctionWithNoise(unsigned int dim) :
    Problem("Quartic Function with Noise")
{
    configure(dim);
}

void QuarticFunctionWithNoise::set_dimension_of_decision_space(unsigned int dim)
{
    configure(dim);
}

void QuarticFunctionWithNoise::configure(unsigned int dimension)
{
    if (dimension == 0) {
        throw std::invalid_argument(
            "QuarticFunctionWithNoise dimension_of_decision_space must be greater than 0.");
    }
    set_decision_space(dimension, kLowerBound, kUpperBound);
    set_problem_kind(MIN);
    dimension_of_objective_space_ = kObjectiveDimension;
    set_optimal_solution(kOptimalSolution);
}

void QuarticFunctionWithNoise::setup(const Configuration& config, const PrototypeManager& pm)
{
    (void)pm;

    const auto dimension_config = config.get_config("dimension_of_decision_space");
    const unsigned int dimension = dimension_config.is_null()
                                       ? kDefaultDimension
                                       : dimension_config.get_uint_value();

    configure(dimension);
}

void QuarticFunctionWithNoise::evaluation_function(std::shared_ptr<Individual> individual) const
{
    Object objective = 0.0;
    for (unsigned int dimension = 0; dimension < dimension_of_decision_space_; ++dimension) {
        const Object variable = individual->variables(dimension);
        objective += (dimension + 1.0) * variable * variable * variable * variable;
    }
    std::uniform_real_distribution<> noise_distribution(kNoiseLowerBound, kNoiseUpperBound);
    objective += random_->generate(noise_distribution);

    individual->objectives() = objective;
    individual->set_fitness_value(objective);
}

}
