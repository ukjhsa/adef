#include <memory>
#include <random>
#include <stdexcept>
#include "problem/basic/QuarticFunctionWithNoise.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Individual.h"
#include "Random.h"

namespace adef {

QuarticFunctionWithNoise::QuarticFunctionWithNoise() :
    Problem("Quartic Function with Noise")
{
    configure(30);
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

void QuarticFunctionWithNoise::configure(unsigned int dim)
{
    if (dim == 0) {
        throw std::invalid_argument(
            "QuarticFunctionWithNoise dimension_of_decision_space must be greater than 0.");
    }
    set_decision_space(dim, -1.28, 1.28);
    set_problem_kind(MIN);
    dimension_of_objective_space_ = 1;
    set_optimal_solution(0.0);
}

void QuarticFunctionWithNoise::setup(const Configuration& config, const PrototypeManager& pm)
{
    (void)pm;

    auto dim_ds_config = config.get_config("dimension_of_decision_space");
    const unsigned int parsed_dim = dim_ds_config.is_null() ?
        30 : dim_ds_config.get_uint_value();

    configure(parsed_dim);
}

void QuarticFunctionWithNoise::evaluation_function(std::shared_ptr<Individual> individual) const
{
    Object sum = 0.0;
    for (unsigned int idx = 0; idx < dimension_of_decision_space_; ++idx) {

        Object temp = individual->variables(idx);
        sum += (idx + 1.0) * temp * temp * temp * temp;
    }
    std::uniform_real_distribution<> uniform(0.0, 1.0);
    sum += random_->generate(uniform);

    individual->objectives() = sum;
    individual->set_fitness_value(sum);
}

}