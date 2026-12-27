#include <memory>
#include <vector>
#include <cstddef>
#include <functional>
#include <ostream>
#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>
#include "Population.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "Individual.h"

namespace adef {

Population::Population(std::size_t size,
                       std::shared_ptr<const Individual> prototype)
{
    set_individuals(size, std::move(prototype));
}

Population::Population(std::vector<std::shared_ptr<Individual>> individuals)
{
    set_individuals(std::move(individuals));
}

Population::Population(const Population& rhs)
{
    individuals_.resize(rhs.population_size());
    for (std::size_t index = 0; index < rhs.population_size(); ++index) {
        individuals_[index] = rhs.individuals_[index]->clone();
    }
}

void Population::setup(const Configuration& config, const PrototypeManager& pm)
{
    const unsigned int population_size = config.get_uint_value("population_size");
    auto individual = make_and_setup_type<Individual>("Individual", config, pm);
    if (!individual) {
        throw std::invalid_argument(
            "Configured \"Individual\" object must derive from Individual.");
    }
    set_individuals(population_size, individual);
}

void Population::set_individuals(std::size_t size,
                                 std::shared_ptr<const Individual> prototype)
{
    std::vector<std::shared_ptr<Individual>> next_individuals;
    next_individuals.reserve(size);
    if (prototype) {
        for (std::size_t index = 0; index < size; ++index) {
            next_individuals.push_back(prototype->clone());
        }
    }
    else {
        for (std::size_t index = 0; index < size; ++index) {
            next_individuals.push_back(std::make_shared<Individual>());
        }
    }
    individuals_ = std::move(next_individuals);
}

void Population::set_individuals(
    std::vector<std::shared_ptr<Individual>> individuals)
{
    for (std::size_t index = 0; index < individuals.size(); ++index) {
        if (!individuals[index]) {
            throw std::invalid_argument(
                "Population individual at index " + std::to_string(index) +
                " must not be null.");
        }
    }
    individuals_ = std::move(individuals);
}

void Population::init(std::shared_ptr<Repository> repos)
{
    for (auto& individual : individuals_) {
        individual->init(repos);
    }
}

std::shared_ptr<Population> Population::empty_clone() const
{
    auto empty_population = std::make_shared<Population>();
    empty_population->individuals_.resize(population_size());
    for (std::size_t index = 0; index < population_size(); ++index) {
        empty_population->individuals_[index] = individuals_[index]->empty_clone();
    }
    return empty_population;
}

void Population::apply_to_each_individual(
            std::function<void(std::shared_ptr<Individual>)> func)
{
    std::for_each(individuals_.begin(), individuals_.end(), func);
}

void Population::replace(std::shared_ptr<const Population> rhs)
{
    const auto source_size = rhs->individuals_.size();
    if (individuals_.size() != source_size) {
        individuals_.resize(source_size);
    }

    for (std::size_t index = 0; index < source_size; ++index) {
        individuals_[index]->replace(rhs->individuals_[index]);
    }
}

std::shared_ptr<Individual> Population::at(std::size_t index)
{
    return individuals_.at(index);
}

std::shared_ptr<const Individual> Population::at(std::size_t index) const
{
    return individuals_.at(index);
}

std::shared_ptr<Individual> Population::operator[](std::size_t index)
{
    return individuals_[index];
}

std::shared_ptr<const Individual> Population::operator[](std::size_t index) const
{
    return individuals_[index];
}

void Population::print(std::ostream& os) const
{
    for (const auto& individual : individuals_) {
        individual->print(os);
    }
    os << std::endl;
}

}
