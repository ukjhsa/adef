#include <memory>
#include "Evolution.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "Initializer.h"
#include "Evaluator.h"
#include "Reproduction.h"
#include "EnvironmentalSelection.h"
#include "Problem.h"
#include "Population.h"
#include "Statistics.h"
#include "Parameters.h"

namespace adef {

namespace {

void initialize_and_evaluate_population(const std::shared_ptr<Repository>& repos)
{
    repos->initializer()->initialize(repos);
    repos->evaluator()->evaluate(repos->population(),
                                 repos->problem(),
                                 repos->statistics());
    repos->statistics()->take_statistics(repos);
}

void consolidate_parameter_control_feedback(const std::shared_ptr<Repository>& repos)
{
    if (repos->population()->population_size() > 0) {
        repos->consolidate_control_mechanisms();
    }
}

void run_single_generation(const std::shared_ptr<Repository>& repos,
                           unsigned int generation)
{
    repos->parameters()->store("generation", generation);
    repos->reproduction()->reproduce(repos);
    repos->evaluator()->evaluate(repos->offspring(),
                                 repos->problem(),
                                 repos->statistics());
    repos->statistics()->post_reproduction_statistic(repos);
    repos->environmental_selection()->select(repos);
    consolidate_parameter_control_feedback(repos);
    repos->statistics()->take_statistics(repos);
}

}

Evolution::Evolution(unsigned int max_generation) :
    max_generation_(max_generation)
{
}

void Evolution::setup(const Configuration& config, const PrototypeManager&)
{
    max_generation_ = config.get_uint_value("max_generation");
}

void Evolution::set_max_generation(unsigned int max_generation)
{
    max_generation_ = max_generation;
}

void Evolution::init(std::shared_ptr<Repository>)
{
}

void Evolution::evolve(std::shared_ptr<Repository> repos) const
{
    initialize_and_evaluate_population(repos);

    for (unsigned int generation = 1;
         generation <= max_generation_ && !is_evolve_terminated(repos);
         ++generation) {
        run_single_generation(repos, generation);
    }
}

bool Evolution::is_evolve_terminated(std::shared_ptr<const Repository> repos) const
{
    return repos->statistics()->is_evolve_success(repos);
}

}
