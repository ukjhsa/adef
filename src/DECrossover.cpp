#include <cstddef>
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

namespace {

constexpr const char* kVariantZConfigKey = "DEVariantZ";
constexpr const char* kCrConfigKey = "CR";
constexpr const char* kCrParameterKey = "cr";
constexpr const char* kTargetIndexParameterKey = "target_index";

template<typename ExceptionType, typename Ptr>
void require_non_null(const Ptr& component, const char* message)
{
    if (!component) {
        throw ExceptionType(message);
    }
}

template<typename Component>
std::shared_ptr<Component> parse_required_component(
    const char* key,
    const Configuration& config,
    const PrototypeManager& pm,
    const char* error_message)
{
    auto parsed = make_and_setup_type<Component>(key, config, pm);
    require_non_null<std::invalid_argument>(parsed, error_message);
    return parsed;
}

}

DECrossover::DECrossover(std::shared_ptr<DEVariantZ> variant_z,
                         std::shared_ptr<ControlMechanism<double>> cr)
{
    require_non_null<std::invalid_argument>(
        variant_z, "DECrossover requires a non-null DEVariantZ.");
    require_non_null<std::invalid_argument>(
        cr, "DECrossover requires a non-null ControlMechanism<double> for CR.");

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
    auto parsed_variant_z = parse_required_component<DEVariantZ>(
        kVariantZConfigKey, config, pm,
        "DECrossover requires a compatible DEVariantZ.");
    auto parsed_cr = parse_required_component<ControlMechanism<double>>(
        kCrConfigKey, config, pm,
        "DECrossover requires a compatible ControlMechanism<double> for \"CR\".");

    variant_z_ = std::move(parsed_variant_z);
    cr_ = std::move(parsed_cr);
}

void DECrossover::set_variant_z(std::shared_ptr<DEVariantZ> variant_z)
{
    require_non_null<std::invalid_argument>(
        variant_z, "DECrossover requires a non-null DEVariantZ.");
    variant_z_ = std::move(variant_z);
}

void DECrossover::set_cr(std::shared_ptr<ControlMechanism<double>> cr)
{
    require_non_null<std::invalid_argument>(
        cr, "DECrossover requires a non-null ControlMechanism<double> for CR.");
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
    require_non_null<std::logic_error>(
        variant_z_, "DECrossover::init() requires a non-null DEVariantZ.");
    if (!cr_ || !std::dynamic_pointer_cast<ControlMechanism<double>>(cr_)) {
        throw std::logic_error(
            "DECrossover::init() requires a non-null ControlMechanism<double> for CR.");
    }

    variant_z_->init(repos);
    repos->parameters()->store(kCrParameterKey, cr_);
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
    require_non_null<std::logic_error>(
        variant_z_, "DECrossover::crossover() requires a non-null DEVariantZ.");
    auto cr_mechanism = std::dynamic_pointer_cast<ControlMechanism<double>>(cr_);
    require_non_null<std::logic_error>(
        cr_mechanism,
        "DECrossover::crossover() requires a non-null ControlMechanism<double> for CR.");

    auto read_only_scope = repos->enter_read_only_population_scope();
    auto parents = repos->population();
    auto offspring = repos->offspring();
    const std::size_t population_size = parents->population_size();

    std::vector<double> recorded_crossover_rates;
    recorded_crossover_rates.reserve(population_size);

    if (population_size > 0) {
        cr_mechanism->prepare_generation(repos);
    }
    for (std::size_t target_index = 0;
         target_index < population_size;
         ++target_index) {
        repos->parameters()->store(kTargetIndexParameterKey, target_index);

        cr_mechanism->prepare_individual(repos);
        const double crossover_rate = cr_mechanism->generate(repos);

        recorded_crossover_rates.push_back(crossover_rate);

        *offspring->at(target_index) = *crossover(
            offspring->at(target_index),
            parents->at(target_index),
            crossover_rate);
        // Defer cr_mechanism->select() to DEEnvironmentalSelection until offspring completes repair and evaluation.
    }
    repos->statistics()->store_statistics_all_individuals(
        Statistics::Item::cr, recorded_crossover_rates);
}

std::shared_ptr<Individual> DECrossover::crossover(
    std::shared_ptr<const Individual> mutant_vector,
    std::shared_ptr<const Individual> target_vector,
    double crossover_rate) const
{
    require_non_null<std::logic_error>(
        variant_z_, "DECrossover::crossover() requires a non-null DEVariantZ.");
    return variant_z_->crossover(mutant_vector, target_vector, crossover_rate);
}

}
