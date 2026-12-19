#include <memory>
#include "cm/cf/func/sf/ImprovedPercentageScoringFunction.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Problem.h"
#include "Individual.h"

namespace adef {

void ImprovedPercentageScoringFunction::setup(const Configuration& /*config*/,
                                              const PrototypeManager& /*pm*/)
{
    problem_kind_ = Problem::MIN;
}

ImprovedPercentageScoringFunction::Score
ImprovedPercentageScoringFunction::calculate_score(
    std::shared_ptr<const Individual> parent,
    std::shared_ptr<const Individual> offspring) const
{
    return Problem::improvement(problem_kind_,
                                parent->fitness(),
                                offspring->fitness());
}

}
