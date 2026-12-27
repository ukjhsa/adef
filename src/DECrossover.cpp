#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>
#include "DECrossover.h"
#include "DEVariantZ.h"
#include "cm/ControlMechanism.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "Population.h"
#include "Individual.h"
#include "Parameters.h"
#include "Statistics.h"

namespace adef {

DECrossover::DECrossover(std::shared_ptr<DEVariantZ> variant_z,
                         std::shared_ptr<ControlMechanism<double>> cr)
{
    if (!variant_z) {
        throw std::invalid_argument(
            "DECrossover requires a non-null DEVariantZ.");
    }
    if (!cr) {
        throw std::invalid_argument(
            "DECrossover requires a non-null ControlMechanism<double> for CR.");
    }

    variant_z_ = std::move(variant_z);
    cr_ = std::move(cr);
}

DECrossover::DECrossover(const DECrossover& rhs) :
    Crossover(rhs)
{
    if (rhs.variant_z_) { variant_z_ = rhs.variant_z_->clone(); }
    if (rhs.cr_) { cr_ = rhs.cr_->clone(); }
}

void DECrossover::setup(const Configuration& config, const PrototypeManager& pm)
{
    auto parsed_variant_z =
        make_and_setup_type<DEVariantZ>("DEVariantZ", config, pm);
    if (!parsed_variant_z) {
        throw std::invalid_argument(
            "DECrossover requires a compatible DEVariantZ.");
    }
    auto parsed_cr =
        make_and_setup_type<ControlMechanism<double>>("CR", config, pm);
    if (!parsed_cr) {
        throw std::invalid_argument(
            "DECrossover requires a compatible ControlMechanism<double> for \"CR\".");
    }

    variant_z_ = std::move(parsed_variant_z);
    cr_ = std::move(parsed_cr);
}

void DECrossover::set_variant_z(std::shared_ptr<DEVariantZ> variant_z)
{
    if (!variant_z) {
        throw std::invalid_argument(
            "DECrossover requires a non-null DEVariantZ.");
    }
    variant_z_ = std::move(variant_z);
}

void DECrossover::set_cr(std::shared_ptr<ControlMechanism<double>> cr)
{
    if (!cr) {
        throw std::invalid_argument(
            "DECrossover requires a non-null ControlMechanism<double> for CR.");
    }
    cr_ = std::move(cr);
}

std::shared_ptr<ControlMechanism<double>> DECrossover::cr() noexcept
{
    return std::dynamic_pointer_cast<ControlMechanism<double>>(cr_);
}

std::shared_ptr<const ControlMechanism<double>> DECrossover::cr() const noexcept
{
    return std::dynamic_pointer_cast<const ControlMechanism<double>>(cr_);
}

void DECrossover::init(std::shared_ptr<Repository> repos)
{
    if (!repos || !repos->parameters()) {
        throw std::logic_error(
            "DECrossover::init() requires a Repository with non-null Parameters.");
    }
    if (!variant_z_) {
        throw std::logic_error(
            "DECrossover::init() requires a non-null DEVariantZ.");
    }
    if (!cr_ || !std::dynamic_pointer_cast<ControlMechanism<double>>(cr_)) {
        throw std::logic_error(
            "DECrossover::init() requires a non-null ControlMechanism<double> for CR.");
    }

    variant_z_->init(repos);
    repos->parameters()->store("cr", cr_);
    cr_->init(repos);
    repos->register_control_mechanism(cr_);
}

void DECrossover::crossover(std::shared_ptr<Repository> repos) const
{
    if (!repos || !repos->population() || !repos->offspring() ||
        !repos->parameters() || !repos->statistics()) {
        throw std::logic_error(
            "DECrossover::crossover() requires an initialized Repository.");
    }
    if (!variant_z_) {
        throw std::logic_error(
            "DECrossover::crossover() requires a non-null DEVariantZ.");
    }
    auto cr = std::dynamic_pointer_cast<ControlMechanism<double>>(cr_);
    if (!cr) {
        throw std::logic_error(
            "DECrossover::crossover() requires a non-null ControlMechanism<double> for CR.");
    }

    auto scope = repos->enter_read_only_population_scope();
    std::vector<double> stat_CR;

    auto target = repos->population();
    auto trial = repos->offspring();
    std::size_t pop_size = target->population_size();

    if (pop_size > 0) {
        cr->prepare_generation(repos);
    }
    for (std::size_t idx = 0; idx < pop_size; ++idx) {

        repos->parameters()->store("target_index", idx);

        cr->prepare_individual(repos);
        auto crossover_rate = cr->generate(repos);

        stat_CR.push_back(crossover_rate);

        *trial->at(idx) = *crossover(trial->at(idx),
                                     target->at(idx),
                                     crossover_rate);
        // Here can NOT call cr->select(repos) because offspring is incomplete
        // see DEEnvironmentalSelection::select(repos)
    }
    repos->statistics()->store_statistics_all_individuals(Statistics::Item::cr, stat_CR);
}

std::shared_ptr<Individual> DECrossover::crossover(
                                std::shared_ptr<const Individual> mutant_vector,
                                std::shared_ptr<const Individual> target_vector,
                                double crossover_rate) const
{
    if (!variant_z_) {
        throw std::logic_error(
            "DECrossover::crossover() requires a non-null DEVariantZ.");
    }
    return variant_z_->crossover(mutant_vector, target_vector, crossover_rate);
}

}
