#include <cstddef>
#include <memory>
#include <stdexcept>
#include <vector>
#include "DEVariantY.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Individual.h"
#include "Population.h"

namespace adef {

namespace {

constexpr unsigned int kIndicesPerDifferenceVector = 2;
constexpr const char* kDifferenceVectorCountKey = "number_of_difference_vector";

void validate_difference_index_count(std::size_t index_count,
                                     unsigned int difference_vector_count)
{
    if ((index_count % kIndicesPerDifferenceVector) != 0) {
        throw std::logic_error("The number of random indexes required by \
                               difference vector is not even.");
    }
    if ((index_count % difference_vector_count) != 0) {
        throw std::logic_error("The number of random indexes required by \
                               difference vector is not to be divisible by \
                               the number of difference vector.");
    }
}

}

DEVariantY::DEVariantY(unsigned int number_of_difference_vector)
{
    set_number_of_difference_vector(number_of_difference_vector);
}

void DEVariantY::setup(const Configuration& config, const PrototypeManager&)
{
    const unsigned int parsed =
        config.get_uint_value(kDifferenceVectorCountKey);
    set_number_of_difference_vector(parsed);
}

void DEVariantY::set_number_of_difference_vector(
    unsigned int number_of_difference_vector)
{
    if (number_of_difference_vector == 0) {
        throw std::invalid_argument(
            "DEVariantY number_of_difference_vector must be greater than 0.");
    }
    number_of_difference_vector_ = number_of_difference_vector;
}

unsigned int DEVariantY::number_of_indexes() const
{
    return kIndicesPerDifferenceVector * number_of_difference_vector_;
}

std::vector<std::shared_ptr<Individual>> DEVariantY::difference_vector(
    const std::vector<std::size_t>& random_indexes,
    std::shared_ptr<const Population> population) const
{
    const std::size_t index_count = random_indexes.size();
    validate_difference_index_count(index_count, number_of_difference_vector_);

    std::vector<std::shared_ptr<Individual>> differences;
    differences.reserve(number_of_difference_vector_);

    for (std::size_t pair_start = 0;
         pair_start < index_count && (pair_start + 1) < index_count;
         pair_start += kIndicesPerDifferenceVector) {
        differences.push_back(make_difference(
            population->at(random_indexes[pair_start]),
            population->at(random_indexes[pair_start + 1])));
    }
    return differences;
}

std::shared_ptr<Individual> DEVariantY::make_difference(
    std::shared_ptr<const Individual> terminal,
    std::shared_ptr<const Individual> initial) const
{
    auto difference = terminal->empty_clone();
    *difference = *terminal - *initial;
    return difference;
}

}
