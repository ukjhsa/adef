#ifndef SYSTEM_H
#define SYSTEM_H

#include <memory>
#include <string>
#include <vector>
#include "Prototype.h"

namespace adef {

class SystemStatistics;
class Experiment;
class Configuration;
class PrototypeManager;

/**
@brief Top-level runner executing Experiments and writing system-level statistics.

JSON keys: `"name"` (string), `"SystemStatistics"`, `"Experiment"` (array of Experiment objects).
*/
class System : public Prototype
{
public:

    /**
    @brief Direct C++ construction aggregate.

    Non-null pointers are stored directly without cloning. Null @c statistics
    defaults to SystemStatistics. Custom axis ordering on @c statistics is
    validated against @c experiments before committing.
    */
    struct Config
    {
        std::string name = "system";
        std::shared_ptr<SystemStatistics> statistics;
        std::vector<std::shared_ptr<Experiment>> experiments;
    };

    System();
    /// @exception std::invalid_argument if @c config.experiments contains null or
    ///            violates custom axis ordering on @c config.statistics.
    explicit System(Config config);
    System(const System& rhs);
    virtual ~System() = default;
    System& operator=(const System& rhs) = delete;

    std::shared_ptr<System> clone() const
    {
        return std::dynamic_pointer_cast<System>(clone_impl());
    }

    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override;

    /// Execute all experiments and output system-level statistics prefixed by name().
    /// @exception std::logic_error if statistics() is null or experiments() contains null.
    /// @exception std::invalid_argument if custom SystemStatistics axis ordering does not match experiments().
    virtual void run();

    void set_name(std::string name);
    /// Store @p statistics directly without cloning (preserves prior state on error).
    /// @exception std::invalid_argument if @p statistics is null or axis ordering mismatches experiments().
    void set_statistics(std::shared_ptr<SystemStatistics> statistics);
    /// Atomically replace experiments directly without cloning (preserves prior state on error).
    /// @exception std::invalid_argument if any entry is null or violates axis ordering on statistics().
    void set_experiments(std::vector<std::shared_ptr<Experiment>> experiments);
    /// Append @p experiment directly without cloning (preserves prior state on error).
    /// @exception std::invalid_argument if @p experiment is null or violates axis ordering on statistics().
    void add_experiment(std::shared_ptr<Experiment> experiment);

    const std::string& name() const noexcept { return name_; }
    std::shared_ptr<SystemStatistics> statistics() noexcept { return statistics_; }
    std::shared_ptr<const SystemStatistics> statistics() const noexcept {
        return statistics_;
    }
    const std::vector<std::shared_ptr<Experiment>>& experiments() const noexcept {
        return experiments_;
    }

protected:

    std::string name_;
    std::shared_ptr<SystemStatistics> statistics_;
    std::vector<std::shared_ptr<Experiment>> experiments_;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<System>(*this);
    }
};

}

#endif
