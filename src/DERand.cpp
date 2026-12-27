#include <cstddef>
#include <memory>
#include <vector>
#include "DERand.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Individual.h"
#include "Population.h"

namespace adef {

namespace {

constexpr unsigned int kRequiredRandomIndexCount = 1;

}

void DERand::setup(const Configuration&, const PrototypeManager&)
{
}

unsigned int DERand::number_of_indexes() const
{
    return kRequiredRandomIndexCount;
}

std::shared_ptr<Individual> DERand::base_vector(
    std::size_t,
    const std::vector<std::size_t>& random_indexes,
    std::shared_ptr<const Population> population) const
{
    const std::size_t selected_index = random_indexes.front();
    return population->at(selected_index)->clone();
}

}
