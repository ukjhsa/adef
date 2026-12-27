#ifndef EXPERIMENT_H
#define EXPERIMENT_H

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "Prototype.h"

namespace adef {

class Random;
class ExperimentalStatistics;
class Repository;
class Configuration;
class PrototypeManager;

/**
@brief Experiment represents a experiment which contains the number of runs
and informations of the algorithm.

Experiment contains one repository and some experimental information
likes the number of runs.

@par The configuration
Experiment has extra configurations:
- member
    - name: "number_of_runs"
    - value: <tt>unsigned int</tt>
- member (optional)
    - name: "Random"
    - value: object configurations which represents Random. When omitted, a
      default auto-seeded Random instance is created.
- member
    - name: "ExperimentalStatistics"
    - value: object configurations which represents ExperimentalStatistics.
- member
    - name: "Repository"
    - value: object configurations which represents Repository.
.
See setup() for the details.

@sa See System and Repository for the content.
*/
class Experiment : public Prototype
{
public:

/**
@brief Aggregate configuration for direct C++ construction of Experiment.

All provided non-null @c std::shared_ptr components are stored directly without
cloning. When @c random is null, a default auto-seeded Random is created
(matching omitted @c "Random" in JSON). When @c statistics is null, a default
ExperimentalStatistics is created. @c repository is required and fails fast
with @c std::invalid_argument when null. When @c name is @c std::nullopt,
name() and output filename prefixes derive dynamically from
@c repository->algorithm_name() + "_" + repository->problem()->name().
*/
    struct Config
    {
        unsigned int number_of_runs = 0;
        std::shared_ptr<Random> random;
        std::shared_ptr<ExperimentalStatistics> statistics;
        std::shared_ptr<Repository> repository;
        std::optional<std::string> name;
    };

    Experiment();
/**
@brief Construct an Experiment directly from a Config aggregate.
@param config Configuration supplying run count, components, and optional name override.
@exception std::invalid_argument if @c config.repository is null.
*/
    explicit Experiment(Config config);
    Experiment(const Experiment& rhs);
    virtual ~Experiment() = default;
    Experiment& operator=(const Experiment& rhs) = delete;

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<Experiment> clone() const
    {
        return std::dynamic_pointer_cast<Experiment>(clone_impl());
    }
/**
@brief Set up the internal states.

The name of this experiment sets to the concatenation of
algorithm name and problem name.

If Experiment has the following configuration:
- number_of_runs: 30
.
its configuration should be
- JSON configuration
@code
{
    "classname" : "Experiment",
    "number_of_runs" : 30,
    "ExperimentalStatistics" : {
        ...skip...
    },
    "Repository" : {
        ...skip...
    }
}
@endcode
.
*/
    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override;

/**
@brief Execute the algorithm.

It calls Evolution::evolve() to execute the algorithm.
After finishing all of runs, it outputs the statistics of entire runs using
the current name() as filename prefix.
@exception std::logic_error if random(), statistics(), or repository() is null
           (or if the cloned Repository fails init() due to missing components).
*/
    virtual void run();

/**
@brief Set the number of independent runs to execute.
*/
    void set_number_of_runs(unsigned int number_of_runs);
/**
@brief Replace the Random generator, storing @p random directly without cloning.
@exception std::invalid_argument if @p random is null (preserving prior state).
*/
    void set_random(std::shared_ptr<Random> random);
/**
@brief Replace ExperimentalStatistics, storing @p statistics directly without cloning.
@exception std::invalid_argument if @p statistics is null (preserving prior state).
*/
    void set_statistics(std::shared_ptr<ExperimentalStatistics> statistics);
/**
@brief Replace Repository, storing @p repository directly without cloning.
@exception std::invalid_argument if @p repository is null (preserving prior state).
*/
    void set_repository(std::shared_ptr<Repository> repository);
/**
@brief Set an explicit output filename prefix override until clear_name() or setup() is called.
*/
    void set_name(std::string name);
/**
@brief Clear any explicit name override so name() derives dynamically from Repository.
*/
    void clear_name();

/**
@brief Return the effective experiment name / output filename prefix.

Returns the explicit override when set via Config::name or set_name();
otherwise dynamically derives @c repository()->algorithm_name() + "_" +
repository()->problem()->name() when both are available (or falls back to
the default name @c "experiment").
*/
    std::string name() const;
/**
@brief Return the configured number of runs.
*/
    unsigned int number_of_runs() const noexcept { return number_of_runs_; }
/**
@brief Return the random mechanism.
*/
    std::shared_ptr<Random> random() noexcept {
        return random_;
    }
/**
@brief Return the random mechanism.
*/
    std::shared_ptr<const Random> random() const noexcept {
        return random_;
    }
/**
@brief Return the effective per-run seeds used during the most recent run().
*/
    const std::vector<std::uint32_t>& run_seeds() const noexcept {
        return run_seeds_;
    }
/**
@brief Return the statistics.
*/
    std::shared_ptr<ExperimentalStatistics> statistics() noexcept {
        return statistics_;
    }
/**
@brief Return the statistics.
*/
    std::shared_ptr<const ExperimentalStatistics> statistics() const noexcept {
        return statistics_;
    }
/**
@brief Return the repository.
*/
    std::shared_ptr<Repository> repository() noexcept { return repository_; }
/**
@brief Return the repository.
*/
    std::shared_ptr<const Repository> repository() const noexcept { return repository_; }

protected:

/**
@brief The name of the experiment.
*/
    std::string name_;
/**
@brief The number of runs.
*/
    unsigned int number_of_runs_;
/**
@brief The random mechanism on current experiment.
*/
    std::shared_ptr<Random> random_;
/**
@brief Effective per-run seeds derived during run().
*/
    std::vector<std::uint32_t> run_seeds_;
/**
@brief The statistics on the experimental level.
*/
    std::shared_ptr<ExperimentalStatistics> statistics_;
/**
@brief The repository contained by the experiment.
*/
    std::shared_ptr<Repository> repository_;

private:

    void sync_cached_name();

    std::optional<std::string> explicit_name_;

    virtual std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<Experiment>(*this);
    }
};

}

#endif // EXPERIMENT_H
