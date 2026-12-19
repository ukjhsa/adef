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

Problem::Problem(const std::string& name) :
    name_(name), problem_kind_(MIN),
    dimension_of_decision_space_(0), boundaries_of_decision_space_(),
    dimension_of_objective_space_(0), boundaries_of_objective_space_(),
    optimal_solution_(0.0)
{
}

void Problem::setup(const Configuration& config, const PrototypeManager& pm)
{
    (void)pm;

    ProblemKind parsed_kind = MIN;
    auto kind_config = config.get_config("kind");
    if (!kind_config.is_null()) {
        if (!kind_config.is_string()) {
            throw std::domain_error("The problem type error.");
        }
        auto kind = kind_config.get_string_value();
        if (kind == "min") { parsed_kind = MIN; }
        else if (kind == "max") { parsed_kind = MAX; }
        else { throw std::domain_error("The problem type error."); }
    }

    auto dim_ds_config = config.get_config("dimension_of_decision_space");
    const unsigned int parsed_dim_ds = dim_ds_config.is_null() ?
                                        0 : dim_ds_config.get_uint_value();

    auto lb_ds_config = config.get_config("lower_bound_of_decision_space");
    const auto lb_ds = lb_ds_config.is_null() ?
                        Object{0.0} : lb_ds_config.get_value<Object>();

    auto ub_ds_config = config.get_config("upper_bound_of_decision_space");
    const auto ub_ds = ub_ds_config.is_null() ?
                        Object{0.0} : ub_ds_config.get_value<Object>();
    std::vector<Boundary> parsed_boundaries_ds(parsed_dim_ds,
                                               Boundary(lb_ds, ub_ds));

    auto dim_os_config = config.get_config("dimension_of_objective_space");
    const unsigned int parsed_dim_os = dim_os_config.is_null() ?
                                            0 : dim_os_config.get_uint_value();

    auto lb_os_config = config.get_config("lower_bound_of_objective_space");
    const auto lb_os = lb_os_config.is_null() ?
                        Object{0.0} : lb_os_config.get_value<Object>();

    auto ub_os_config = config.get_config("upper_bound_of_objective_space");
    const auto ub_os = ub_os_config.is_null() ?
                        Object{0.0} : ub_os_config.get_value<Object>();
    std::vector<Boundary> parsed_boundaries_os(parsed_dim_os,
                                               Boundary(lb_os, ub_os));

    auto optimal_config = config.get_config("optimal_solution");
    const auto parsed_optimal = optimal_config.is_null() ?
                                Object{0.0} : optimal_config.get_value<Object>();

    problem_kind_ = parsed_kind;
    dimension_of_decision_space_ = parsed_dim_ds;
    boundaries_of_decision_space_ = std::move(parsed_boundaries_ds);
    dimension_of_objective_space_ = parsed_dim_os;
    boundaries_of_objective_space_ = std::move(parsed_boundaries_os);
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

}
