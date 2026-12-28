#include <memory>
#include <vector>
#include <ostream>
#include <cstddef>
#include <cmath>
#include <stdexcept>
#include <utility>
#include "Individual.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "Problem.h"

namespace adef {

namespace {

void ensure_matching_variable_dimension(std::size_t lhs_size,
                                        std::size_t rhs_size)
{
    if (lhs_size != rhs_size) {
        throw std::logic_error("The size of two Individual are not equal");
    }
}

}

Individual::Individual(std::size_t dim_var,
                       std::size_t dim_obj,
                       double fitness) :
    variables_(dim_var, 0.0),
    objectives_(dim_obj, 0.0),
    fitness_(fitness)
{
}

Individual::Individual(std::vector<VariableType> variables,
                       std::vector<ObjectiveType> objectives,
                       double fitness) :
    variables_(std::move(variables)),
    objectives_(std::move(objectives)),
    fitness_(fitness)
{
}

void Individual::setup(const Configuration&, const PrototypeManager&)
{
    fitness_ = 0.0;
}

void Individual::init(std::shared_ptr<Repository> repos)
{
    const unsigned int variable_dimension =
        repos->problem()->dimension_of_decision_space();
    variables_.resize(variable_dimension);

    const unsigned int objective_dimension =
        repos->problem()->dimension_of_objective_space();
    objectives_.resize(objective_dimension);
}

std::shared_ptr<Individual> Individual::empty_clone() const
{
    auto empty_individual = std::make_shared<Individual>();
    empty_individual->variables_.resize(variables_.size());
    empty_individual->objectives_.resize(objectives_.size());
    empty_individual->fitness_ = 0.0;
    return empty_individual;
}

bool Individual::is_valid(std::shared_ptr<const Problem> problem) const
{
    const auto dimension_count = problem->dimension_of_decision_space();
    for (unsigned int dimension = 0;
         dimension < dimension_count;
         ++dimension) {
        if (!is_valid(dimension, problem)) {
            return false;
        }
    }
    return true;
}

bool Individual::is_valid(std::size_t dimension,
                          std::shared_ptr<const Problem> problem) const
{
    const auto lower_bound = problem->lower_bound_of_decision_space(dimension);
    const auto upper_bound = problem->upper_bound_of_decision_space(dimension);
    const auto value = variables(dimension);
    return std::islessequal(lower_bound, value) &&
           std::islessequal(value, upper_bound);
}

void Individual::replace(std::shared_ptr<const Individual> rhs)
{
    variables_ = rhs->variables_;
    objectives_ = rhs->objectives_;
    fitness_ = rhs->fitness_;
}

void Individual::resize_variables(std::size_t size)
{
    variables_.resize(size, 0.0);
}

void Individual::set_variables(std::vector<VariableType> variables)
{
    variables_ = std::move(variables);
}

typename Individual::VariableType& Individual::variables(std::size_t index)
{
    return variables_.at(index);
}

const typename Individual::VariableType& Individual::variables(std::size_t index) const
{
    return variables_.at(index);
}

void Individual::resize_objectives(std::size_t size)
{
    objectives_.resize(size, 0.0);
}

void Individual::set_objectives(std::vector<ObjectiveType> objectives)
{
    objectives_ = std::move(objectives);
}

typename Individual::ObjectiveType& Individual::objectives(std::size_t index)
{
    return objectives_.at(index);
}

const typename Individual::ObjectiveType& Individual::objectives(std::size_t index) const
{
    return objectives_.at(index);
}

Individual& Individual::operator=(const Individual& rhs)
{
    Individual copy(rhs);
    std::swap(variables_, copy.variables_);
    std::swap(objectives_, copy.objectives_);
    std::swap(fitness_, copy.fitness_);
    return *this;
}

Individual& Individual::operator+=(const Individual& rhs)
{
    const std::size_t variable_count = dimension_of_variable();
    ensure_matching_variable_dimension(variable_count, rhs.dimension_of_variable());
    for (std::size_t dimension = 0; dimension < variable_count; ++dimension) {
        variables_[dimension] += rhs.variables_[dimension];
    }
    return *this;
}

Individual& Individual::operator-=(const Individual& rhs)
{
    const std::size_t variable_count = dimension_of_variable();
    ensure_matching_variable_dimension(variable_count, rhs.dimension_of_variable());
    for (std::size_t dimension = 0; dimension < variable_count; ++dimension) {
        variables_[dimension] -= rhs.variables_[dimension];
    }
    return *this;
}

void Individual::print(std::ostream& os) const
{
    for (auto variable : variables_) {
        os << variable << " ";
    }
    os << std::endl;
}

Individual operator+(const Individual& lhs, const Individual& rhs)
{
    Individual result(lhs);
    return result += rhs;
}

Individual operator-(const Individual& lhs, const Individual& rhs)
{
    Individual result(lhs);
    return result -= rhs;
}

Individual operator*(const Individual& lhs, double value)
{
    Individual scaled(lhs);
    for (std::size_t dimension = 0; dimension < scaled.dimension_of_variable(); ++dimension) {
        scaled.variables(dimension) *= value;
    }
    return scaled;
}

Individual operator*(double value, const Individual& rhs)
{
    return rhs * value;
}

}
