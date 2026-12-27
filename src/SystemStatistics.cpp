#include <cmath>
#include <cstddef>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <ostream>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include "SystemStatistics.h"
#include "Configuration.h"
#include "Experiment.h"
#include "Repository.h"
#include "ExperimentalStatistics.h"
#include "Problem.h"

namespace adef {

namespace {

constexpr const char* kProblemOrderField = "problem_order";
constexpr const char* kAlgorithmOrderField = "algorithm_order";
constexpr const char* kAxisHeaderLabel = "Problem/Algorithm";
constexpr const char* kSuccessPerformanceSubHeader = ",NFE,SRun,SRate,SP";
constexpr const char* kEmptySuccessPerformanceCells = ",,,,";

struct ParsedAxisOrder
{
    SystemStatistics::OrderMode mode = SystemStatistics::OrderMode::Name;
    std::vector<std::string> custom_order;
};

void validate_problem_kind(Problem::ProblemKind kind)
{
    (void)Problem::worst_fitness(kind);
}

bool is_zero_error(double error)
{
    return std::abs(error - 0.0) < std::numeric_limits<double>::epsilon();
}

void record_observed_name(const std::string& name,
                          std::vector<std::string>& ordered_names,
                          std::set<std::string>& seen_names)
{
    if (seen_names.insert(name).second) {
        ordered_names.push_back(name);
    }
}

std::string format_name_list(const std::vector<std::string>& names)
{
    std::string formatted;
    for (std::size_t idx = 0; idx < names.size(); ++idx) {
        if (idx > 0) {
            formatted += ", ";
        }
        formatted += "\"" + names[idx] + "\"";
    }
    return formatted;
}

void validate_non_custom_mode(SystemStatistics::OrderMode mode,
                              const std::string& field_name,
                              const std::string& setter_name)
{
    if (mode == SystemStatistics::OrderMode::Name ||
        mode == SystemStatistics::OrderMode::Input) {
        return;
    }
    if (mode == SystemStatistics::OrderMode::Custom) {
        throw std::invalid_argument(
            "Invalid SystemStatistics \"" + field_name +
            "\" order mode: use " + setter_name +
            "(const std::vector<std::string>&) to configure a custom order.");
    }
    throw std::invalid_argument(
        "Invalid SystemStatistics \"" + field_name +
        "\" order mode: expected OrderMode::Name or OrderMode::Input.");
}

void validate_no_duplicates(const std::vector<std::string>& names,
                            const std::string& field_name)
{
    std::set<std::string> seen;
    std::set<std::string> recorded_duplicates;
    std::vector<std::string> duplicates;
    for (const auto& name : names) {
        if (!seen.insert(name).second &&
            recorded_duplicates.insert(name).second) {
            duplicates.push_back(name);
        }
    }
    if (!duplicates.empty()) {
        throw std::invalid_argument(
            "Invalid SystemStatistics \"" + field_name +
            "\": duplicate entries are not allowed (duplicates: " +
            format_name_list(duplicates) + ").");
    }
}

void validate_axis_config(SystemStatistics::OrderMode mode,
                          const std::vector<std::string>& order,
                          const std::string& field_name)
{
    if (mode == SystemStatistics::OrderMode::Name ||
        mode == SystemStatistics::OrderMode::Input) {
        if (!order.empty()) {
            throw std::invalid_argument(
                "Invalid SystemStatistics \"" + field_name +
                "\": non-empty custom order requires OrderMode::Custom.");
        }
        return;
    }
    if (mode == SystemStatistics::OrderMode::Custom) {
        validate_no_duplicates(order, field_name);
        return;
    }
    throw std::invalid_argument(
        "Invalid SystemStatistics \"" + field_name + "\" order mode.");
}

ParsedAxisOrder parse_axis_order(const Configuration& config,
                                 const std::string& field_name)
{
    auto field = config.get_config(field_name);
    if (field.is_null()) {
        return ParsedAxisOrder{};
    }
    if (field.is_string()) {
        const std::string mode_str = field.get_string_value();
        if (mode_str == "name") {
            return ParsedAxisOrder{SystemStatistics::OrderMode::Name, {}};
        }
        if (mode_str == "input") {
            return ParsedAxisOrder{SystemStatistics::OrderMode::Input, {}};
        }
        throw std::invalid_argument(
            "Invalid SystemStatistics \"" + field_name + "\": \"" + mode_str +
            "\". Expected \"name\", \"input\", or an array of strings.");
    }
    if (field.is_array()) {
        const unsigned int element_count = field.get_array_size();
        std::vector<std::string> names;
        names.reserve(element_count);
        for (unsigned int element_index = 0;
             element_index < element_count;
             ++element_index) {
            auto element = field.get_config(element_index);
            if (!element.is_string()) {
                throw std::invalid_argument(
                    "Invalid SystemStatistics \"" + field_name +
                    "\" element at index " + std::to_string(element_index) +
                    ": expected a string.");
            }
            names.push_back(element.get_string_value());
        }
        validate_no_duplicates(names, field_name);
        return ParsedAxisOrder{SystemStatistics::OrderMode::Custom,
                               std::move(names)};
    }
    throw std::invalid_argument(
        "Invalid SystemStatistics \"" + field_name +
        "\": expected \"name\", \"input\", or an array of strings.");
}

template<typename ProblemAlgorithmMap>
void collect_present_names(const ProblemAlgorithmMap& data,
                           std::set<std::string>& problem_names,
                           std::set<std::string>& algorithm_names)
{
    for (const auto& problem_entry : data) {
        problem_names.insert(problem_entry.first);
        for (const auto& algorithm_entry : problem_entry.second) {
            algorithm_names.insert(algorithm_entry.first);
        }
    }
}

void validate_custom_exact_match(const std::string& field_name,
                                 const std::vector<std::string>& custom_order,
                                 const std::set<std::string>& present_names)
{
    const std::set<std::string> custom_set(custom_order.begin(),
                                           custom_order.end());
    std::vector<std::string> missing;
    for (const auto& name : present_names) {
        if (custom_set.find(name) == custom_set.end()) {
            missing.push_back(name);
        }
    }
    std::vector<std::string> unexpected;
    for (const auto& name : custom_order) {
        if (present_names.find(name) == present_names.end()) {
            unexpected.push_back(name);
        }
    }
    if (!missing.empty() || !unexpected.empty()) {
        std::string details;
        if (!missing.empty()) {
            details += "missing: " + format_name_list(missing);
        }
        if (!unexpected.empty()) {
            if (!details.empty()) {
                details += "; ";
            }
            details += "unexpected: " + format_name_list(unexpected);
        }
        throw std::invalid_argument(
            "Invalid SystemStatistics \"" + field_name +
            "\": custom order must match the exact set of present names (" +
            details + ").");
    }
}

std::vector<std::string> resolve_axis_order(
    const std::string& field_name,
    SystemStatistics::OrderMode mode,
    const std::vector<std::string>& custom_order,
    const std::set<std::string>& present_names,
    const std::vector<std::string>& observed_order)
{
    if (mode == SystemStatistics::OrderMode::Name) {
        return std::vector<std::string>(present_names.begin(),
                                        present_names.end());
    }
    if (mode == SystemStatistics::OrderMode::Input) {
        std::vector<std::string> resolved;
        resolved.reserve(present_names.size());
        std::set<std::string> emitted;
        for (const auto& name : observed_order) {
            if (present_names.find(name) != present_names.end() &&
                emitted.insert(name).second) {
                resolved.push_back(name);
            }
        }
        for (const auto& name : present_names) {
            if (emitted.insert(name).second) {
                resolved.push_back(name);
            }
        }
        return resolved;
    }
    if (mode == SystemStatistics::OrderMode::Custom) {
        validate_custom_exact_match(field_name, custom_order, present_names);
        return custom_order;
    }
    throw std::invalid_argument(
        "Invalid SystemStatistics \"" + field_name + "\" order mode.");
}

void write_algorithm_header_row(std::ostream& output,
                                const std::vector<std::string>& algorithm_names)
{
    output << kAxisHeaderLabel << ",";
    for (const auto& algorithm_name : algorithm_names) {
        output << algorithm_name << ",";
    }
    output << std::endl;
}

template<typename ProblemAlgorithmItemMapT>
void write_problem_summary_row(std::ostream& output,
                               const std::string& problem_name,
                               const ProblemAlgorithmItemMapT& data,
                               const std::vector<std::string>& algorithm_names)
{
    output << problem_name << ",";
    const auto problem_it = data.find(problem_name);
    if (problem_it != data.end()) {
        const auto& algorithm_summaries = problem_it->second;
        for (const auto& algorithm_name : algorithm_names) {
            const auto algorithm_it = algorithm_summaries.find(algorithm_name);
            if (algorithm_it != algorithm_summaries.end()) {
                const auto& summary = algorithm_it->second;
                output << "\"" << summary.best_ << std::endl
                       << summary.worst_ << std::endl
                       << summary.mean_ << std::endl
                       << summary.stddev_ << "\"" << ",";
            }
            else {
                output << ",";
            }
        }
    }
    output << std::endl;
}

void write_success_performance_header(
    std::ostream& output,
    const std::vector<std::string>& algorithm_names)
{
    output << kAxisHeaderLabel << ",";
    for (const auto& algorithm_name : algorithm_names) {
        output << algorithm_name << kEmptySuccessPerformanceCells;
    }
    output << std::endl;
    for (std::size_t algorithm_index = 0;
         algorithm_index < algorithm_names.size();
         ++algorithm_index) {
        output << kSuccessPerformanceSubHeader;
    }
    output << std::endl;
}

template<typename SuccessPerformanceT>
void write_success_performance_cell(std::ostream& output,
                                    const SuccessPerformanceT& performance)
{
    if (performance.successful_run_ > 0) {
        output << performance.NFE_;
    }
    output << ",";
    output << performance.successful_run_ << ","
           << performance.successful_rate_ << ",";
    if (performance.successful_run_ > 0) {
        output << performance.NFE_ / performance.successful_rate_;
    }
    output << ",";
}

template<typename ProblemAlgorithmSPMapT>
void write_problem_success_performance_row(
    std::ostream& output,
    const std::string& problem_name,
    const ProblemAlgorithmSPMapT& success_data,
    const std::vector<std::string>& algorithm_names)
{
    output << problem_name << ",";
    const auto problem_it = success_data.find(problem_name);
    if (problem_it != success_data.end()) {
        const auto& algorithm_performances = problem_it->second;
        for (const auto& algorithm_name : algorithm_names) {
            const auto algorithm_it = algorithm_performances.find(algorithm_name);
            if (algorithm_it != algorithm_performances.end()) {
                write_success_performance_cell(output, algorithm_it->second);
            }
            else {
                output << kEmptySuccessPerformanceCells;
            }
        }
    }
    output << std::endl;
}

}

SystemStatistics::SystemStatistics(Config config)
{
    validate_axis_config(config.problem_order_mode,
                         config.problem_order,
                         kProblemOrderField);
    validate_axis_config(config.algorithm_order_mode,
                         config.algorithm_order,
                         kAlgorithmOrderField);

    problem_order_mode_ = config.problem_order_mode;
    problem_order_ = std::move(config.problem_order);
    algorithm_order_mode_ = config.algorithm_order_mode;
    algorithm_order_ = std::move(config.algorithm_order);
}

void SystemStatistics::setup(const Configuration& config,
                             const PrototypeManager&)
{
    auto new_problem_order = parse_axis_order(config, kProblemOrderField);
    auto new_algorithm_order = parse_axis_order(config, kAlgorithmOrderField);

    problem_order_mode_ = new_problem_order.mode;
    problem_order_ = std::move(new_problem_order.custom_order);
    algorithm_order_mode_ = new_algorithm_order.mode;
    algorithm_order_ = std::move(new_algorithm_order.custom_order);

    map_fes_.clear();
    map_error_.clear();
    map_best_fitness_.clear();
    map_sp_.clear();
    observed_problems_.clear();
    observed_problem_set_.clear();
    observed_algorithms_.clear();
    observed_algorithm_set_.clear();
}

void SystemStatistics::set_problem_order_mode(OrderMode mode)
{
    validate_non_custom_mode(mode, kProblemOrderField, "set_problem_order");
    problem_order_mode_ = mode;
    problem_order_.clear();
}

void SystemStatistics::set_problem_order(const std::vector<std::string>& order)
{
    validate_no_duplicates(order, kProblemOrderField);
    std::vector<std::string> copy = order;
    problem_order_ = std::move(copy);
    problem_order_mode_ = OrderMode::Custom;
}

void SystemStatistics::set_algorithm_order_mode(OrderMode mode)
{
    validate_non_custom_mode(mode, kAlgorithmOrderField, "set_algorithm_order");
    algorithm_order_mode_ = mode;
    algorithm_order_.clear();
}

void SystemStatistics::set_algorithm_order(const std::vector<std::string>& order)
{
    validate_no_duplicates(order, kAlgorithmOrderField);
    std::vector<std::string> copy = order;
    algorithm_order_ = std::move(copy);
    algorithm_order_mode_ = OrderMode::Custom;
}

void SystemStatistics::validate_order(
    const std::vector<std::string>& problems,
    const std::vector<std::string>& algorithms) const
{
    if (problem_order_mode_ == OrderMode::Custom) {
        const std::set<std::string> present_problems(problems.begin(),
                                                     problems.end());
        validate_custom_exact_match(kProblemOrderField,
                                    problem_order_,
                                    present_problems);
    }
    if (algorithm_order_mode_ == OrderMode::Custom) {
        const std::set<std::string> present_algorithms(algorithms.begin(),
                                                       algorithms.end());
        validate_custom_exact_match(kAlgorithmOrderField,
                                    algorithm_order_,
                                    present_algorithms);
    }
}

void SystemStatistics::take_statistics(
    std::shared_ptr<const Experiment> experiment)
{
    if (!experiment || !experiment->repository() ||
        !experiment->repository()->problem() || !experiment->statistics()) {
        throw std::invalid_argument(
            "SystemStatistics::take_statistics received an incomplete Experiment");
    }

    const auto problem = experiment->repository()->problem();
    const auto problem_kind = problem->problem_type();
    const auto problem_name = problem->name();
    const auto algorithm_name = experiment->repository()->algorithm_name();

    const auto fes_summary =
        calculate_statistics_items(experiment->statistics()->fes(), Problem::MIN);
    const auto error_summary =
        calculate_statistics_items(experiment->statistics()->error(), Problem::MIN);
    const auto best_fitness_summary =
        calculate_statistics_items(experiment->statistics()->best_fitness(),
                                   problem_kind);
    const auto success_performance =
        calculate_statistics_sp(experiment->statistics()->fes(),
                                experiment->statistics()->error());

    map_fes_[problem_name][algorithm_name] = fes_summary;
    map_error_[problem_name][algorithm_name] = error_summary;
    map_best_fitness_[problem_name][algorithm_name] = best_fitness_summary;
    map_sp_[problem_name][algorithm_name] = success_performance;

    record_observed_name(problem_name, observed_problems_, observed_problem_set_);
    record_observed_name(algorithm_name, observed_algorithms_, observed_algorithm_set_);
}

void SystemStatistics::output_statistics(const std::string& prefix) const
{
    std::set<std::string> present_problems;
    std::set<std::string> present_algorithms;
    collect_present_names(map_fes_, present_problems, present_algorithms);
    collect_present_names(map_error_, present_problems, present_algorithms);
    collect_present_names(map_best_fitness_, present_problems, present_algorithms);
    collect_present_names(map_sp_, present_problems, present_algorithms);

    const auto problem_names = resolve_axis_order(
        kProblemOrderField, problem_order_mode_, problem_order_,
        present_problems, observed_problems_);
    const auto algorithm_names = resolve_axis_order(
        kAlgorithmOrderField, algorithm_order_mode_, algorithm_order_,
        present_algorithms, observed_algorithms_);

    write_statistics_item(prefix + "_FEs.csv",
                          map_fes_,
                          problem_names,
                          algorithm_names);
    write_statistics_item(prefix + "_Error.csv",
                          map_error_,
                          problem_names,
                          algorithm_names);
    write_statistics_item(prefix + "_Fitness_so_far.csv",
                          map_best_fitness_,
                          problem_names,
                          algorithm_names);

    write_success_performance(prefix + "_success_performance.csv",
                              problem_names,
                              algorithm_names);
}

SystemStatistics::Item SystemStatistics::calculate_statistics_items(
    const std::vector<double>& data) const
{
    return calculate_statistics_items(data, Problem::MIN);
}

SystemStatistics::Item SystemStatistics::calculate_statistics_items(
    const std::vector<double>& data,
    Problem::ProblemKind kind) const
{
    validate_problem_kind(kind);
    if (data.empty()) {
        throw std::invalid_argument(
            "SystemStatistics::calculate_statistics_items received empty data");
    }

    Item item;
    item.best_ = data.front();
    item.worst_ = data.front();
    item.mean_ = 0.0;
    for (const double value : data) {
        if (Problem::is_better(kind, value, item.best_)) { item.best_ = value; }
        if (Problem::is_better(kind, item.worst_, value)) { item.worst_ = value; }
        item.mean_ += value;
    }
    item.mean_ /= data.size();

    item.stddev_ = 0.0;
    for (const double value : data) {
        item.stddev_ += (value - item.mean_) * (value - item.mean_);
    }
    item.stddev_ /= data.size();
    item.stddev_ = std::sqrt(item.stddev_);

    return item;
}

SystemStatistics::SuccessPerformance SystemStatistics::calculate_statistics_sp(
    const std::vector<double>& FEs,
    const std::vector<double>& Error) const
{
    const auto total_runs = FEs.size();
    if (total_runs != Error.size()) {
        throw std::runtime_error("SystemStatistics accepts different \
                                 total runs of data");
    }

    SuccessPerformance performance;
    performance.NFE_ = 0.0;
    performance.successful_run_ = 0;
    performance.successful_rate_ = 0.0;
    for (std::size_t run_index = 0; run_index < total_runs; ++run_index) {
        if (is_zero_error(Error[run_index])) {
            performance.NFE_ += FEs[run_index];
            performance.successful_run_ += 1;
        }
    }
    performance.NFE_ /= total_runs;
    performance.successful_rate_ =
        static_cast<double>(performance.successful_run_) / total_runs;

    return performance;
}

void SystemStatistics::output_statistics_item(
    const std::string& file_name,
    const ProblemAlgorithmItemMap& data) const
{
    std::set<std::string> present_problems;
    std::set<std::string> present_algorithms;
    collect_present_names(data, present_problems, present_algorithms);

    const auto problem_names = resolve_axis_order(
        kProblemOrderField, problem_order_mode_, problem_order_,
        present_problems, observed_problems_);
    const auto algorithm_names = resolve_axis_order(
        kAlgorithmOrderField, algorithm_order_mode_, algorithm_order_,
        present_algorithms, observed_algorithms_);

    write_statistics_item(file_name, data, problem_names, algorithm_names);
}

void SystemStatistics::write_statistics_item(
    const std::string& file_name,
    const ProblemAlgorithmItemMap& data,
    const std::vector<std::string>& problem_names,
    const std::vector<std::string>& algorithm_names) const
{
    std::ofstream output(file_name);
    if (!output.is_open()) {
        return;
    }

    write_algorithm_header_row(output, algorithm_names);
    for (const auto& problem_name : problem_names) {
        write_problem_summary_row(output, problem_name, data, algorithm_names);
    }
}

void SystemStatistics::output_success_performance(
    const std::string& file_name) const
{
    std::set<std::string> present_problems;
    std::set<std::string> present_algorithms;
    collect_present_names(map_sp_, present_problems, present_algorithms);

    const auto problem_names = resolve_axis_order(
        kProblemOrderField, problem_order_mode_, problem_order_,
        present_problems, observed_problems_);
    const auto algorithm_names = resolve_axis_order(
        kAlgorithmOrderField, algorithm_order_mode_, algorithm_order_,
        present_algorithms, observed_algorithms_);

    write_success_performance(file_name, problem_names, algorithm_names);
}

void SystemStatistics::write_success_performance(
    const std::string& file_name,
    const std::vector<std::string>& problem_names,
    const std::vector<std::string>& algorithm_names) const
{
    std::ofstream output(file_name);
    if (!output.is_open()) {
        return;
    }

    write_success_performance_header(output, algorithm_names);
    for (const auto& problem_name : problem_names) {
        write_problem_success_performance_row(
            output, problem_name, map_sp_, algorithm_names);
    }
}

}
