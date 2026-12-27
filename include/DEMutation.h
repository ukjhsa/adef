#ifndef DE_MUTATION_H
#define DE_MUTATION_H

#include <memory>
#include <vector>
#include "Mutation.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;
class Individual;
class Random;
class DEVariantX;
class DEVariantY;
class BaseControlMechanism;
template<typename T> class ControlMechanism;

/**
@brief DEMutation mutate according to the DE algorithm.

mutate() calls ControlMechanism::prepare_generation(),
ControlMechanism::prepare_individual(), and ControlMechanism::generate() of
the parameter @em F. init() registers @em F with Repository for post-selection
feedback consolidation.

@par The configuration
DEMutation has extra configurations:
- member
    - name: "DEVariantX"
    - value: object configurations which represents DEVariantX.
- member
    - name: "DEVariantY"
    - value: object configurations which represents DEVariantY.
- member
    - name: "F"
    - value: object configurations which represents ControlMechanism.
.
See setup() for the details.
*/
class DEMutation : public Mutation
{
public:

    DEMutation() = default;
/**
@brief Construct a DEMutation directly with its variant strategies and F mechanism.

All provided @c std::shared_ptr components are stored directly without cloning.

@param variant_x Non-null DEVariantX strategy.
@param variant_y Non-null DEVariantY strategy.
@param f Non-null scaling-factor ControlMechanism.
@exception std::invalid_argument if any argument is null.
*/
    DEMutation(std::shared_ptr<DEVariantX> variant_x,
               std::shared_ptr<DEVariantY> variant_y,
               std::shared_ptr<ControlMechanism<double>> f);
    DEMutation(const DEMutation& rhs);
    DEMutation& operator=(const DEMutation& rhs) = delete;

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<DEMutation> clone() const
    {
        return std::dynamic_pointer_cast<DEMutation>(clone_impl());
    }
/**
@brief Set up the internal states.

DEMutation's configuration should be
- JSON configuration
@code
"Mutation" : {
    "classname" : "DEMutation",
    "DEVariantX" : {
        ...skip...
    },
    "DEVariantY" : {
        ...skip...
    },
    "F" : {
        ...skip...
    }
}
@endcode
.
*/
    void setup(const Configuration& config,
               const PrototypeManager& pm) override;

/**
@brief Replace DEVariantX, storing @p variant_x directly without cloning.
@exception std::invalid_argument if @p variant_x is null (preserving prior state).
*/
    void set_variant_x(std::shared_ptr<DEVariantX> variant_x);
/**
@brief Replace DEVariantY, storing @p variant_y directly without cloning.
@exception std::invalid_argument if @p variant_y is null (preserving prior state).
*/
    void set_variant_y(std::shared_ptr<DEVariantY> variant_y);
/**
@brief Replace the F ControlMechanism, storing @p f directly without cloning.
@exception std::invalid_argument if @p f is null (preserving prior state).
*/
    void set_f(std::shared_ptr<ControlMechanism<double>> f);

/// Return the configured DEVariantX (or @c nullptr if unset).
    std::shared_ptr<DEVariantX> variant_x() noexcept { return variant_x_; }
/// Return the configured DEVariantX (or @c nullptr if unset).
    std::shared_ptr<const DEVariantX> variant_x() const noexcept { return variant_x_; }
/// Return the configured DEVariantY (or @c nullptr if unset).
    std::shared_ptr<DEVariantY> variant_y() noexcept { return variant_y_; }
/// Return the configured DEVariantY (or @c nullptr if unset).
    std::shared_ptr<const DEVariantY> variant_y() const noexcept { return variant_y_; }
/// Return the configured F ControlMechanism (or @c nullptr if unset).
    std::shared_ptr<ControlMechanism<double>> f() noexcept;
/// Return the configured F ControlMechanism (or @c nullptr if unset).
    std::shared_ptr<const ControlMechanism<double>> f() const noexcept;

    void init(std::shared_ptr<Repository> repos) override;

    void mutate(std::shared_ptr<Repository> repos) const override;

/**
@brief Mutate into a new individual in DE.
@param base_vector The base vector.
@param F The scaling factor.
@param difference_vector The difference vector.
@return The mutated vector.
*/
    std::shared_ptr<Individual> mutate(
        std::shared_ptr<const Individual> base_vector,
        double F,
        const std::vector<std::shared_ptr<Individual>>& difference_vector) const;

private:

    std::shared_ptr<Random> random_;

/**
@brief The DE variant @e x.
*/
    std::shared_ptr<DEVariantX> variant_x_;
/**
@brief The DE variant @e y.
*/
    std::shared_ptr<DEVariantY> variant_y_;
/**
@brief The scaling factor used in mutation.
*/
    std::shared_ptr<BaseControlMechanism> f_;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<DEMutation>(*this);
    }
};

}

#endif
