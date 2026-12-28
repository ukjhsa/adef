#include <memory>
#include "cm/cf/func/sf/ScoringFunction.h"
#include "Repository.h"
#include "Problem.h"

namespace adef {

namespace {

void validate_problem_kind(Problem::ProblemKind kind)
{
    (void)Problem::worst_fitness(kind);
}

}

void ScoringFunction::init(std::shared_ptr<Repository> repos)
{
    const auto kind = (repos && repos->problem())
                          ? repos->problem()->problem_type()
                          : Problem::MIN;
    validate_problem_kind(kind);
    problem_kind_ = kind;
}

}
