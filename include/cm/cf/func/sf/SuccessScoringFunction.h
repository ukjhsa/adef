#ifndef SUCCESS_SCORING_FUNCTION_H
#define SUCCESS_SCORING_FUNCTION_H

#include <memory>
#include "ScoringFunction.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Individual;

/**
@brief Scores 1 when offspring fitness is better than or equal to parent fitness
under Problem::problem_type() (defaulting to Problem::MIN before init()), and 0 otherwise.
*/
class SuccessScoringFunction : public ScoringFunction
{
public:

    using Score = typename ScoringFunction::Score;

    std::shared_ptr<SuccessScoringFunction> clone() const
    {
        return std::dynamic_pointer_cast<SuccessScoringFunction>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override;

    Score calculate_score(std::shared_ptr<const Individual> parent,
        std::shared_ptr<const Individual> offspring) const override;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<SuccessScoringFunction>(*this);
    }
};

}

#endif
