#ifndef POPULATION_H
#define POPULATION_H

#include <memory>
#include <vector>
#include <cstddef>
#include <functional>
#include <ostream>
#include "Prototype.h"
#include "EvolutionaryState.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;
class Individual;

/// Collection of Individual instances.
/// JSON keys: `"population_size"` (uint), `"Individual"` (Prototype object).
class Population : public Prototype, public EvolutionaryState
{
public:

    Population() = default;
    /// Construct @p size independent clones of @p prototype (or default Individuals when null).
    explicit Population(std::size_t size,
                        std::shared_ptr<const Individual> prototype = nullptr);
    /// Store @p individuals directly without cloning.
    /// @exception std::invalid_argument if any element is null.
    explicit Population(std::vector<std::shared_ptr<Individual>> individuals);
    Population(const Population& rhs);
    virtual ~Population() = default;
    Population& operator=(const Population& rhs) = delete;

    std::shared_ptr<Population> clone() const
    {
        return std::dynamic_pointer_cast<Population>(clone_impl());
    }

    /// @exception std::invalid_argument if configured `"Individual"` does not derive from Individual.
    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override;

    virtual void init(std::shared_ptr<Repository> repos) override;

    /// Return a new Population with each Individual replaced by its empty_clone().
    std::shared_ptr<Population> empty_clone() const;
    void replace(std::shared_ptr<const Population> rhs);
    /// Replace with @p size independent clones of @p prototype (or default Individuals when null).
    void set_individuals(std::size_t size,
                         std::shared_ptr<const Individual> prototype = nullptr);
    /// Replace with @p individuals stored directly without cloning (preserves prior state on error).
    /// @exception std::invalid_argument if any element is null.
    void set_individuals(std::vector<std::shared_ptr<Individual>> individuals);

    void apply_to_each_individual(
            std::function<void(std::shared_ptr<Individual>)> func);
    std::size_t population_size() const { return individuals_.size(); }
    std::shared_ptr<Individual> at(std::size_t index);
    std::shared_ptr<const Individual> at(std::size_t index) const;
    std::shared_ptr<Individual> operator[](std::size_t index);
    std::shared_ptr<const Individual> operator[](std::size_t index) const;

    void print(std::ostream& os) const;

protected:

    std::vector<std::shared_ptr<Individual>> individuals_;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<Population>(*this);
    }
};

}

#endif
