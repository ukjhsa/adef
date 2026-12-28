#include <memory>
#include <string>
#include <vector>
#include <cstddef>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>
#include "Problem.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "Individual.h"
#include "Random.h"

namespace adef {

namespace {

struct SpaceConfig
{
    unsigned int dimension = 0;
    std::vector<Problem::Boundary> boundaries;
};

void validate_problem_kind(Problem::ProblemKind kind)
{
    if (kind != Problem::MIN && kind != Problem::MAX) {
        throw std::domain_error("The problem type error.");
    }
}

void validate_boundary(Problem::Object lower_bound,
                       Problem::Object upper_bound,
                       const char* space_name)
{
    if (!std::isfinite(lower_bound) || !std::isfinite(upper_bound)) {
        throw std::invalid_argument(
            std::string("Problem ") + space_name +
            " bounds must be finite.");
    }
    if (lower_bound > upper_bound) {
        throw std::invalid_argument(
            std::string("Problem ") + space_name +
            " lower_bound must be less than or equal to upper_bound.");
    }
}

void validate_boundaries(const std::vector<Problem::Boundary>& boundaries,
                         const char* space_name)
{
    if (boundaries.size() > std::numeric_limits<unsigned int>::max()) {
        throw std::invalid_argument(
            std::string("Problem ") + space_name +
            " dimension exceeds unsigned int limit.");
    }
    for (const auto& boundary : boundaries) {
        validate_boundary(boundary.lower_bound_,
                          boundary.upper_bound_,
                          space_name);
    }
}

void validate_optimal_solution(Problem::Object optimal)
{
    if (!std::isfinite(optimal)) {
        throw std::invalid_argument("Problem optimal_solution must be finite.");
    }
}

Problem::ProblemKind parse_problem_kind(const Configuration& config)
{
    auto kind_config = config.get_config("kind");
    if (kind_config.is_null()) {
        return Problem::MIN;
    }
    if (!kind_config.is_string()) {
        throw std::domain_error("The problem type error.");
    }
    const std::string kind = kind_config.get_string_value();
    if (kind == "min") {
        return Problem::MIN;
    }
    if (kind == "max") {
        return Problem::MAX;
    }
    throw std::domain_error("The problem type error.");
}

SpaceConfig parse_space_config(const Configuration& config,
                               const char* dimension_key,
                               const char* lower_bound_key,
                               const char* upper_bound_key,
                               const char* space_name)
{
    auto dimension_config = config.get_config(dimension_key);
    const unsigned int dimension =
        dimension_config.is_null() ? 0 : dimension_config.get_uint_value();

    auto lower_bound_config = config.get_config(lower_bound_key);
    const auto lower_bound = lower_bound_config.is_null()
        ? Problem::Object{0.0}
        : lower_bound_config.get_value<Problem::Object>();

    auto upper_bound_config = config.get_config(upper_bound_key);
    const auto upper_bound = upper_bound_config.is_null()
        ? Problem::Object{0.0}
        : upper_bound_config.get_value<Problem::Object>();

    validate_boundary(lower_bound, upper_bound, space_name);
    return {dimension,
            std::vector<Problem::Boundary>(
                dimension, Problem::Boundary(lower_bound, upper_bound))};
}

}

Problem::Problem(const std::string& name) :
    name_(name), problem_kind_(MIN),
    dimension_of_decision_space_(0), boundaries_of_decision_space_(),
    dimension_of_objective_space_(0), boundaries_of_objective_space_(),
    optimal_solution_(0.0)
{
}

void Problem::setup(const Configuration& config, const PrototypeManager&)
{
    const ProblemKind parsed_kind = parse_problem_kind(config);
    SpaceConfig decision_space = parse_space_config(
        config,
        "dimension_of_decision_space",
        "lower_bound_of_decision_space",
        "upper_bound_of_decision_space",
        "decision space");
    SpaceConfig objective_space = parse_space_config(
        config,
        "dimension_of_objective_space",
        "lower_bound_of_objective_space",
        "upper_bound_of_objective_space",
        "objective space");

    auto optimal_config = config.get_config("optimal_solution");
    const auto parsed_optimal = optimal_config.is_null()
        ? Object{0.0}
        : optimal_config.get_value<Object>();
    validate_optimal_solution(parsed_optimal);

    problem_kind_ = parsed_kind;
    dimension_of_decision_space_ = decision_space.dimension;
    boundaries_of_decision_space_ = std::move(decision_space.boundaries);
    dimension_of_objective_space_ = objective_space.dimension;
    boundaries_of_objective_space_ = std::move(objective_space.boundaries);
    optimal_solution_ = parsed_optimal;
}

bool Problem::is_better(ProblemKind kind, Object lhs, Object rhs)
{
    switch (kind) {
    case MIN:
        return lhs < rhs;
    case MAX:
        return lhs > rhs;
    default:
        throw std::domain_error("The problem type error.");
    }
}

bool Problem::is_better_or_equal(ProblemKind kind, Object lhs, Object rhs)
{
    switch (kind) {
    case MIN:
        return lhs <= rhs;
    case MAX:
        return lhs >= rhs;
    default:
        throw std::domain_error("The problem type error.");
    }
}

Problem::Object Problem::improvement(ProblemKind kind,
                                     Object parent_fitness,
                                     Object offspring_fitness)
{
    switch (kind) {
    case MIN:
        return parent_fitness - offspring_fitness;
    case MAX:
        return offspring_fitness - parent_fitness;
    default:
        throw std::domain_error("The problem type error.");
    }
}

Problem::Object Problem::worst_fitness(ProblemKind kind)
{
    switch (kind) {
    case MIN:
        return std::numeric_limits<Object>::max();
    case MAX:
        return std::numeric_limits<Object>::lowest();
    default:
        throw std::domain_error("The problem type error.");
    }
}

bool Problem::is_optimal_reached(ProblemKind kind,
                                 Object fitness,
                                 Object optimal,
                                 Object success_error)
{
    return is_better(kind, fitness, optimal) ||
           std::abs(fitness - optimal) < success_error;
}

Problem::Object Problem::error_to_optimal(ProblemKind kind,
                                          Object fitness,
                                          Object optimal,
                                          Object success_error)
{
    if (is_optimal_reached(kind, fitness, optimal, success_error)) {
        return Object{0.0};
    }
    switch (kind) {
    case MIN:
        return fitness - optimal;
    case MAX:
        return optimal - fitness;
    default:
        throw std::domain_error("The problem type error.");
    }
}

void Problem::init(std::shared_ptr<Repository> repos)
{
    random_ = repos->random();
}

void Problem::evaluate(std::shared_ptr<Individual> individual) const
{
    evaluation_function(individual);
}

Problem::Object Problem::lower_bound_of_decision_space(std::size_t dimension) const
{
    return boundaries_of_decision_space_.at(dimension).lower_bound_;
}

Problem::Object Problem::upper_bound_of_decision_space(std::size_t dimension) const
{
    return boundaries_of_decision_space_.at(dimension).upper_bound_;
}

Problem::Object Problem::lower_bound_of_objective_space(std::size_t dimension) const
{
    return boundaries_of_objective_space_.at(dimension).lower_bound_;
}

Problem::Object Problem::upper_bound_of_objective_space(std::size_t dimension) const
{
    return boundaries_of_objective_space_.at(dimension).upper_bound_;
}

void Problem::set_problem_kind(ProblemKind kind)
{
    validate_problem_kind(kind);
    problem_kind_ = kind;
}

void Problem::set_decision_space(unsigned int dimension,
                                 Object lower_bound,
                                 Object upper_bound)
{
    validate_boundary(lower_bound, upper_bound, "decision space");
    std::vector<Boundary> next_boundaries(dimension,
                                          Boundary(lower_bound, upper_bound));
    dimension_of_decision_space_ = dimension;
    boundaries_of_decision_space_ = std::move(next_boundaries);
}

void Problem::set_decision_space(std::vector<Boundary> boundaries)
{
    validate_boundaries(boundaries, "decision space");
    dimension_of_decision_space_ = static_cast<unsigned int>(boundaries.size());
    boundaries_of_decision_space_ = std::move(boundaries);
}

void Problem::set_objective_space(unsigned int dimension,
                                  Object lower_bound,
                                  Object upper_bound)
{
    validate_boundary(lower_bound, upper_bound, "objective space");
    std::vector<Boundary> next_boundaries(dimension,
                                          Boundary(lower_bound, upper_bound));
    dimension_of_objective_space_ = dimension;
    boundaries_of_objective_space_ = std::move(next_boundaries);
}

void Problem::set_objective_space(std::vector<Boundary> boundaries)
{
    validate_boundaries(boundaries, "objective space");
    dimension_of_objective_space_ = static_cast<unsigned int>(boundaries.size());
    boundaries_of_objective_space_ = std::move(boundaries);
}

void Problem::set_optimal_solution(Object optimal)
{
    validate_optimal_solution(optimal);
    optimal_solution_ = optimal;
}

}
