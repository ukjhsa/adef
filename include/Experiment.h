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
@brief Executes repeated independent evolutionary runs and aggregates statistics.

JSON keys: `"number_of_runs"` (uint), `"Random"` (optional, defaults to an
auto-seeded Random), `"ExperimentalStatistics"`, `"Repository"`.
*/
class Experiment : public Prototype
{
public:

    /**
    @brief Direct C++ construction aggregate.

    Non-null component pointers are stored directly without cloning. Null
    @c random defaults to an auto-seeded Random; null @c statistics defaults to
    ExperimentalStatistics; @c repository is required. When @c name is
    @c std::nullopt, name() derives from
    `repository->algorithm_name() + "_" + repository->problem()->name()`.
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
    /// @exception std::invalid_argument if @c config.repository is null.
    explicit Experiment(Config config);
    Experiment(const Experiment& rhs);
    virtual ~Experiment() = default;
    Experiment& operator=(const Experiment& rhs) = delete;

    std::shared_ptr<Experiment> clone() const
    {
        return std::dynamic_pointer_cast<Experiment>(clone_impl());
    }

    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override;

    /// Execute all runs and write run-level and aggregate CSV outputs prefixed by name().
    /// @exception std::logic_error if random(), statistics(), or repository() is null,
    ///            or if a cloned Repository fails init().
    virtual void run();

    void set_number_of_runs(unsigned int number_of_runs);
    /// Store @p random directly without cloning (preserves prior state on error).
    /// @exception std::invalid_argument if @p random is null.
    void set_random(std::shared_ptr<Random> random);
    /// Store @p statistics directly without cloning (preserves prior state on error).
    /// @exception std::invalid_argument if @p statistics is null.
    void set_statistics(std::shared_ptr<ExperimentalStatistics> statistics);
    /// Store @p repository directly without cloning (preserves prior state on error).
    /// @exception std::invalid_argument if @p repository is null.
    void set_repository(std::shared_ptr<Repository> repository);
    /// Override name() and output filename prefix until clear_name() or setup().
    void set_name(std::string name);
    /// Clear explicit name override so name() derives dynamically from Repository.
    void clear_name();

    /// Return the explicit name override, `algorithm_name + "_" + problem->name`, or `"experiment"`.
    std::string name() const;
    unsigned int number_of_runs() const noexcept { return number_of_runs_; }
    std::shared_ptr<Random> random() noexcept {
        return random_;
    }
    std::shared_ptr<const Random> random() const noexcept {
        return random_;
    }
    const std::vector<std::uint32_t>& run_seeds() const noexcept {
        return run_seeds_;
    }
    std::shared_ptr<ExperimentalStatistics> statistics() noexcept {
        return statistics_;
    }
    std::shared_ptr<const ExperimentalStatistics> statistics() const noexcept {
        return statistics_;
    }
    std::shared_ptr<Repository> repository() noexcept { return repository_; }
    std::shared_ptr<const Repository> repository() const noexcept { return repository_; }

protected:

    std::string name_;
    unsigned int number_of_runs_;
    std::shared_ptr<Random> random_;
    std::vector<std::uint32_t> run_seeds_;
    std::shared_ptr<ExperimentalStatistics> statistics_;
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

#endif
