#ifndef EVALUATOR_H
#define EVALUATOR_H

#include <memory>
#include "Prototype.h"
#include "EvolutionaryState.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;
class Problem;
class Population;
class Statistics;

/// Evaluates every individual in a population against a problem and updates evaluation statistics.
class Evaluator : public Prototype, public EvolutionaryState
{
public:

    Evaluator() = default;
    Evaluator(const Evaluator& rhs) = default;
    virtual ~Evaluator() = default;
    Evaluator& operator=(const Evaluator& rhs) = delete;

    std::shared_ptr<Evaluator> clone() const
    {
        return std::dynamic_pointer_cast<Evaluator>(clone_impl());
    }

    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override;

    virtual void init(std::shared_ptr<Repository> repos) override;

    virtual void evaluate(std::shared_ptr<Population> pop,
                          std::shared_ptr<const Problem> problem,
                          std::shared_ptr<Statistics> statistics) const;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<Evaluator>(*this);
    }
};

}

#endif
