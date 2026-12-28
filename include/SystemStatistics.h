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
@brief Aggregates cross-experiment FEs, error, best fitness, and success performance statistics.

Optional JSON keys: @c "problem_order" and @c "algorithm_order". Each accepts
omitted/@c null/@c "name" (ascending lexicographical, default), @c "input"
(first-appearance order in take_statistics()), or an array of distinct display
names matching exact Problem::name() or Repository::algorithm_name() values.
*/
class SystemStatistics : public Prototype
{
public:

    enum class OrderMode
    {
        Name,
        Input,
        Custom
    };

    /// Non-Custom modes require an empty order list; Custom lists must contain distinct names.
    struct Config
    {
        OrderMode problem_order_mode = OrderMode::Name;
        std::vector<std::string> problem_order;
        OrderMode algorithm_order_mode = OrderMode::Name;
        std::vector<std::string> algorithm_order;
    };

    SystemStatistics() = default;
    /// @exception std::invalid_argument on invalid mode, non-empty list with non-Custom mode, or duplicate custom entries.
    explicit SystemStatistics(Config config);
    SystemStatistics(const SystemStatistics& rhs) = default;
    SystemStatistics& operator=(const SystemStatistics& rhs) = delete;
    virtual ~SystemStatistics() = default;

    std::shared_ptr<SystemStatistics> clone() const
    {
        return std::dynamic_pointer_cast<SystemStatistics>(clone_impl());
    }

    /// Parses optional @c "problem_order" and @c "algorithm_order" and clears recorded data.
    /// @exception std::invalid_argument on invalid type, unknown mode, non-string element, or duplicate entry (preserves prior state).
    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override;

    /// @exception std::invalid_argument if @p mode is OrderMode::Custom or invalid.
    void set_problem_order_mode(OrderMode mode);
    /// Sets OrderMode::Custom with distinct Problem::name() entries.
    /// @exception std::invalid_argument if @p order contains duplicates.
    void set_problem_order(const std::vector<std::string>& order);
    OrderMode problem_order_mode() const noexcept { return problem_order_mode_; }
    const std::vector<std::string>& problem_order() const noexcept
    {
        return problem_order_;
    }

    /// @exception std::invalid_argument if @p mode is OrderMode::Custom or invalid.
    void set_algorithm_order_mode(OrderMode mode);
    /// Sets OrderMode::Custom with distinct Repository::algorithm_name() entries.
    /// @exception std::invalid_argument if @p order contains duplicates.
    void set_algorithm_order(const std::vector<std::string>& order);
    OrderMode algorithm_order_mode() const noexcept
    {
        return algorithm_order_mode_;
    }
    const std::vector<std::string>& algorithm_order() const noexcept
    {
        return algorithm_order_;
    }

    /// @exception std::invalid_argument if any configured custom list does not match the exact set of distinct names.
    void validate_order(const std::vector<std::string>& problems,
                        const std::vector<std::string>& algorithms) const;

    virtual void take_statistics(std::shared_ptr<const Experiment> experiment);

    /// Validates custom axis orders before creating any CSV files.
    /// @exception std::invalid_argument if a custom order does not match recorded distinct names.
    virtual void output_statistics(const std::string& prefix) const;

protected:

    struct Item {
        double best_;
        double worst_;
        double mean_;
        double stddev_;
    };
    using AlgorithmItemMap = std::map<std::string, Item>;
    using ProblemAlgorithmItemMap = std::map<std::string, AlgorithmItemMap>;

    ProblemAlgorithmItemMap map_fes_;
    ProblemAlgorithmItemMap map_error_;
    ProblemAlgorithmItemMap map_best_fitness_;

    Item calculate_statistics_items(const std::vector<double>& data) const;
    Item calculate_statistics_items(const std::vector<double>& data,
                                    Problem::ProblemKind kind) const;
    void output_statistics_item(const std::string& file_name,
                                const ProblemAlgorithmItemMap& data) const;

protected:

    struct SuccessPerformance {
        double NFE_;
        unsigned int successful_run_;
        double successful_rate_;
    };

    using AlgorithmSPMap = std::map<std::string, SuccessPerformance>;
    using ProblemAlgorithmSPMap = std::map<std::string, AlgorithmSPMap>;

    ProblemAlgorithmSPMap map_sp_;

    SuccessPerformance calculate_statistics_sp(
        const std::vector<double>& FEs,
        const std::vector<double>& Error) const;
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

#endif
