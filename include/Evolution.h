#ifndef EVOLUTION_H
#define EVOLUTION_H

#include <memory>
#include "Prototype.h"
#include "EvolutionaryState.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;

/// Executes the evolutionary loop up to a configured generation limit.
/// JSON key: `"max_generation"` (uint).
class Evolution : public Prototype, public EvolutionaryState
{
public:

    Evolution() = default;
    /// Construct with @p max_generation limit (`0` evaluates only the initial population).
    explicit Evolution(unsigned int max_generation);
    Evolution(const Evolution& rhs) = default;
    virtual ~Evolution() = default;
    Evolution& operator=(const Evolution& rhs) = delete;

    std::shared_ptr<Evolution> clone() const
    {
        return std::dynamic_pointer_cast<Evolution>(clone_impl());
    }

    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override;

    virtual void init(std::shared_ptr<Repository> repos) override;

    /// Set the generation limit (`0` evaluates only the initial population).
    void set_max_generation(unsigned int max_generation);
    unsigned int max_generation() const noexcept { return max_generation_; }

    virtual void evolve(std::shared_ptr<Repository> repos) const;

protected:

    virtual bool is_evolve_terminated(std::shared_ptr<const Repository> repos) const;

protected:

    unsigned int max_generation_ = 0;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<Evolution>(*this);
    }
};

}

#endif
