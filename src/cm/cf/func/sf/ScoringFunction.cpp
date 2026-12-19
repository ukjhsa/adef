#include <memory>
#include "cm/cf/func/sf/ScoringFunction.h"
#include "Repository.h"
#include "Problem.h"

namespace adef {

void ScoringFunction::init(std::shared_ptr<Repository> repos)
{
    const auto kind = (repos && repos->problem())
                          ? repos->problem()->problem_type()
                          : Problem::MIN;
    (void)Problem::worst_fitness(kind);
    problem_kind_ = kind;
}

}
