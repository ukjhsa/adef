#include <memory>
#include <vector>
#include <string>
#include <map>
#include <set>
#include <fstream>
#include <ostream>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>
#include "SystemStatistics.h"
#include "Configuration.h"
#include "Experiment.h"
#include "Repository.h"
#include "ExperimentalStatistics.h"
#include "Problem.h"

namespace adef {

namespace {

struct ParsedAxisOrder
{
    SystemStatistics::OrderMode mode = SystemStatistics::OrderMode::Name;
    std::vector<std::string> custom_order;
};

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
        const unsigned int size = field.get_array_size();
        std::vector<std::string> names;
        names.reserve(size);
        for (unsigned int idx = 0; idx < size; ++idx) {
            auto elem = field.get_config(idx);
            if (!elem.is_string()) {
                throw std::invalid_argument(
                    "Invalid SystemStatistics \"" + field_name +
                    "\" element at index " + std::to_string(idx) +
                    ": expected a string.");
            }
            names.push_back(elem.get_string_value());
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
    for (const auto& problem2map : data) {
        problem_names.insert(problem2map.first);
        for (const auto& algorithm2item : problem2map.second) {
            algorithm_names.insert(algorithm2item.first);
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

} // namespace

SystemStatistics::SystemStatistics(Config config)
{
    validate_axis_config(config.problem_order_mode,
                         config.problem_order,
                         "problem_order");
    validate_axis_config(config.algorithm_order_mode,
                         config.algorithm_order,
                         "algorithm_order");

    problem_order_mode_ = config.problem_order_mode;
    problem_order_ = std::move(config.problem_order);
    algorithm_order_mode_ = config.algorithm_order_mode;
    algorithm_order_ = std::move(config.algorithm_order);
}

void SystemStatistics::setup(const Configuration& config,
                             const PrototypeManager& pm)
{
    (void)pm;
    auto new_problem_order = parse_axis_order(config, "problem_order");
    auto new_algorithm_order = parse_axis_order(config, "algorithm_order");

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
    validate_non_custom_mode(mode, "problem_order", "set_problem_order");
    problem_order_mode_ = mode;
    problem_order_.clear();
}

void SystemStatistics::set_problem_order(const std::vector<std::string>& order)
{
    validate_no_duplicates(order, "problem_order");
    std::vector<std::string> copy = order;
    problem_order_ = std::move(copy);
    problem_order_mode_ = OrderMode::Custom;
}

void SystemStatistics::set_algorithm_order_mode(OrderMode mode)
{
    validate_non_custom_mode(mode, "algorithm_order", "set_algorithm_order");
    algorithm_order_mode_ = mode;
    algorithm_order_.clear();
}

void SystemStatistics::set_algorithm_order(const std::vector<std::string>& order)
{
    validate_no_duplicates(order, "algorithm_order");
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
        validate_custom_exact_match("problem_order",
                                    problem_order_,
                                    present_problems);
    }
    if (algorithm_order_mode_ == OrderMode::Custom) {
        const std::set<std::string> present_algorithms(algorithms.begin(),
                                                       algorithms.end());
        validate_custom_exact_match("algorithm_order",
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
    auto key = problem->name();
    auto value_key = experiment->repository()->algorithm_name();

    auto fes_item =
        calculate_statistics_items(experiment->statistics()->fes(), Problem::MIN);
    auto error_item =
        calculate_statistics_items(experiment->statistics()->error(), Problem::MIN);
    auto best_fitness_item =
        calculate_statistics_items(experiment->statistics()->best_fitness(),
                                   problem_kind);
    auto sp_item =
        calculate_statistics_sp(experiment->statistics()->fes(),
                                experiment->statistics()->error());

    map_fes_[key][value_key] = fes_item;
    map_error_[key][value_key] = error_item;
    map_best_fitness_[key][value_key] = best_fitness_item;
    map_sp_[key][value_key] = sp_item;

    if (observed_problem_set_.find(key) == observed_problem_set_.end()) {
        observed_problems_.push_back(key);
        observed_problem_set_.insert(key);
    }
    if (observed_algorithm_set_.find(value_key) ==
        observed_algorithm_set_.end()) {
        observed_algorithms_.push_back(value_key);
        observed_algorithm_set_.insert(value_key);
    }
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
        "problem_order", problem_order_mode_, problem_order_,
        present_problems, observed_problems_);
    const auto algorithm_names = resolve_axis_order(
        "algorithm_order", algorithm_order_mode_, algorithm_order_,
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
    (void)Problem::worst_fitness(kind);
    if (data.empty()) {
        throw std::invalid_argument(
            "SystemStatistics::calculate_statistics_items received empty data");
    }

    Item item;
    item.best_ = data.front();
    item.worst_ = data.front();
    item.mean_ = 0.0;
    for (auto&& run : data) {
        if (Problem::is_better(kind, run, item.best_)) { item.best_ = run; }
        if (Problem::is_better(kind, item.worst_, run)) { item.worst_ = run; }
        item.mean_ += run;
    }
    item.mean_ /= data.size();

    item.stddev_ = 0.0;
    for (auto&& run : data) {
        item.stddev_ += (run - item.mean_) *
                       (run - item.mean_);
    }
    item.stddev_ /= data.size();
    item.stddev_ = std::sqrt(item.stddev_);

    return item;
}

SystemStatistics::SuccessPerformance SystemStatistics::calculate_statistics_sp(
                                        const std::vector<double>& FEs,
                                        const std::vector<double>& Error) const
{
    auto total_runs = FEs.size();
    if (total_runs != Error.size()) {
        throw std::runtime_error("SystemStatistics accepts different \
                                 total runs of data");
    }

    SuccessPerformance sp;
    sp.NFE_ = 0.0; sp.successful_run_ = 0; sp.successful_rate_ = 0.0;
    for (decltype(total_runs) times = 0; times < total_runs; ++times) {

        auto error = Error[times];
        if (std::abs(error - 0.0) <
            std::numeric_limits<decltype(error)>::epsilon()) {

            sp.NFE_ += FEs[times];
            sp.successful_run_ += 1;
        }
    }
    sp.NFE_ /= total_runs;
    sp.successful_rate_ = static_cast<double>(sp.successful_run_) / total_runs;

    return sp;
}

void SystemStatistics::output_statistics_item(
                                    const std::string& file_name,
                                    const ProblemAlgorithmItemMap& data) const
{
    std::set<std::string> present_problems;
    std::set<std::string> present_algorithms;
    collect_present_names(data, present_problems, present_algorithms);

    const auto problem_names = resolve_axis_order(
        "problem_order", problem_order_mode_, problem_order_,
        present_problems, observed_problems_);
    const auto algorithm_names = resolve_axis_order(
        "algorithm_order", algorithm_order_mode_, algorithm_order_,
        present_algorithms, observed_algorithms_);

    write_statistics_item(file_name, data, problem_names, algorithm_names);
}

void SystemStatistics::write_statistics_item(
                                    const std::string& file_name,
                                    const ProblemAlgorithmItemMap& data,
                                    const std::vector<std::string>& problem_names,
                                    const std::vector<std::string>& algorithm_names) const
{
    std::ofstream ofs(file_name);
    if (ofs.is_open()) {
        // output
        // The horizontal axis is the name of algorithm
        ofs << "Problem/Algorithm" << ",";
        for (auto&& algorithm : algorithm_names) {
            ofs << algorithm << ",";
        }
        ofs << std::endl;
        // The vertical axis is the name of problem
        for (auto&& p : problem_names) {
            ofs << p << ",";
            if (data.find(p) != data.end()) {
                for (auto&& a : algorithm_names) {
                    if (data.at(p).find(a) != data.at(p).end()) {
                        ofs << "\"" << data.at(p).at(a).best_ << std::endl <<
                                      data.at(p).at(a).worst_ << std::endl <<
                                      data.at(p).at(a).mean_ << std::endl <<
                                      data.at(p).at(a).stddev_ << "\"" << ",";
                    }
                    else {
                        ofs << ",";
                    }
                }
            }
            ofs << std::endl;
        }
    }
}

void SystemStatistics::output_success_performance(
                                        const std::string& file_name) const
{
    std::set<std::string> present_problems;
    std::set<std::string> present_algorithms;
    collect_present_names(map_sp_, present_problems, present_algorithms);

    const auto problem_names = resolve_axis_order(
        "problem_order", problem_order_mode_, problem_order_,
        present_problems, observed_problems_);
    const auto algorithm_names = resolve_axis_order(
        "algorithm_order", algorithm_order_mode_, algorithm_order_,
        present_algorithms, observed_algorithms_);

    write_success_performance(file_name, problem_names, algorithm_names);
}

void SystemStatistics::write_success_performance(
                                        const std::string& file_name,
                                        const std::vector<std::string>& problem_names,
                                        const std::vector<std::string>& algorithm_names) const
{
    std::ofstream ofs(file_name);
    if (ofs.is_open()) {
        // output
        // The horizontal axis is the name of algorithm
        ofs << "Problem/Algorithm" << ",";
        for (auto&& algorithm : algorithm_names) {
            ofs << algorithm << ",,,,";
        }
        ofs << std::endl;
        for (std::size_t cter = 0; cter < algorithm_names.size(); ++cter) {
            ofs << ",NFE,SRun,SRate,SP";
        }
        ofs << std::endl;
        // The vertical axis is the name of problem
        for (auto&& p : problem_names) {
            ofs << p << ",";

            if (map_sp_.find(p) != map_sp_.end()) {
                for (auto&& a : algorithm_names) {
                    if (map_sp_.at(p).find(a) != map_sp_.at(p).end()) {

                        auto&& sp = map_sp_.at(p).at(a);

                        if (sp.successful_run_ > 0) {
                            ofs << sp.NFE_;
                        }
                        ofs << ",";
                        ofs << sp.successful_run_ << ","
                            << sp.successful_rate_ << ",";
                        if (sp.successful_run_ > 0) {
                            ofs << sp.NFE_ / sp.successful_rate_;
                        }
                        ofs << ",";
                    }
                    else {
                        ofs << ",,,,";
                    }
                }
            }
            ofs << std::endl;
        }
    }
}

}
