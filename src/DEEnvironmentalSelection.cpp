#include <memory>
#include <stdexcept>
#include <string>
#include "DEEnvironmentalSelection.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "Problem.h"
#include "Population.h"
#include "Individual.h"
#include "Parameters.h"
#include "cm/BaseControlMechanism.h"

namespace adef {

void DEEnvironmentalSelection::setup(const Configuration& /*config*/,
                                     const PrototypeManager& /*pm*/)
{
}

void DEEnvironmentalSelection::init(std::shared_ptr<Repository> /*repos*/)
{
}

void DEEnvironmentalSelection::select(std::shared_ptr<Repository> repos) const
{
    if (!repos || !repos->parameters() || !repos->population() || !repos->offspring()) {
        throw std::invalid_argument(
            "DEEnvironmentalSelection received an incomplete Repository");
    }

    const auto kind = repos->problem()
                          ? repos->problem()->problem_type()
                          : Problem::MIN;
    (void)Problem::worst_fitness(kind);

    // Call select of parameter f and cr for all individuals
    auto f = repos->parameters()->take_out<std::shared_ptr<BaseControlMechanism>>("f");
    auto cr = repos->parameters()->take_out<std::shared_ptr<BaseControlMechanism>>("cr");

    auto parent = repos->population();
    auto children = repos->offspring();
    auto pop_size = parent->population_size();
    if (pop_size != children->population_size()) {
        throw std::runtime_error("The size of two Population are not equal");
    }
    for (decltype(pop_size) idx = 0; idx < pop_size; ++idx) {
        repos->parameters()->store("target_index", idx);
        f->select(repos);
        cr->select(repos);

        *parent->at(idx) = *select(parent->at(idx), children->at(idx), kind);
    }
}

std::shared_ptr<Individual> DEEnvironmentalSelection::select(
                                    std::shared_ptr<const Individual> lhs,
                                    std::shared_ptr<const Individual> rhs,
                                    Problem::ProblemKind kind) const
{
    if (Problem::is_better_or_equal(kind, rhs->fitness(), lhs->fitness())) {
        return rhs->clone();
    }
    else {
        return lhs->clone();
    }
}

}
