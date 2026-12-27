#ifndef DE_CROSSOVER_H
#define DE_CROSSOVER_H

#include <memory>
#include "Crossover.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;
class Individual;
class DEVariantZ;
class BaseControlMechanism;
template<typename T> class ControlMechanism;

/**
@brief DECrossover controls the crossover flow according to the DE algorithm.

crossover() calls ControlMechanism::prepare_generation(),
ControlMechanism::prepare_individual(), and ControlMechanism::generate() of
the parameter @em CR. init() registers @em CR with Repository for post-selection
feedback consolidation.

@par The configuration
DECrossover has extra configurations:
- member
    - name: "DEVariantZ"
    - value: object configurations which represents DEVariantZ.
- member
    - name: "CR"
    - value: object configurations which represents ControlMechanism.
.
See setup() for the details.
*/
class DECrossover : public Crossover
{
public:

    DECrossover() = default;
/**
@brief Construct a DECrossover directly with its variant strategy and CR mechanism.

All provided @c std::shared_ptr components are stored directly without cloning.

@param variant_z Non-null DEVariantZ strategy.
@param cr Non-null crossover-rate ControlMechanism.
@exception std::invalid_argument if either argument is null.
*/
    DECrossover(std::shared_ptr<DEVariantZ> variant_z,
                std::shared_ptr<ControlMechanism<double>> cr);
    DECrossover(const DECrossover& rhs);
    DECrossover& operator=(const DECrossover& rhs) = delete;

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<DECrossover> clone() const
    {
        return std::dynamic_pointer_cast<DECrossover>(clone_impl());
    }
/**
@brief Set up the internal states.

DECrossover's configuration should be
- JSON configuration
@code
"Crossover" : {
    "classname" : "DECrossover",
    "DEVariantZ" : {
        ...skip...
    },
    "CR" : {
        ...skip...
    }
}
@endcode
.
*/
    void setup(const Configuration& config,
               const PrototypeManager& pm) override;

/**
@brief Replace DEVariantZ, storing @p variant_z directly without cloning.
@exception std::invalid_argument if @p variant_z is null (preserving prior state).
*/
    void set_variant_z(std::shared_ptr<DEVariantZ> variant_z);
/**
@brief Replace the CR ControlMechanism, storing @p cr directly without cloning.
@exception std::invalid_argument if @p cr is null (preserving prior state).
*/
    void set_cr(std::shared_ptr<ControlMechanism<double>> cr);

/// Return the configured DEVariantZ (or @c nullptr if unset).
    std::shared_ptr<DEVariantZ> variant_z() noexcept { return variant_z_; }
/// Return the configured DEVariantZ (or @c nullptr if unset).
    std::shared_ptr<const DEVariantZ> variant_z() const noexcept { return variant_z_; }
/// Return the configured CR ControlMechanism (or @c nullptr if unset).
    std::shared_ptr<ControlMechanism<double>> cr() noexcept;
/// Return the configured CR ControlMechanism (or @c nullptr if unset).
    std::shared_ptr<const ControlMechanism<double>> cr() const noexcept;

    void init(std::shared_ptr<Repository> repos) override;

    void crossover(std::shared_ptr<Repository> repos) const override;

/**
@brief Exchange and produce a child in DE.
@param mutant_vector The mutated vector.
@param target_vector The target vector.
@param crossover_rate The crossover probability.
@return The trial vector.
*/
    std::shared_ptr<Individual> crossover(
                                std::shared_ptr<const Individual> mutant_vector,
                                std::shared_ptr<const Individual> target_vector,
                                double crossover_rate) const;

private:

/**
@brief The DE variant @e z.
*/
    std::shared_ptr<DEVariantZ> variant_z_;
/**
@brief The crossover probability used in crossover.
*/
    std::shared_ptr<BaseControlMechanism> cr_;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<DECrossover>(*this);
    }
};

}

#endif
