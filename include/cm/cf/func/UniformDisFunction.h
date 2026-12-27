#ifndef UNIFORM_DIS_FUNCTION_H
#define UNIFORM_DIS_FUNCTION_H

#include <cmath>
#include <memory>
#include <vector>
#include <string>
#include <random>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include "Function.h"
#include "ConstantFunction.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Random.h"
#include "Individual.h"

namespace adef {

/**
@brief Generates arithmetic values from a uniform distribution over
@c [lower_bound, upper_bound] (integral) or @c [lower_bound, upper_bound) (floating-point).

Child names / JSON keys:
- `"lower_bound"` (required): Function<T> supplying the lower bound.
- `"upper_bound"` (required): Function<T> supplying the upper bound.
*/
template<typename T>
class UniformDisFunction : public Function<T>
{
    static_assert(std::is_arithmetic<T>::value,
                  "UniformDisFunction contains only arithmetic type");
public:

    using Object = typename Function<T>::Object;
    using FunctionPtr = typename Function<T>::FunctionPtr;

    /// Initializes cached bounds to [0, 1] without child functions.
    UniformDisFunction() :
        lower_bound_(kDefaultLowerBound),
        upper_bound_(kDefaultUpperBound)
    {
    }

    /**
    @brief Clones @p lower_bound and @p upper_bound as named child functions.
    @exception std::invalid_argument if either child is null or fails to clone.
    */
    UniformDisFunction(FunctionPtr lower_bound, FunctionPtr upper_bound) :
        lower_bound_(kDefaultLowerBound),
        upper_bound_(kDefaultUpperBound)
    {
        auto cloned_lower_bound = Function<T>::clone_named_child(
            lower_bound, kLowerBoundKey, kClassName);
        auto cloned_upper_bound = Function<T>::clone_named_child(
            upper_bound, kUpperBoundKey, kClassName);

        Function<T>::add_function(std::move(cloned_lower_bound));
        Function<T>::add_function(std::move(cloned_upper_bound));
    }

    /**
    @brief Wraps scalar bounds in ConstantFunction<T> children.
    @exception std::invalid_argument if bounds are non-finite, inverted, or have non-finite span.
    */
    UniformDisFunction(Object lower_bound, Object upper_bound) :
        lower_bound_(kDefaultLowerBound),
        upper_bound_(kDefaultUpperBound)
    {
        validate_bounds(lower_bound, upper_bound);
        BaseFunction::add_function(make_constant_child(lower_bound, kLowerBoundKey));
        BaseFunction::add_function(make_constant_child(upper_bound, kUpperBoundKey));
        lower_bound_ = lower_bound;
        upper_bound_ = upper_bound;
    }

    UniformDisFunction(const UniformDisFunction& rhs) :
        Function<T>(rhs),
        lower_bound_(rhs.lower_bound_),
        upper_bound_(rhs.upper_bound_)
    {
    }

    std::shared_ptr<UniformDisFunction> clone() const
    {
        return std::dynamic_pointer_cast<UniformDisFunction>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        auto lower_bound = Function<T>::parse_required_child(
            config, pm, kLowerBoundKey, kClassName);
        auto upper_bound = Function<T>::parse_required_child(
            config, pm, kUpperBoundKey, kClassName);

        BaseFunction::functions_.clear();
        Function<T>::add_function(lower_bound);
        Function<T>::add_function(upper_bound);

        lower_bound_ = kDefaultLowerBound;
        upper_bound_ = kDefaultUpperBound;
    }

    /**
    @brief Replaces the `"lower_bound"` child with a clone of @p lower_bound (strong exception guarantee).
    @exception std::invalid_argument if @p lower_bound is null or fails to clone.
    */
    void set_lower_bound(FunctionPtr lower_bound)
    {
        auto cloned = Function<T>::clone_named_child(
            lower_bound, kLowerBoundKey, kClassName);
        BaseFunction::replace_named_child(kLowerBoundKey, std::move(cloned));
    }

    /**
    @brief Replaces the `"upper_bound"` child with a clone of @p upper_bound (strong exception guarantee).
    @exception std::invalid_argument if @p upper_bound is null or fails to clone.
    */
    void set_upper_bound(FunctionPtr upper_bound)
    {
        auto cloned = Function<T>::clone_named_child(
            upper_bound, kUpperBoundKey, kClassName);
        BaseFunction::replace_named_child(kUpperBoundKey, std::move(cloned));
    }

    /**
    @exception std::logic_error if the random generator is not initialized.
    @exception std::invalid_argument if cached bounds are invalid.
    */
    Object generate() override
    {
        if (!BaseFunction::random_) {
            throw std::logic_error(
                "UniformDisFunction random generator is not initialized.");
        }
        if constexpr (std::is_integral_v<Object>) {
            return generate_integral<Object>();
        }
        else {
            return generate_floating_point<Object>();
        }
    }

    void prepare() override
    {
        lower_bound_ = Function<T>::prepare_and_generate_child(kLowerBoundKey, kClassName);
        upper_bound_ = Function<T>::prepare_and_generate_child(kUpperBoundKey, kClassName);
    }

    unsigned int number_of_parameters() const override
    {
        return 0;
    }

private:

    static constexpr Object kDefaultLowerBound = Object{0};
    static constexpr Object kDefaultUpperBound = Object{1};
    static constexpr const char* kClassName = "UniformDisFunction";
    static constexpr const char* kLowerBoundKey = "lower_bound";
    static constexpr const char* kUpperBoundKey = "upper_bound";

    Object lower_bound_;
    Object upper_bound_;

    static FunctionPtr make_constant_child(Object value, const char* key)
    {
        auto child = std::make_shared<ConstantFunction<T>>(value);
        child->set_function_name(key);
        return child;
    }

    static void validate_bounds(Object lower_bound, Object upper_bound)
    {
        if constexpr (std::is_floating_point_v<Object>) {
            if (!std::isfinite(lower_bound) ||
                !std::isfinite(upper_bound) ||
                lower_bound > upper_bound ||
                !std::isfinite(upper_bound - lower_bound)) {
                throw std::invalid_argument(
                    "UniformDisFunction requires finite bounds with lower_bound <= upper_bound and finite span.");
            }
        }
        else {
            if (lower_bound > upper_bound) {
                throw std::invalid_argument(
                    "UniformDisFunction requires lower_bound <= upper_bound.");
            }
        }
    }

    template<typename Integral>
    Integral generate_integral() const
    {
        validate_bounds(lower_bound_, upper_bound_);
        using UniformIntDistributionType = std::conditional_t<
            std::is_same_v<Integral, short> || std::is_same_v<Integral, int> ||
                std::is_same_v<Integral, long> || std::is_same_v<Integral, long long> ||
                std::is_same_v<Integral, unsigned short> ||
                std::is_same_v<Integral, unsigned int> ||
                std::is_same_v<Integral, unsigned long> ||
                std::is_same_v<Integral, unsigned long long>,
            Integral,
            std::conditional_t<std::is_signed_v<Integral>, int, unsigned int>>;
        std::uniform_int_distribution<UniformIntDistributionType> distribution(
            static_cast<UniformIntDistributionType>(lower_bound_),
            static_cast<UniformIntDistributionType>(upper_bound_));
        return static_cast<Integral>(BaseFunction::random_->generate(distribution));
    }

    template<typename Floating>
    Floating generate_floating_point() const
    {
        validate_bounds(lower_bound_, upper_bound_);
        if (lower_bound_ == upper_bound_) {
            return lower_bound_;
        }
        std::uniform_real_distribution<Floating> distribution(lower_bound_, upper_bound_);
        return BaseFunction::random_->generate(distribution);
    }

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<UniformDisFunction>(*this);
    }
};

using IntegerUniformDisFunction = UniformDisFunction<int>;
using RealUniformDisFunction = UniformDisFunction<double>;

}

#endif
