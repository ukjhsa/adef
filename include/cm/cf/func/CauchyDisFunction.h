#ifndef CAUCHY_DIS_FUNCTION_H
#define CAUCHY_DIS_FUNCTION_H

#include <cmath>
#include <memory>
#include <vector>
#include <string>
#include <random>
#include <stdexcept>
#include <utility>
#include "Function.h"
#include "ConstantFunction.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Random.h"
#include "Individual.h"

namespace adef {

/**
@brief Generates random numbers from a Cauchy distribution.

Child names / JSON keys:
- `"location"` (required): Function<T> supplying the location parameter.
- `"scale"` (required): Function<T> supplying the positive scale parameter.
*/
template<typename T = double>
class CauchyDisFunction : public Function<T>
{
public:

    using Object = typename Function<T>::Object;
    using FunctionPtr = typename Function<T>::FunctionPtr;

    /// Initializes cached parameters to location 0 and scale 1 without child functions.
    CauchyDisFunction() :
        location_(kDefaultLocation),
        scale_(kDefaultScale)
    {
    }

    /**
    @brief Clones @p location and @p scale as named child functions.
    @exception std::invalid_argument if either child is null or fails to clone.
    */
    CauchyDisFunction(FunctionPtr location, FunctionPtr scale) :
        location_(kDefaultLocation),
        scale_(kDefaultScale)
    {
        auto cloned_location = Function<T>::clone_named_child(location, kLocationKey, kClassName);
        auto cloned_scale = Function<T>::clone_named_child(scale, kScaleKey, kClassName);

        Function<T>::add_function(std::move(cloned_location));
        Function<T>::add_function(std::move(cloned_scale));
    }

    /**
    @brief Wraps scalar parameters in ConstantFunction<T> children.
    @exception std::invalid_argument if @p location is non-finite or @p scale is non-finite or <= 0.
    */
    CauchyDisFunction(Object location, Object scale) :
        location_(kDefaultLocation),
        scale_(kDefaultScale)
    {
        validate_parameters(location, scale);
        BaseFunction::add_function(make_constant_child(location, kLocationKey));
        BaseFunction::add_function(make_constant_child(scale, kScaleKey));
        location_ = location;
        scale_ = scale;
    }

    CauchyDisFunction(const CauchyDisFunction& rhs) :
        Function<T>(rhs),
        location_(rhs.location_),
        scale_(rhs.scale_)
    {
    }

    std::shared_ptr<CauchyDisFunction> clone() const
    {
        return std::dynamic_pointer_cast<CauchyDisFunction>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        auto location = Function<T>::parse_required_child(config, pm, kLocationKey, kClassName);
        auto scale = Function<T>::parse_required_child(config, pm, kScaleKey, kClassName);

        BaseFunction::functions_.clear();
        Function<T>::add_function(location);
        Function<T>::add_function(scale);

        location_ = kDefaultLocation;
        scale_ = kDefaultScale;
    }

    /**
    @brief Replaces the `"location"` child with a clone of @p location (strong exception guarantee).
    @exception std::invalid_argument if @p location is null or fails to clone.
    */
    void set_location(FunctionPtr location)
    {
        auto cloned = Function<T>::clone_named_child(location, kLocationKey, kClassName);
        BaseFunction::replace_named_child(kLocationKey, std::move(cloned));
    }

    /**
    @brief Replaces the `"scale"` child with a clone of @p scale (strong exception guarantee).
    @exception std::invalid_argument if @p scale is null or fails to clone.
    */
    void set_scale(FunctionPtr scale)
    {
        auto cloned = Function<T>::clone_named_child(scale, kScaleKey, kClassName);
        BaseFunction::replace_named_child(kScaleKey, std::move(cloned));
    }

    /**
    @exception std::logic_error if the random generator is not initialized.
    @exception std::invalid_argument if location is non-finite or scale is non-finite or <= 0.
    */
    Object generate() override
    {
        if (!BaseFunction::random_) {
            throw std::logic_error(
                "CauchyDisFunction random generator is not initialized.");
        }
        validate_parameters(location_, scale_);
        std::cauchy_distribution<Object> distribution(location_, scale_);
        return BaseFunction::random_->generate(distribution);
    }

    void prepare() override
    {
        location_ = Function<T>::prepare_and_generate_child(kLocationKey, kClassName);
        scale_ = Function<T>::prepare_and_generate_child(kScaleKey, kClassName);
    }

    unsigned int number_of_parameters() const override
    {
        return 0;
    }

private:

    static constexpr Object kDefaultLocation = Object{0};
    static constexpr Object kDefaultScale = Object{1};
    static constexpr const char* kClassName = "CauchyDisFunction";
    static constexpr const char* kLocationKey = "location";
    static constexpr const char* kScaleKey = "scale";

    Object location_;
    Object scale_;

    static FunctionPtr make_constant_child(Object value, const char* key)
    {
        auto child = std::make_shared<ConstantFunction<T>>(value);
        child->set_function_name(key);
        return child;
    }

    static void validate_parameters(Object location, Object scale)
    {
        if (!std::isfinite(location) || !std::isfinite(scale) || scale <= Object{0}) {
            throw std::invalid_argument(
                "CauchyDisFunction requires finite location and finite positive scale.");
        }
    }

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<CauchyDisFunction>(*this);
    }
};

using RealCauchyDisFunction = CauchyDisFunction<>;

}

#endif
