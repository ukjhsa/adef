#ifndef SYSTEM_STATISTICS_H
#define SYSTEM_STATISTICS_H

#include <memory>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "Prototype.h"
#include "Problem.h"

namespace adef {

class Experiment;

/**
@brief SystemStatistics handles the statistics of entire system.

SystemStatistics collects the data of each experiment, including
1. the number of the fitness evaluations (FEs)
2. the error
3. the best fitness
.
then calculates the value of above data:
1. the best value
2. the worst value
3. the mean value
4. the standard deviation
5. the success performance
.
by formula
- success performance = (the mean of FEs for successful runs) *
(the number of the total runs) / (the number of the successful runs)
.

@par The configuration
SystemStatistics has extra configurations:
- member (optional)
    - name: "problem_order"
    - value: "name", "input", or an array of distinct @c string values matching
             exact Problem::name() display names
- member (optional)
    - name: "algorithm_order"
    - value: "name", "input", or an array of distinct @c string values matching
             exact Repository::algorithm_name() values
.
It has default configurations:
- problem_order: "name" (omitted or @c null)
- algorithm_order: "name" (omitted or @c null)
.
See setup() for the details.
*/
class SystemStatistics : public Prototype
{
public:

/// Ordering strategy for an output axis (problems or algorithms).
    enum class OrderMode
    {
/// Sort names in ascending std::string lexicographical order (default).
        Name,
/// Preserve first-appearance order as recorded by take_statistics().
        Input,
/// Follow an explicit custom list of distinct names (exact permutation).
        Custom
    };

/**
@brief Aggregate configuration for direct C++ construction of SystemStatistics.

When an axis mode is OrderMode::Name or OrderMode::Input, the corresponding
order vector must be empty. When an axis mode is OrderMode::Custom, the
corresponding vector must contain distinct display names (empty is permitted
for zero-experiment sets).
*/
    struct Config
    {
        OrderMode problem_order_mode = OrderMode::Name;
        std::vector<std::string> problem_order;
        OrderMode algorithm_order_mode = OrderMode::Name;
        std::vector<std::string> algorithm_order;
    };

    SystemStatistics() = default;
/**
@brief Construct a SystemStatistics instance directly from a Config aggregate.
@param config Axis ordering configuration for problems and algorithms.
@exception std::invalid_argument if either mode is invalid, a non-Custom mode
           is paired with a non-empty order list, or a Custom list contains
           duplicate entries.
*/
    explicit SystemStatistics(Config config);
    SystemStatistics(const SystemStatistics& rhs) = default;
    SystemStatistics& operator=(const SystemStatistics& rhs) = delete;
    virtual ~SystemStatistics() = default;

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<SystemStatistics> clone() const
    {
        return std::dynamic_pointer_cast<SystemStatistics>(clone_impl());
    }
/**
@brief Set up the internal states.

SystemStatistics accepts optional independent @c "problem_order" and
@c "algorithm_order" fields:
- omitted, @c null, or @c "name": ascending @c std::string lexicographical order
  (default).
- @c "input": order of first appearance recorded via take_statistics()
  (matching the @c "Experiment" array order in System).
- array of strings: explicit custom order matching the exact set of distinct
  Problem::name() (not JSON @c classname, e.g. @c "Bent Cigar" rather than
  @c "BentCigar") or Repository::algorithm_name() values (case-sensitive).
  Duplicates, missing names, and unexpected names are rejected with
  @c std::invalid_argument. An empty array @c [] is valid only when zero
  distinct names exist on that axis.

Example JSON configuration:
@code
"SystemStatistics" : {
    "classname" : "SystemStatistics",
    "problem_order" : "input",
    "algorithm_order" : ["jDE", "SaDE", "DEPD"]
}
@endcode
@exception std::invalid_argument if either field has an invalid type, unknown
           mode string, non-string element, or duplicate entry. On failure,
           previously configured and recorded state is preserved.
*/
    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override;
/**
@brief Configure the problem row ordering mode (OrderMode::Name or OrderMode::Input).
@exception std::invalid_argument if @a mode is OrderMode::Custom (use
           set_problem_order()) or not a valid enumerator.
*/
    void set_problem_order_mode(OrderMode mode);
/**
@brief Configure an explicit custom problem row order (OrderMode::Custom).
@param order Distinct Problem::name() display names in desired output order.
@exception std::invalid_argument if @a order contains duplicate names.
*/
    void set_problem_order(const std::vector<std::string>& order);
/**
@brief Return the configured problem row ordering mode.
*/
    OrderMode problem_order_mode() const noexcept { return problem_order_mode_; }
/**
@brief Return the configured custom problem row order (empty unless OrderMode::Custom).
*/
    const std::vector<std::string>& problem_order() const noexcept
    {
        return problem_order_;
    }
/**
@brief Configure the algorithm column ordering mode (OrderMode::Name or OrderMode::Input).
@exception std::invalid_argument if @a mode is OrderMode::Custom (use
           set_algorithm_order()) or not a valid enumerator.
*/
    void set_algorithm_order_mode(OrderMode mode);
/**
@brief Configure an explicit custom algorithm column order (OrderMode::Custom).
@param order Distinct Repository::algorithm_name() values in desired output order.
@exception std::invalid_argument if @a order contains duplicate names.
*/
    void set_algorithm_order(const std::vector<std::string>& order);
/**
@brief Return the configured algorithm column ordering mode.
*/
    OrderMode algorithm_order_mode() const noexcept
    {
        return algorithm_order_mode_;
    }
/**
@brief Return the configured custom algorithm column order (empty unless OrderMode::Custom).
*/
    const std::vector<std::string>& algorithm_order() const noexcept
    {
        return algorithm_order_;
    }
/**
@brief Validate any configured custom axis lists against the given names.
@param problems Problem names (Problem::name()) present in the experiment set.
@param algorithms Algorithm names (Repository::algorithm_name()) present in the experiment set.
@exception std::invalid_argument if a custom list is missing or contains
           unexpected distinct names.
*/
    void validate_order(const std::vector<std::string>& problems,
                        const std::vector<std::string>& algorithms) const;
/**
@brief Take the statistics.
@param experiment The Experiment to take the statistics.
*/
    virtual void take_statistics(std::shared_ptr<const Experiment> experiment);
/**
@brief Output the statistics.
@param prefix The prefix of the file name.
@exception std::invalid_argument if a configured custom order does not match
           the exact set of recorded distinct names. Validated before any CSV
           file is created or opened.
*/
    virtual void output_statistics(const std::string& prefix) const;

protected:

/// Item contains the statistical items.
    struct Item {
        double best_;    ///< The best value.
        double worst_;   ///< The worst value.
        double mean_;    ///< The mean value.
        double stddev_;  ///< The standard deviation.
    };
/// The type of the map of the name of algorithm to statistical item
    using AlgorithmItemMap =
                        std::map<std::string, Item>;
/// The type of the map of the name of problem to AlgorithmItemMap
    using ProblemAlgorithmItemMap =
                        std::map<std::string, AlgorithmItemMap>;

/// The statistics of the number of the fitness evaluations.
    ProblemAlgorithmItemMap map_fes_;
/// The statistics of the error.
    ProblemAlgorithmItemMap map_error_;
/// The statistics of the best fitness.
    ProblemAlgorithmItemMap map_best_fitness_;
/**
@brief Calculate the statistical items assuming smaller values are better (Problem::MIN).
*/
    Item calculate_statistics_items(const std::vector<double>& data) const;
/**
@brief Calculate the statistical items according to @p kind.

For Problem::MIN, @c best_ is the minimum and @c worst_ is the maximum.
For Problem::MAX, @c best_ is the maximum and @c worst_ is the minimum.
*/
    Item calculate_statistics_items(const std::vector<double>& data,
                                    Problem::ProblemKind kind) const;
/**
@brief Output the statistical item.
*/
    void output_statistics_item(const std::string& file_name,
                                const ProblemAlgorithmItemMap& data) const;

protected:

/// SuccessPerformance contains informations of the success performance.
    struct SuccessPerformance {
/// The mean of the number of the fitness evaluations.
        double NFE_;
/// The number of the successful runs.
        unsigned int successful_run_;
/// The successful rate.
        double successful_rate_;
    };

/// The type of the map of the name of algorithm to the success performance
    using AlgorithmSPMap =
                        std::map<std::string, SuccessPerformance>;
/// The type of the map of the name of algorithm to AlgorithmSPMap
    using ProblemAlgorithmSPMap =
                        std::map<std::string, AlgorithmSPMap>;

/// The statistics of the success performance.
    ProblemAlgorithmSPMap map_sp_;
/**
@brief Calculate the statistics of success performance.
*/
    SuccessPerformance calculate_statistics_sp(
                                        const std::vector<double>& FEs,
                                        const std::vector<double>& Error) const;
/**
@brief Output the statistics of success performance.
*/
    void output_success_performance(const std::string& file_name) const;

private:

    void write_statistics_item(
        const std::string& file_name,
        const ProblemAlgorithmItemMap& data,
        const std::vector<std::string>& problem_names,
        const std::vector<std::string>& algorithm_names) const;
    void write_success_performance(
        const std::string& file_name,
        const std::vector<std::string>& problem_names,
        const std::vector<std::string>& algorithm_names) const;

    virtual std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<SystemStatistics>(*this);
    }

    OrderMode problem_order_mode_ = OrderMode::Name;
    std::vector<std::string> problem_order_;
    OrderMode algorithm_order_mode_ = OrderMode::Name;
    std::vector<std::string> algorithm_order_;

    std::vector<std::string> observed_problems_;
    std::set<std::string> observed_problem_set_;
    std::vector<std::string> observed_algorithms_;
    std::set<std::string> observed_algorithm_set_;
};

}

#endif // SYSTEM_STATISTICS_H
