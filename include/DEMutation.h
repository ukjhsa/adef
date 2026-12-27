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
@brief Differential Evolution mutation operator.

JSON keys: @c "DEVariantX" (DEVariantX), @c "DEVariantY" (DEVariantY),
@c "F" (ControlMechanism<double>).
init() stores @c "f" in Repository::parameters() and registers @c F for
post-selection consolidation. mutate() stores @c "target_index" per individual
and invokes @c F's prepare_generation(), prepare_individual(), and generate().
*/
class DEMutation : public Mutation
{
public:

    DEMutation() = default;
    /// Stores provided components directly without cloning.
    /// @exception std::invalid_argument if any argument is null.
    DEMutation(std::shared_ptr<DEVariantX> variant_x,
               std::shared_ptr<DEVariantY> variant_y,
               std::shared_ptr<ControlMechanism<double>> f);
    DEMutation(const DEMutation& rhs);
    DEMutation& operator=(const DEMutation& rhs) = delete;

    std::shared_ptr<DEMutation> clone() const
    {
        return std::dynamic_pointer_cast<DEMutation>(clone_impl());
    }

    void setup(const Configuration& config,
               const PrototypeManager& pm) override;

    /// Stores @p variant_x directly without cloning.
    /// @exception std::invalid_argument if null (preserves prior state).
    void set_variant_x(std::shared_ptr<DEVariantX> variant_x);
    /// Stores @p variant_y directly without cloning.
    /// @exception std::invalid_argument if null (preserves prior state).
    void set_variant_y(std::shared_ptr<DEVariantY> variant_y);
    /// Stores @p f directly without cloning.
    /// @exception std::invalid_argument if null (preserves prior state).
    void set_f(std::shared_ptr<ControlMechanism<double>> f);

    std::shared_ptr<DEVariantX> variant_x() noexcept { return variant_x_; }
    std::shared_ptr<const DEVariantX> variant_x() const noexcept { return variant_x_; }
    std::shared_ptr<DEVariantY> variant_y() noexcept { return variant_y_; }
    std::shared_ptr<const DEVariantY> variant_y() const noexcept { return variant_y_; }
    std::shared_ptr<ControlMechanism<double>> f() noexcept;
    std::shared_ptr<const ControlMechanism<double>> f() const noexcept;

    void init(std::shared_ptr<Repository> repos) override;

    void mutate(std::shared_ptr<Repository> repos) const override;

    std::shared_ptr<Individual> mutate(
        std::shared_ptr<const Individual> base_vector,
        double F,
        const std::vector<std::shared_ptr<Individual>>& difference_vector) const;

private:

    std::shared_ptr<Random> random_;
    std::shared_ptr<DEVariantX> variant_x_;
    std::shared_ptr<DEVariantY> variant_y_;
    std::shared_ptr<BaseControlMechanism> f_;

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<DEMutation>(*this);
    }
};

}

#endif
