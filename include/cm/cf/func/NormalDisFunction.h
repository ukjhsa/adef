#ifndef NORMAL_DIS_FUNCTION_H
#define NORMAL_DIS_FUNCTION_H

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
@brief Generates random numbers from a normal distribution.

Child names / JSON keys:
- `"mean"` (required): Function<T> supplying the mean.
- `"stddev"` (required): Function<T> supplying the standard deviation.
*/
template<typename T = double>
class NormalDisFunction : public Function<T>
{
public:

    using Object = typename Function<T>::Object;
    using FunctionPtr = typename Function<T>::FunctionPtr;

    /// Initializes cached parameters to mean 0 and stddev 1 without child functions.
    NormalDisFunction() :
        mean_(kDefaultMean),
        stddev_(kDefaultStddev)
    {
    }

    /**
    @brief Clones @p mean and @p stddev as named child functions.
    @exception std::invalid_argument if either child is null or fails to clone.
    */
    NormalDisFunction(FunctionPtr mean, FunctionPtr stddev) :
        mean_(kDefaultMean),
        stddev_(kDefaultStddev)
    {
        auto cloned_mean = Function<T>::clone_named_child(mean, kMeanKey, kClassName);
        auto cloned_stddev = Function<T>::clone_named_child(stddev, kStddevKey, kClassName);

        Function<T>::add_function(std::move(cloned_mean));
        Function<T>::add_function(std::move(cloned_stddev));
    }

    /**
    @brief Wraps scalar parameters in ConstantFunction<T> children.
    @exception std::invalid_argument if @p mean is non-finite or @p stddev is non-finite or negative.
    */
    NormalDisFunction(Object mean, Object stddev) :
        mean_(kDefaultMean),
        stddev_(kDefaultStddev)
    {
        validate_parameters(mean, stddev);
        BaseFunction::add_function(make_constant_child(mean, kMeanKey));
        BaseFunction::add_function(make_constant_child(stddev, kStddevKey));
        mean_ = mean;
        stddev_ = stddev;
    }

    NormalDisFunction(const NormalDisFunction& rhs) :
        Function<T>(rhs),
        mean_(rhs.mean_),
        stddev_(rhs.stddev_)
    {
    }

    std::shared_ptr<NormalDisFunction> clone() const
    {
        return std::dynamic_pointer_cast<NormalDisFunction>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        auto mean = Function<T>::parse_required_child(config, pm, kMeanKey, kClassName);
        auto stddev = Function<T>::parse_required_child(config, pm, kStddevKey, kClassName);

        BaseFunction::functions_.clear();
        Function<T>::add_function(mean);
        Function<T>::add_function(stddev);

        mean_ = kDefaultMean;
        stddev_ = kDefaultStddev;
    }

    /**
    @brief Replaces the `"mean"` child with a clone of @p mean (strong exception guarantee).
    @exception std::invalid_argument if @p mean is null or fails to clone.
    */
    void set_mean(FunctionPtr mean)
    {
        auto cloned = Function<T>::clone_named_child(mean, kMeanKey, kClassName);
        BaseFunction::replace_named_child(kMeanKey, std::move(cloned));
    }

    /**
    @brief Replaces the `"stddev"` child with a clone of @p stddev (strong exception guarantee).
    @exception std::invalid_argument if @p stddev is null or fails to clone.
    */
    void set_stddev(FunctionPtr stddev)
    {
        auto cloned = Function<T>::clone_named_child(stddev, kStddevKey, kClassName);
        BaseFunction::replace_named_child(kStddevKey, std::move(cloned));
    }

    /**
    @brief Draws from N(mean, stddev); returns mean directly without drawing from RNG when stddev is 0.
    @exception std::logic_error if the random generator is not initialized.
    @exception std::invalid_argument if mean is non-finite or stddev is non-finite or negative.
    */
    Object generate() override
    {
        if (!BaseFunction::random_) {
            throw std::logic_error(
                "NormalDisFunction random generator is not initialized.");
        }
        validate_parameters(mean_, stddev_);
        if (stddev_ == Object{0}) {
            return mean_;
        }
        std::normal_distribution<Object> distribution(mean_, stddev_);
        return BaseFunction::random_->generate(distribution);
    }

    void prepare() override
    {
        mean_ = Function<T>::prepare_and_generate_child(kMeanKey, kClassName);
        stddev_ = Function<T>::prepare_and_generate_child(kStddevKey, kClassName);
    }

    unsigned int number_of_parameters() const override
    {
        return 0;
    }

private:

    static constexpr Object kDefaultMean = Object{0};
    static constexpr Object kDefaultStddev = Object{1};
    static constexpr const char* kClassName = "NormalDisFunction";
    static constexpr const char* kMeanKey = "mean";
    static constexpr const char* kStddevKey = "stddev";

    Object mean_;
    Object stddev_;

    static FunctionPtr make_constant_child(Object value, const char* key)
    {
        auto child = std::make_shared<ConstantFunction<T>>(value);
        child->set_function_name(key);
        return child;
    }

    static void validate_parameters(Object mean, Object stddev)
    {
        if (!std::isfinite(mean) || !std::isfinite(stddev) || stddev < Object{0}) {
            throw std::invalid_argument(
                "NormalDisFunction requires finite mean and finite non-negative stddev.");
        }
    }

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<NormalDisFunction>(*this);
    }
};

using RealNormalDisFunction = NormalDisFunction<>;

}

#endif
