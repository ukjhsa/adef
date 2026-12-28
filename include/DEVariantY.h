#ifndef DE_VARIANT_Y_H
#define DE_VARIANT_Y_H

#include <memory>
#include <vector>
#include "Prototype.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Individual;
class Population;

/**
@brief Computes DE mutation difference vectors (the 'y' in DE/x/y/z).

JSON key: @c "number_of_difference_vector" (positive unsigned int, default 1).
*/
class DEVariantY : public Prototype
{
public:

    DEVariantY() = default;
    /// @exception std::invalid_argument if @p number_of_difference_vector == 0.
    explicit DEVariantY(unsigned int number_of_difference_vector);
    DEVariantY(const DEVariantY& rhs) = default;
    virtual ~DEVariantY() = default;

    std::shared_ptr<DEVariantY> clone() const
    {
        return std::dynamic_pointer_cast<DEVariantY>(clone_impl());
    }

    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override;

    /// @exception std::invalid_argument if @p number_of_difference_vector == 0 (preserves prior state).
    void set_number_of_difference_vector(unsigned int number_of_difference_vector);

    unsigned int number_of_difference_vector() const noexcept
    {
        return number_of_difference_vector_;
    }

    virtual unsigned int number_of_indexes() const;

    /// @exception std::logic_error if @p random_indexes.size() is odd or not divisible by number_of_difference_vector().
    std::vector<std::shared_ptr<Individual>> difference_vector(
        const std::vector<std::size_t>& random_indexes,
        std::shared_ptr<const Population> population) const;

private:

    std::shared_ptr<Individual> make_difference(
        std::shared_ptr<const Individual> terminal,
        std::shared_ptr<const Individual> initial) const;

    unsigned int number_of_difference_vector_ = 1;

    virtual std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<DEVariantY>(*this);
    }
};

}

#endif
