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

DEMutation::DEMutation(std::shared_ptr<DEVariantX> variant_x,
                       std::shared_ptr<DEVariantY> variant_y,
                       std::shared_ptr<ControlMechanism<double>> f)
{
    if (!variant_x) {
        throw std::invalid_argument(
            "DEMutation requires a non-null DEVariantX.");
    }
    if (!variant_y) {
        throw std::invalid_argument(
            "DEMutation requires a non-null DEVariantY.");
    }
    if (!f) {
        throw std::invalid_argument(
            "DEMutation requires a non-null ControlMechanism<double> for F.");
    }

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
    auto parsed_variant_x =
        make_and_setup_type<DEVariantX>("DEVariantX", config, pm);
    if (!parsed_variant_x) {
        throw std::invalid_argument(
            "DEMutation requires a compatible DEVariantX.");
    }
    auto parsed_variant_y =
        make_and_setup_type<DEVariantY>("DEVariantY", config, pm);
    if (!parsed_variant_y) {
        throw std::invalid_argument(
            "DEMutation requires a compatible DEVariantY.");
    }
    auto parsed_f =
        make_and_setup_type<ControlMechanism<double>>("F", config, pm);
    if (!parsed_f) {
        throw std::invalid_argument(
            "DEMutation requires a compatible ControlMechanism<double> for \"F\".");
    }

    variant_x_ = std::move(parsed_variant_x);
    variant_y_ = std::move(parsed_variant_y);
    f_ = std::move(parsed_f);
}

void DEMutation::set_variant_x(std::shared_ptr<DEVariantX> variant_x)
{
    if (!variant_x) {
        throw std::invalid_argument(
            "DEMutation requires a non-null DEVariantX.");
    }
    variant_x_ = std::move(variant_x);
}

void DEMutation::set_variant_y(std::shared_ptr<DEVariantY> variant_y)
{
    if (!variant_y) {
        throw std::invalid_argument(
            "DEMutation requires a non-null DEVariantY.");
    }
    variant_y_ = std::move(variant_y);
}

void DEMutation::set_f(std::shared_ptr<ControlMechanism<double>> f)
{
    if (!f) {
        throw std::invalid_argument(
            "DEMutation requires a non-null ControlMechanism<double> for F.");
    }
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
    if (!variant_x_) {
        throw std::logic_error(
            "DEMutation::init() requires a non-null DEVariantX.");
    }
    if (!variant_y_) {
        throw std::logic_error(
            "DEMutation::init() requires a non-null DEVariantY.");
    }
    if (!f_ || !std::dynamic_pointer_cast<ControlMechanism<double>>(f_)) {
        throw std::logic_error(
            "DEMutation::init() requires a non-null ControlMechanism<double> for F.");
    }

    repos->parameters()->store("f", f_);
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
    if (!variant_x_) {
        throw std::logic_error(
            "DEMutation::mutate() requires a non-null DEVariantX.");
    }
    if (!variant_y_) {
        throw std::logic_error(
            "DEMutation::mutate() requires a non-null DEVariantY.");
    }
    auto f = std::dynamic_pointer_cast<ControlMechanism<double>>(f_);
    if (!f) {
        throw std::logic_error(
            "DEMutation::mutate() requires a non-null ControlMechanism<double> for F.");
    }
    if (!random_) {
        throw std::logic_error(
            "DEMutation::mutate() requires init() to bind a non-null Random.");
    }

    auto scope = repos->enter_read_only_population_scope();
    std::vector<double> stat_F;

    auto parent = repos->population();
    auto children = repos->offspring();

    std::size_t pop_size = parent->population_size();
    if (pop_size > 0) {
        f->prepare_generation(repos);
    }
    for (std::size_t target_index = 0; target_index < pop_size; target_index++) {

        repos->parameters()->store("target_index", target_index);

        std::vector<std::size_t> used_indexes{target_index};

        auto rnd_indexes = random_->sample_exclusive_indices(
                                variant_x_->number_of_indexes(),
                                0, pop_size, used_indexes);
        auto base_vector = variant_x_->base_vector(
                                            target_index, rnd_indexes, parent);

        rnd_indexes = random_->sample_exclusive_indices(
                                variant_y_->number_of_indexes(),
                                0, pop_size, used_indexes);
        auto difference_vector = variant_y_->difference_vector(rnd_indexes,
                                                               parent);

        f->prepare_individual(repos);
        auto scaling_factor = f->generate(repos);

        stat_F.push_back(scaling_factor);

        *children->at(target_index) = *mutate(base_vector,
                                              scaling_factor,
                                              difference_vector);
        // Here can NOT call f->select(repos) because offspring is incomplete
        // see DEEnvironmentalSelection::select(repos)
    }
    repos->statistics()->store_statistics_all_individuals(Statistics::Item::f, stat_F);
}

std::shared_ptr<Individual> DEMutation::mutate(
        std::shared_ptr<const Individual> base_vector,
        double F,
        const std::vector<std::shared_ptr<Individual>>& difference_vector) const
{
    auto mutant_vector = base_vector->clone();
    for (auto& diff : difference_vector) {
        *mutant_vector += (F * *diff);
    }
    return mutant_vector;
}

}
