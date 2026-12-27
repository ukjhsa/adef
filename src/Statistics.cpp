#include <algorithm>
#include <cmath>
#include <cstddef>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <ostream>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include "Statistics.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "Population.h"
#include "Problem.h"
#include "Individual.h"

namespace adef {

namespace {

constexpr double kDefaultSuccessError = 0.00001;
constexpr const char* kBestFitnessFileSuffix = "_best_fitness.csv";
constexpr const char* kCsvExtension = ".csv";

void validate_success_error(double success_error)
{
    if (!std::isfinite(success_error) || success_error < 0.0) {
        throw std::invalid_argument(
            "Statistics success_error must be finite and non-negative.");
    }
}

void validate_problem_kind(Problem::ProblemKind kind)
{
    (void)Problem::worst_fitness(kind);
}

std::optional<Statistics::Item> find_item_by_name(
    const std::map<Statistics::Item, std::string>& item_to_name,
    const std::string& target_name)
{
    const auto found = std::find_if(
        item_to_name.begin(),
        item_to_name.end(),
        [&target_name](const auto& entry) {
            return entry.second == target_name;
        });
    if (found == item_to_name.end()) {
        return std::nullopt;
    }
    return found->first;
}

bool is_item_tracked(const std::vector<std::string>& tracked_names,
                     const std::string& item_name)
{
    return std::find(tracked_names.begin(), tracked_names.end(), item_name) !=
           tracked_names.end();
}

bool is_better_or_replaces_nan(Problem::ProblemKind kind,
                               double candidate,
                               double current_best)
{
    return Problem::is_better(kind, candidate, current_best) ||
           (std::isnan(current_best) && !std::isnan(candidate));
}

double find_best_fitness_in_population(const Population& population,
                                       Problem::ProblemKind kind)
{
    const auto population_size = population.population_size();
    double best_fitness = population.at(0)->fitness();
    for (std::size_t individual_index = 1;
         individual_index < population_size;
         ++individual_index) {
        const double candidate_fitness = population.at(individual_index)->fitness();
        if (is_better_or_replaces_nan(kind, candidate_fitness, best_fitness)) {
            best_fitness = candidate_fitness;
        }
    }
    return best_fitness;
}

std::vector<std::string> parse_and_validate_item_names(
    const Configuration& config,
    const std::map<Statistics::Item, std::string>& item_to_name)
{
    std::vector<std::string> parsed_names;
    std::set<std::string> seen_names;
    auto item_config = config.get_config("item");
    const auto item_count = item_config.get_array_size();
    parsed_names.reserve(item_count);

    for (unsigned int item_index = 0; item_index < item_count; ++item_index) {
        std::string item_name = item_config.get_string_value(item_index);
        if (!find_item_by_name(item_to_name, item_name).has_value()) {
            throw std::invalid_argument(
                "Invalid Statistics item name: \"" + item_name + "\".");
        }
        if (!seen_names.insert(item_name).second) {
            throw std::invalid_argument(
                "Duplicate Statistics item name: \"" + item_name + "\".");
        }
        parsed_names.push_back(std::move(item_name));
    }
    return parsed_names;
}

}

Statistics::Statistics() :
    success_error_(kDefaultSuccessError),
    best_fitness_so_far_(Problem::worst_fitness(Problem::MIN)),
    problem_kind_(Problem::MIN),
    has_best_fitness_so_far_(false),
    number_of_fitness_evaluations_(0)
{
    map_item_to_name_[Item::parents] = "parents";
    map_item_to_name_[Item::offspring] = "offspring";
    map_item_to_name_[Item::cr] = "cr";
    map_item_to_name_[Item::f] = "f";
}

Statistics::Statistics(std::vector<Item> items, double success_error) :
    Statistics()
{
    validate_success_error(success_error);
    auto validated_names = convert_and_validate_items(items);

    success_error_ = success_error;
    names_of_items_ = std::move(validated_names);
}

void Statistics::setup(const Configuration& config, const PrototypeManager&)
{
    auto success_error_config = config.get_config("success_error");
    const double parsed_success_error =
        success_error_config.is_null() ? kDefaultSuccessError
                                       : success_error_config.get_double_value();
    validate_success_error(parsed_success_error);

    auto parsed_names = parse_and_validate_item_names(config, map_item_to_name_);

    success_error_ = parsed_success_error;
    names_of_items_ = std::move(parsed_names);
    reset_runtime_statistics();
}

void Statistics::set_items(std::vector<Item> items)
{
    auto validated_names = convert_and_validate_items(items);
    names_of_items_ = std::move(validated_names);
    reset_runtime_statistics();
}

void Statistics::set_success_error(double success_error)
{
    validate_success_error(success_error);
    success_error_ = success_error;
    reset_runtime_statistics();
}

std::vector<Statistics::Item> Statistics::items() const
{
    std::vector<Item> result;
    result.reserve(names_of_items_.size());
    for (const auto& item_name : names_of_items_) {
        if (const auto item = find_item_by_name(map_item_to_name_, item_name)) {
            result.push_back(*item);
        }
    }
    return result;
}

std::vector<std::string> Statistics::convert_and_validate_items(
    const std::vector<Item>& items) const
{
    std::vector<std::string> names;
    names.reserve(items.size());
    std::set<Item> seen_items;
    for (const auto item : items) {
        const auto found = map_item_to_name_.find(item);
        if (found == map_item_to_name_.end()) {
            throw std::invalid_argument("Invalid Statistics::Item enumerator.");
        }
        if (!seen_items.insert(item).second) {
            throw std::invalid_argument(
                "Duplicate Statistics item: \"" + found->second + "\".");
        }
        names.push_back(found->second);
    }
    return names;
}

void Statistics::reset_runtime_statistics()
{
    statistics_all_individuals_.clear();
    best_fitness_.clear();
    problem_kind_ = Problem::MIN;
    best_fitness_so_far_ = Problem::worst_fitness(problem_kind_);
    has_best_fitness_so_far_ = false;
    number_of_fitness_evaluations_ = 0;
}

void Statistics::init(std::shared_ptr<Repository> repos)
{
    const auto kind = (repos && repos->problem())
                          ? repos->problem()->problem_type()
                          : Problem::MIN;
    const double initial_best = Problem::worst_fitness(kind);

    statistics_all_individuals_.clear();
    best_fitness_.clear();
    problem_kind_ = kind;
    best_fitness_so_far_ = initial_best;
    has_best_fitness_so_far_ = false;
    number_of_fitness_evaluations_ = 0;
}

bool Statistics::is_evolve_success(std::shared_ptr<const Repository> repos) const
{
    if (!repos || !repos->problem()) {
        throw std::invalid_argument(
            "Statistics::is_evolve_success received an incomplete Repository");
    }
    const auto problem = repos->problem();
    if (!has_best_fitness_so_far_) {
        (void)problem->worst_fitness();
        return false;
    }
    return problem->is_optimal_reached(best_fitness_so_far_, success_error_);
}

double Statistics::evolve_error(std::shared_ptr<const Repository> repos) const
{
    if (!repos || !repos->problem()) {
        throw std::invalid_argument(
            "Statistics::evolve_error received an incomplete Repository");
    }
    const auto problem = repos->problem();
    if (!has_best_fitness_so_far_) {
        const double worst_fitness = problem->worst_fitness();
        return problem->problem_type() == Problem::MIN
                   ? (worst_fitness - problem->optimal_solution())
                   : (problem->optimal_solution() - worst_fitness);
    }
    return problem->error_to_optimal(best_fitness_so_far_, success_error_);
}

void Statistics::store_statistics_all_individuals(
    Item item,
    const AllIndividualsValueList& values)
{
    const std::string& item_name = map_item_to_name_.at(item);
    if (is_item_tracked(names_of_items_, item_name)) {
        statistics_all_individuals_[item].push_back(values);
    }
}

void Statistics::output_statistics(const std::string& prefix) const
{
    output_best_fitness(prefix);
    output_all_statistical_items(prefix);
}

void Statistics::output_all_statistical_items(const std::string& prefix) const
{
    for (const auto& item_name : names_of_items_) {
        if (const auto item = find_item_by_name(map_item_to_name_, item_name)) {
            output_statistical_items(
                prefix + "_" + item_name + kCsvExtension,
                statistics_all_individuals_.at(*item));
        }
    }
}

void Statistics::output_statistical_items(
    const std::string& file_name,
    const GenerationList<AllIndividualsValueList>& data) const
{
    std::ofstream output(file_name);
    output << "Gen,";
    const auto population_size = data.front().size();
    for (std::size_t individual_index = 0;
         individual_index < population_size;
         ++individual_index) {
        output << "ind" << (individual_index + 1) << ",";
    }
    output << std::endl;

    const auto generation_count = data.size();
    for (std::size_t generation_index = 0;
         generation_index < generation_count;
         ++generation_index) {
        output << (generation_index + 1) << ",";

        for (std::size_t individual_index = 0;
             individual_index < population_size;
             ++individual_index) {
            output << data.at(generation_index).at(individual_index) << ",";
        }
        output << std::endl;
    }
}

void Statistics::output_best_fitness(const std::string& prefix) const
{
    std::ofstream output(prefix + kBestFitnessFileSuffix);
    output << "Gen,best_fitness" << std::endl;

    for (std::size_t generation_index = 0;
         generation_index < best_fitness_.size();
         ++generation_index) {
        output << (generation_index + 1) << ","
               << best_fitness_.at(generation_index) << std::endl;
    }
}

void Statistics::post_reproduction_statistic(std::shared_ptr<const Repository> repos)
{
    take_statistics_population(Item::parents, repos->population());
    take_statistics_population(Item::offspring, repos->offspring());
}

void Statistics::take_statistics(std::shared_ptr<const Repository> repos)
{
    if (!repos || !repos->population()) {
        throw std::invalid_argument(
            "Statistics::take_statistics received an incomplete Repository");
    }
    const auto population = repos->population();
    if (population->population_size() == 0) {
        throw std::out_of_range("Population is empty");
    }

    const auto kind = repos->problem()
                          ? repos->problem()->problem_type()
                          : problem_kind_;
    validate_problem_kind(kind);
    problem_kind_ = kind;

    const double generation_best =
        find_best_fitness_in_population(*population, kind);

    best_fitness_.push_back(generation_best);
    update_best_fitness_so_far(generation_best);
}

void Statistics::take_statistics_population(
    Item item,
    std::shared_ptr<const Population> population)
{
    const auto population_size = population->population_size();

    AllIndividualsValueList population_fitness(population_size);
    for (std::size_t individual_index = 0;
         individual_index < population_size;
         ++individual_index) {
        population_fitness[individual_index] =
            population->at(individual_index)->fitness();
    }
    store_statistics_all_individuals(item, population_fitness);
}

void Statistics::update_best_fitness_so_far(double fitness)
{
    if (!has_best_fitness_so_far_ ||
        is_better_or_replaces_nan(problem_kind_, fitness, best_fitness_so_far_)) {
        best_fitness_so_far_ = fitness;
        has_best_fitness_so_far_ = true;
    }
}

}
