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
@brief System is the top class to clients.

System contains one or many experiments and generates the analysis of
all experiments.

Call System::run() to execute.

@par The configuration
System has extra configurations:
- member
    - name: "name"
    - value: @c string
- member
    - name: "SystemStatistics"
    - value: object configuration which represents SystemStatistics.
- member
    - name: "Experiment"
    - value: array configuration
        - elements: object configuration which represents Experiment.
.
See setup() for the details.

@sa see Experiment and Repository for the contents.
*/
class System : public Prototype
{
public:

/**
@brief Aggregate configuration for direct C++ construction of System.

All provided non-null @c std::shared_ptr components are stored directly without
cloning. When @c statistics is null, a default SystemStatistics instance is
created. @c experiments defaults to empty and rejects any null entry with
@c std::invalid_argument. Any custom axis ordering configured on @c statistics
is validated against @c experiments before committing.
*/
    struct Config
    {
        std::string name = "system";
        std::shared_ptr<SystemStatistics> statistics;
        std::vector<std::shared_ptr<Experiment>> experiments;
    };

    System();
/**
@brief Construct a System directly from a Config aggregate.
@param config Configuration supplying name, optional statistics, and experiments.
@exception std::invalid_argument if @c config.experiments contains a null
           element or violates custom axis ordering on @c config.statistics.
*/
    explicit System(Config config);
    System(const System& rhs);
    virtual ~System() = default;
    System& operator=(const System& rhs) = delete;

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<System> clone() const
    {
        return std::dynamic_pointer_cast<System>(clone_impl());
    }
/**
@brief Set up the internal states.

If System has the following configuration:
- name: Name
.
its configuration should be
- JSON configuration
@code
"System" : {
    "classname" : "System",
    "name" : "Name",
    "SystemStatistics" : {
        ...skip...
    },
    "Experiment" : [
        ...skip...
    ]
}
@endcode
.
*/
    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override;
/**
@brief Execute experiments.

Validates that statistics() is non-null, no experiment entry is null, and any
custom SystemStatistics axis ordering matches experiments() before calling
Experiment::run() on each experiment and outputting system-level statistics.
@exception std::logic_error if statistics() is null or experiments() contains null.
@exception std::invalid_argument if custom SystemStatistics axis ordering does
           not match experiments().
*/
    virtual void run();

/**
@brief Set the system name / output filename prefix.
*/
    void set_name(std::string name);
/**
@brief Replace SystemStatistics, storing @p statistics directly without cloning.
@exception std::invalid_argument if @p statistics is null or its custom axis
           ordering does not match experiments() (preserving prior state).
*/
    void set_statistics(std::shared_ptr<SystemStatistics> statistics);
/**
@brief Atomically replace the experiment list (elements stored directly without cloning).
@exception std::invalid_argument if any element in @p experiments is null or
           violates custom axis ordering on statistics() (preserving prior state).
*/
    void set_experiments(std::vector<std::shared_ptr<Experiment>> experiments);
/**
@brief Append an Experiment (stored directly without cloning).
@exception std::invalid_argument if @p experiment is null or adding it violates
           custom axis ordering on statistics() (preserving prior state).
*/
    void add_experiment(std::shared_ptr<Experiment> experiment);

/// Return the system name / output filename prefix.
    const std::string& name() const noexcept { return name_; }
/// Return the system-level statistics (or @c nullptr if unset).
    std::shared_ptr<SystemStatistics> statistics() noexcept { return statistics_; }
/// Return the system-level statistics (or @c nullptr if unset).
    std::shared_ptr<const SystemStatistics> statistics() const noexcept {
        return statistics_;
    }
/// Return the configured experiments.
    const std::vector<std::shared_ptr<Experiment>>& experiments() const noexcept {
        return experiments_;
    }

protected:

/**
@brief The prefix of the file name of output data.
*/
    std::string name_;
/**
@brief The statistics on the system level.
*/
    std::shared_ptr<SystemStatistics> statistics_;
/**
@brief The total experiments.
*/
    std::vector<std::shared_ptr<Experiment>> experiments_;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<System>(*this);
    }
};

}

#endif // SYSTEM_H
