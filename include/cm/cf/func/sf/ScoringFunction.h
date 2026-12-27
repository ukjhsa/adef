#ifndef SCORING_FUNCTION_H
#define SCORING_FUNCTION_H

#include <memory>
#include "Prototype.h"
#include "Problem.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;
class Individual;

/// Abstract interface for scoring parent-offspring fitness outcomes.
class ScoringFunction : public Prototype
{
public:

    using Score = double;

    ScoringFunction() : problem_kind_(Problem::MIN) {}
    ScoringFunction(const ScoringFunction& rhs) = default;
    ScoringFunction& operator=(const ScoringFunction& rhs) = delete;
    virtual ~ScoringFunction() = default;

    std::shared_ptr<ScoringFunction> clone() const
    {
        return std::dynamic_pointer_cast<ScoringFunction>(clone_impl());
    }

    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override = 0;

    /**
    @brief Reads Problem::problem_type() from @p repos when non-null, defaulting to Problem::MIN otherwise.
    @exception std::domain_error if the problem kind is not Problem::MIN or Problem::MAX.
    */
    virtual void init(std::shared_ptr<Repository> repos);

    Problem::ProblemKind problem_kind() const noexcept { return problem_kind_; }

    virtual Score calculate_score(std::shared_ptr<const Individual> parent,
                                  std::shared_ptr<const Individual> offspring) const = 0;

protected:

    Problem::ProblemKind problem_kind_;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override = 0;
};

}

#endif
