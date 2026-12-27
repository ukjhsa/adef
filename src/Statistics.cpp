#include <memory>
#include <vector>
#include <map>
#include <set>
#include <string>
#include <limits>
#include <cmath>
#include <iterator>
#include <algorithm>
#include <fstream>
#include <ostream>
#include <stdexcept>
#include <utility>
#include "Statistics.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "Population.h"
#include "Problem.h"
#include "Individual.h"

namespace adef {

namespace {

void validate_success_error(double success_error)
{
    if (!std::isfinite(success_error) || success_error < 0.0) {
        throw std::invalid_argument(
            "Statistics success_error must be finite and non-negative.");
    }
}

} // namespace

Statistics::Statistics() :
    success_error_(0.00001),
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

void Statistics::setup(const Configuration& config, const PrototypeManager& pm)
{
    (void)pm;
    auto success_error_config = config.get_config("success_error");
    const double parsed_success_error = success_error_config.is_null() ?
                        0.00001 : success_error_config.get_double_value();
    validate_success_error(parsed_success_error);

    std::vector<std::string> parsed_names;
    std::set<std::string> seen_names;
    auto item_config = config.get_config("item");
    auto item_config_size = item_config.get_array_size();
    parsed_names.reserve(item_config_size);
    for (decltype(item_config_size) idx = 0; idx < item_config_size; ++idx) {
        std::string item_name = item_config.get_string_value(idx);
        const auto found = std::find_if(
            map_item_to_name_.begin(),
            map_item_to_name_.end(),
            [&item_name](const auto& pair) {
                return pair.second == item_name;
            });
        if (found == map_item_to_name_.end()) {
            throw std::invalid_argument(
                "Invalid Statistics item name: \"" + item_name + "\".");
        }
        if (!seen_names.insert(item_name).second) {
            throw std::invalid_argument(
                "Duplicate Statistics item name: \"" + item_name + "\".");
        }
        parsed_names.push_back(std::move(item_name));
    }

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
    for (const auto& name : names_of_items_) {
        const auto found = std::find_if(
            map_item_to_name_.begin(),
            map_item_to_name_.end(),
            [&name](const auto& pair) {
                return pair.second == name;
            });
        if (found != map_item_to_name_.end()) {
            result.push_back(found->first);
        }
    }
    return result;
}

std::vector<std::string> Statistics::convert_and_validate_items(
    const std::vector<Item>& items) const
{
    std::vector<std::string> names;
    names.reserve(items.size());
    std::set<Item> seen;
    for (const auto item : items) {
        const auto found = map_item_to_name_.find(item);
        if (found == map_item_to_name_.end()) {
            throw std::invalid_argument("Invalid Statistics::Item enumerator.");
        }
        if (!seen.insert(item).second) {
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
        const double worst = problem->worst_fitness();
        return problem->problem_type() == Problem::MIN
                   ? (worst - problem->optimal_solution())
                   : (problem->optimal_solution() - worst);
    }
    return problem->error_to_optimal(best_fitness_so_far_, success_error_);
}

void Statistics::store_statistics_all_individuals(
                                         Item item,
                                         const AllIndividualsValueList& values)
{
    // get the name of the item
    std::string name = map_item_to_name_.at(item);
    // check whether the name of the item is in the statistical items
    auto result = std::find(std::begin(names_of_items_),
                            std::end(names_of_items_),
                            name);
    // if found, store it
    if (result != std::end(names_of_items_)) {
        auto search = statistics_all_individuals_.find(item);
        if (search != statistics_all_individuals_.end()) {
            search->second.push_back(values);
        }
        else {
            statistics_all_individuals_[item].push_back(values);
        }
    }
}

void Statistics::output_statistics(const std::string& prefix) const
{
    output_best_fitness(prefix);
    output_all_statistical_items(prefix);
}

void Statistics::output_all_statistical_items(const std::string& prefix) const
{
    for (auto& name : names_of_items_) {
        // find key (item) with specific element (name)
        auto result = std::find_if(std::begin(map_item_to_name_),
                                   std::end(map_item_to_name_),
                                   [&name](const auto &pair) {
                                        return pair.second == name;
                                   });
        // it should always be found
        if (result != std::end(map_item_to_name_)) {
            output_statistical_items(prefix + "_" + name + ".csv",
                        statistics_all_individuals_.at(result->first));
        }
    }
}

void Statistics::output_statistical_items(const std::string& file_name,
                    const GenerationList<AllIndividualsValueList>& data) const
{
    std::ofstream ofs(file_name);
    ofs << "Gen,";
    auto pop_size = data.front().size();
    for (decltype(pop_size) idx = 0; idx < pop_size; ++idx) {
        ofs << "ind" << idx+1 << ",";
    }
    ofs << std::endl;

    auto generation = data.size();
    for (decltype(generation) gen = 0; gen < generation; ++gen) {
        ofs << gen+1 << ",";

        for (decltype(pop_size) idx = 0; idx < pop_size; ++idx) {
            ofs << data.at(gen).at(idx) << ",";
        }
        ofs << std::endl;
    }
}

void Statistics::output_best_fitness(const std::string& prefix) const
{
    std::ofstream ofs(prefix + "_" + "best_fitness" + ".csv");
    ofs << "Gen,best_fitness" << std::endl;

    for (std::size_t gen = 0; gen < best_fitness_.size(); ++gen) {
        ofs << gen+1 << "," << best_fitness_.at(gen) << std::endl;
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
    auto pop = repos->population();
    auto pop_size = pop->population_size();
    if (pop_size == 0) {
        throw std::out_of_range("Population is empty");
    }

    const auto kind = repos->problem()
                          ? repos->problem()->problem_type()
                          : problem_kind_;
    (void)Problem::worst_fitness(kind);
    problem_kind_ = kind;

    double best = pop->at(0)->fitness();
    for (std::size_t idx = 1; idx < pop_size; ++idx) {

        auto individual_fitness = pop->at(idx)->fitness();
        if (Problem::is_better(kind, individual_fitness, best) ||
            (std::isnan(best) && !std::isnan(individual_fitness))) {
            best = individual_fitness;
        }
    }

    best_fitness_.push_back(best);
    update_best_fitness_so_far(best);
}

void Statistics::take_statistics_population(
                                 Item item,
                                 std::shared_ptr<const Population> population)
{
    auto pop_size = population->population_size();

    AllIndividualsValueList pop_fitness(pop_size);
    for (std::size_t idx = 0; idx < pop_size; ++idx) {

        auto individual_fitness = population->at(idx)->fitness();

        pop_fitness[idx] = individual_fitness;
    }
    store_statistics_all_individuals(item, pop_fitness);
}

void Statistics::update_best_fitness_so_far(double fitness)
{
    if (!has_best_fitness_so_far_ ||
        Problem::is_better(problem_kind_, fitness, best_fitness_so_far_) ||
        (std::isnan(best_fitness_so_far_) && !std::isnan(fitness))) {
        best_fitness_so_far_ = fitness;
        has_best_fitness_so_far_ = true;
    }
}

}
