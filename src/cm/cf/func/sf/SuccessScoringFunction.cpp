#include <memory>
#include "cm/cf/func/sf/SuccessScoringFunction.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Problem.h"
#include "Individual.h"

namespace adef {

namespace {

constexpr SuccessScoringFunction::Score kSuccessScore = 1;
constexpr SuccessScoringFunction::Score kFailureScore = 0;

}

void SuccessScoringFunction::setup(const Configuration&,
                                   const PrototypeManager&)
{
    problem_kind_ = Problem::MIN;
}

SuccessScoringFunction::Score SuccessScoringFunction::calculate_score(
    std::shared_ptr<const Individual> parent,
    std::shared_ptr<const Individual> offspring) const
{
    const bool succeeded = Problem::is_better_or_equal(
        problem_kind_, offspring->fitness(), parent->fitness());
    return succeeded ? kSuccessScore : kFailureScore;
}

}
