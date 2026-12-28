#ifndef IMPROVED_PERCENTAGE_SCORING_FUNCTION_H
#define IMPROVED_PERCENTAGE_SCORING_FUNCTION_H

#include <memory>
#include "ScoringFunction.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Individual;

/**
@brief Scores signed fitness improvement of offspring over parent under
Problem::problem_type() (parent - offspring for MIN, offspring - parent for MAX;
defaults to Problem::MIN before init()).
*/
class ImprovedPercentageScoringFunction : public ScoringFunction
{
public:

    using Score = typename ScoringFunction::Score;

    std::shared_ptr<ImprovedPercentageScoringFunction> clone() const
    {
        return std::dynamic_pointer_cast<ImprovedPercentageScoringFunction>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override;

    Score calculate_score(std::shared_ptr<const Individual> parent,
                          std::shared_ptr<const Individual> offspring) const override;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<ImprovedPercentageScoringFunction>(*this);
    }
};

}

#endif
