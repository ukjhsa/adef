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
@brief Differential Evolution crossover operator.

JSON keys: @c "DEVariantZ" (DEVariantZ), @c "CR" (ControlMechanism<double>).
init() stores @c "cr" in Repository::parameters() and registers @c CR for
post-selection consolidation. crossover() stores @c "target_index" per
individual and invokes @c CR's prepare_generation(), prepare_individual(),
and generate().
*/
class DECrossover : public Crossover
{
public:

    DECrossover() = default;
    /// Stores provided components directly without cloning.
    /// @exception std::invalid_argument if either argument is null.
    DECrossover(std::shared_ptr<DEVariantZ> variant_z,
                std::shared_ptr<ControlMechanism<double>> cr);
    DECrossover(const DECrossover& rhs);
    DECrossover& operator=(const DECrossover& rhs) = delete;

    std::shared_ptr<DECrossover> clone() const
    {
        return std::dynamic_pointer_cast<DECrossover>(clone_impl());
    }

    void setup(const Configuration& config,
               const PrototypeManager& pm) override;

    /// Stores @p variant_z directly without cloning.
    /// @exception std::invalid_argument if null (preserves prior state).
    void set_variant_z(std::shared_ptr<DEVariantZ> variant_z);
    /// Stores @p cr directly without cloning.
    /// @exception std::invalid_argument if null (preserves prior state).
    void set_cr(std::shared_ptr<ControlMechanism<double>> cr);

    std::shared_ptr<DEVariantZ> variant_z() noexcept { return variant_z_; }
    std::shared_ptr<const DEVariantZ> variant_z() const noexcept { return variant_z_; }
    std::shared_ptr<ControlMechanism<double>> cr() noexcept;
    std::shared_ptr<const ControlMechanism<double>> cr() const noexcept;

    void init(std::shared_ptr<Repository> repos) override;

    void crossover(std::shared_ptr<Repository> repos) const override;

    /// @exception std::logic_error if DEVariantZ is null.
    std::shared_ptr<Individual> crossover(
        std::shared_ptr<const Individual> mutant_vector,
        std::shared_ptr<const Individual> target_vector,
        double crossover_rate) const;

private:

    std::shared_ptr<DEVariantZ> variant_z_;
    std::shared_ptr<BaseControlMechanism> cr_;

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<DECrossover>(*this);
    }
};

}

#endif
