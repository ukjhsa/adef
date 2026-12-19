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

/**
@brief ScoringFunction is the abstract base class of calculating score.

@par The configuration
ScoringFunction has no extra configurations.@n
See setup() for the details.
*/
class ScoringFunction : public Prototype
{
public:

/// The type of score
    using Score = double;

    ScoringFunction() : problem_kind_(Problem::MIN) {}
    ScoringFunction(const ScoringFunction& rhs) = default;
    ScoringFunction& operator=(const ScoringFunction& rhs) = delete;
    virtual ~ScoringFunction() = default;

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<ScoringFunction> clone() const
    {
        return std::dynamic_pointer_cast<ScoringFunction>(clone_impl());
    }
/**
@brief Set up the internal states.

If @em SomeThing is @em Class which is derived from ScoringFunction,@n
its configuration should be
- JSON configuration
@code
"SomeThing": {
    "classname" : "Class"
}
@endcode
.
*/
    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override = 0;
/**
@brief Initialize direction-aware state from @p repos.

Reads Problem::problem_type() when @p repos and @c repos->problem() are
non-null, defaulting to Problem::MIN otherwise.
*/
    virtual void init(std::shared_ptr<Repository> repos);
/**
@brief Return the configured optimization direction.
*/
    Problem::ProblemKind problem_kind() const noexcept { return problem_kind_; }
/**
@brief Calculate the score by the given function.
*/
    virtual Score calculate_score(std::shared_ptr<const Individual> parent,
                                  std::shared_ptr<const Individual> offspring) const = 0;

protected:

/// The optimization direction used when scoring parent/offspring pairs.
    Problem::ProblemKind problem_kind_;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override = 0;
};

}

#endif // SCORING_FUNCTION_H
