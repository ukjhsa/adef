#ifndef EVOLUTIONARY_STATE_H
#define EVOLUTIONARY_STATE_H

#include <memory>

namespace adef {

class Repository;

/// Interface for components initialized from a shared Repository before an evolutionary run.
class EvolutionaryState
{
public:

    virtual ~EvolutionaryState() = default;

    virtual void init(std::shared_ptr<Repository> repos) = 0;
};

}

#endif
