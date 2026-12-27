#include <cstddef>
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

namespace {

constexpr const char* kFParameterKey = "f";
constexpr const char* kCrParameterKey = "cr";
constexpr const char* kTargetIndexParameterKey = "target_index";

Problem::ProblemKind resolve_and_validate_problem_kind(const Repository& repos)
{
    const auto kind = repos.problem()
                          ? repos.problem()->problem_type()
                          : Problem::MIN;
    (void)Problem::worst_fitness(kind);
    return kind;
}

void notify_parameter_mechanisms_for_selection(
    const std::shared_ptr<Repository>& repos,
    BaseControlMechanism& f_mechanism,
    BaseControlMechanism& cr_mechanism,
    std::size_t target_index)
{
    repos->parameters()->store(kTargetIndexParameterKey, target_index);
    f_mechanism.select(repos);
    cr_mechanism.select(repos);
}

}

void DEEnvironmentalSelection::setup(const Configuration&,
                                     const PrototypeManager&)
{
}

void DEEnvironmentalSelection::init(std::shared_ptr<Repository>)
{
}

void DEEnvironmentalSelection::select(std::shared_ptr<Repository> repos) const
{
    if (!repos || !repos->parameters() || !repos->population() || !repos->offspring()) {
        throw std::invalid_argument(
            "DEEnvironmentalSelection received an incomplete Repository");
    }

    const auto kind = resolve_and_validate_problem_kind(*repos);

    auto f_mechanism =
        repos->parameters()->take_out<std::shared_ptr<BaseControlMechanism>>(
            kFParameterKey);
    auto cr_mechanism =
        repos->parameters()->take_out<std::shared_ptr<BaseControlMechanism>>(
            kCrParameterKey);

    auto parents = repos->population();
    auto offspring = repos->offspring();
    const auto population_size = parents->population_size();
    if (population_size != offspring->population_size()) {
        throw std::runtime_error("The size of two Population are not equal");
    }

    for (std::size_t target_index = 0;
         target_index < population_size;
         ++target_index) {
        notify_parameter_mechanisms_for_selection(
            repos, *f_mechanism, *cr_mechanism, target_index);

        *parents->at(target_index) = *select(
            parents->at(target_index), offspring->at(target_index), kind);
    }
}

std::shared_ptr<Individual> DEEnvironmentalSelection::select(
    std::shared_ptr<const Individual> parent,
    std::shared_ptr<const Individual> offspring,
    Problem::ProblemKind kind) const
{
    if (Problem::is_better_or_equal(kind, offspring->fitness(), parent->fitness())) {
        return offspring->clone();
    }
    return parent->clone();
}

}
