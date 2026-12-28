#include <cstddef>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>
#include "DEMutation.h"
#include "DEVariantX.h"
#include "DEVariantY.h"
#include "cm/ControlMechanism.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "Individual.h"
#include "Population.h"
#include "Statistics.h"
#include "Random.h"

namespace adef {

namespace {

constexpr const char* kVariantXConfigKey = "DEVariantX";
constexpr const char* kVariantYConfigKey = "DEVariantY";
constexpr const char* kFConfigKey = "F";
constexpr const char* kFParameterKey = "f";
constexpr const char* kTargetIndexParameterKey = "target_index";

struct MutationVectors
{
    std::shared_ptr<Individual> base_vector;
    std::vector<std::shared_ptr<Individual>> difference_vectors;
};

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

MutationVectors sample_mutation_vectors(
    std::size_t target_index,
    std::size_t population_size,
    const std::shared_ptr<const Population>& parents,
    const DEVariantX& variant_x,
    const DEVariantY& variant_y,
    Random& random)
{
    std::vector<std::size_t> excluded_indices{target_index};

    const auto base_indices = random.sample_exclusive_indices(
        variant_x.number_of_indexes(), 0, population_size, excluded_indices);
    auto base_vector = variant_x.base_vector(target_index, base_indices, parents);

    const auto difference_indices = random.sample_exclusive_indices(
        variant_y.number_of_indexes(), 0, population_size, excluded_indices);
    auto difference_vectors =
        variant_y.difference_vector(difference_indices, parents);

    return {std::move(base_vector), std::move(difference_vectors)};
}

}

DEMutation::DEMutation(std::shared_ptr<DEVariantX> variant_x,
                       std::shared_ptr<DEVariantY> variant_y,
                       std::shared_ptr<ControlMechanism<double>> f)
{
    require_non_null<std::invalid_argument>(
        variant_x, "DEMutation requires a non-null DEVariantX.");
    require_non_null<std::invalid_argument>(
        variant_y, "DEMutation requires a non-null DEVariantY.");
    require_non_null<std::invalid_argument>(
        f, "DEMutation requires a non-null ControlMechanism<double> for F.");

    variant_x_ = std::move(variant_x);
    variant_y_ = std::move(variant_y);
    f_ = std::move(f);
}

DEMutation::DEMutation(const DEMutation& rhs) :
    Mutation(rhs)
{
    if (rhs.variant_x_) { variant_x_ = rhs.variant_x_->clone(); }
    if (rhs.variant_y_) { variant_y_ = rhs.variant_y_->clone(); }
    if (rhs.f_) { f_ = rhs.f_->clone(); }
}

void DEMutation::setup(const Configuration& config,
                       const PrototypeManager& pm)
{
    auto parsed_variant_x = parse_required_component<DEVariantX>(
        kVariantXConfigKey, config, pm,
        "DEMutation requires a compatible DEVariantX.");
    auto parsed_variant_y = parse_required_component<DEVariantY>(
        kVariantYConfigKey, config, pm,
        "DEMutation requires a compatible DEVariantY.");
    auto parsed_f = parse_required_component<ControlMechanism<double>>(
        kFConfigKey, config, pm,
        "DEMutation requires a compatible ControlMechanism<double> for \"F\".");

    variant_x_ = std::move(parsed_variant_x);
    variant_y_ = std::move(parsed_variant_y);
    f_ = std::move(parsed_f);
}

void DEMutation::set_variant_x(std::shared_ptr<DEVariantX> variant_x)
{
    require_non_null<std::invalid_argument>(
        variant_x, "DEMutation requires a non-null DEVariantX.");
    variant_x_ = std::move(variant_x);
}

void DEMutation::set_variant_y(std::shared_ptr<DEVariantY> variant_y)
{
    require_non_null<std::invalid_argument>(
        variant_y, "DEMutation requires a non-null DEVariantY.");
    variant_y_ = std::move(variant_y);
}

void DEMutation::set_f(std::shared_ptr<ControlMechanism<double>> f)
{
    require_non_null<std::invalid_argument>(
        f, "DEMutation requires a non-null ControlMechanism<double> for F.");
    f_ = std::move(f);
}

std::shared_ptr<ControlMechanism<double>> DEMutation::f() noexcept
{
    return std::dynamic_pointer_cast<ControlMechanism<double>>(f_);
}

std::shared_ptr<const ControlMechanism<double>> DEMutation::f() const noexcept
{
    return std::dynamic_pointer_cast<const ControlMechanism<double>>(f_);
}

void DEMutation::init(std::shared_ptr<Repository> repos)
{
    if (!repos || !repos->parameters()) {
        throw std::logic_error(
            "DEMutation::init() requires a Repository with non-null Parameters.");
    }
    require_non_null<std::logic_error>(
        variant_x_, "DEMutation::init() requires a non-null DEVariantX.");
    require_non_null<std::logic_error>(
        variant_y_, "DEMutation::init() requires a non-null DEVariantY.");
    if (!f_ || !std::dynamic_pointer_cast<ControlMechanism<double>>(f_)) {
        throw std::logic_error(
            "DEMutation::init() requires a non-null ControlMechanism<double> for F.");
    }

    repos->parameters()->store(kFParameterKey, f_);
    f_->init(repos);
    repos->register_control_mechanism(f_);

    random_ = repos->random();
}

void DEMutation::mutate(std::shared_ptr<Repository> repos) const
{
    if (!repos || !repos->population() || !repos->offspring() ||
        !repos->parameters() || !repos->statistics()) {
        throw std::logic_error(
            "DEMutation::mutate() requires an initialized Repository.");
    }
    require_non_null<std::logic_error>(
        variant_x_, "DEMutation::mutate() requires a non-null DEVariantX.");
    require_non_null<std::logic_error>(
        variant_y_, "DEMutation::mutate() requires a non-null DEVariantY.");
    auto f_mechanism = std::dynamic_pointer_cast<ControlMechanism<double>>(f_);
    require_non_null<std::logic_error>(
        f_mechanism,
        "DEMutation::mutate() requires a non-null ControlMechanism<double> for F.");
    require_non_null<std::logic_error>(
        random_,
        "DEMutation::mutate() requires init() to bind a non-null Random.");

    auto read_only_scope = repos->enter_read_only_population_scope();
    auto parents = repos->population();
    auto offspring = repos->offspring();
    const std::size_t population_size = parents->population_size();

    std::vector<double> recorded_scaling_factors;
    recorded_scaling_factors.reserve(population_size);

    if (population_size > 0) {
        f_mechanism->prepare_generation(repos);
    }
    for (std::size_t target_index = 0;
         target_index < population_size;
         ++target_index) {
        repos->parameters()->store(kTargetIndexParameterKey, target_index);

        const auto vectors = sample_mutation_vectors(
            target_index, population_size, parents,
            *variant_x_, *variant_y_, *random_);

        f_mechanism->prepare_individual(repos);
        const double scaling_factor = f_mechanism->generate(repos);

        recorded_scaling_factors.push_back(scaling_factor);

        *offspring->at(target_index) = *mutate(
            vectors.base_vector, scaling_factor, vectors.difference_vectors);
        // Defer f_mechanism->select() to DEEnvironmentalSelection until offspring completes crossover, repair, and evaluation.
    }
    repos->statistics()->store_statistics_all_individuals(
        Statistics::Item::f, recorded_scaling_factors);
}

std::shared_ptr<Individual> DEMutation::mutate(
        std::shared_ptr<const Individual> base_vector,
        double F,
        const std::vector<std::shared_ptr<Individual>>& difference_vector) const
{
    auto mutant_vector = base_vector->clone();
    for (const auto& difference : difference_vector) {
        *mutant_vector += (F * *difference);
    }
    return mutant_vector;
}

}
