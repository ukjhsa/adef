#include <memory>
#include "DEReproduction.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "Mutation.h"
#include "Crossover.h"
#include "Repair.h"

namespace adef {

namespace {

void generate_trial_offspring(const std::shared_ptr<Repository>& repos)
{
    auto read_only_scope = repos->enter_read_only_population_scope();
    repos->mutation()->mutate(repos);
    repos->crossover()->crossover(repos);
}

}

void DEReproduction::setup(const Configuration&, const PrototypeManager&)
{
}

void DEReproduction::init(std::shared_ptr<Repository>)
{
}

void DEReproduction::reproduce(std::shared_ptr<Repository> repos) const
{
    generate_trial_offspring(repos);
    repos->repair()->repair(repos);
}

}
