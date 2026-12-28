#ifndef DIFFERENTIAL_COMBINATION_FUNCTION_H
#define DIFFERENTIAL_COMBINATION_FUNCTION_H

#include <any>
#include <memory>
#include <string>
#include <vector>
#include "Function.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Individual;

/**
@brief Computes a DE-style linear differential combination over recorded scalars:
@f$p_0 + \text{scale}() \cdot \sum_{j=0}^{(m-1)/2 - 1} (p_{2j+1} - p_{2j+2})@f$.

Recording contract: an empty name or this function's own name records
@c number_of_parameters values; any other name routes to the matching child
(e.g. @c "scale").

JSON config keys:
- @c "scale" (required real-valued Function)
- @c "number_of_parameters" (required odd @c unsigned @c int >= 3)
*/
class DifferentialCombinationFunction : public Function<double>
{
public:

    using T = double;
    using Object = typename Function<T>::Object;
    using FunctionPtr = typename Function<T>::FunctionPtr;

    DifferentialCombinationFunction();
/**
@brief Construct with a cloned @c "scale" child and odd @p number_of_parameters >= 3.
@exception std::invalid_argument if @p scale_fn is null, fails to clone, or
           @p number_of_parameters is < 3 or even.
*/
    DifferentialCombinationFunction(FunctionPtr scale_fn,
                                    unsigned int number_of_parameters);
    DifferentialCombinationFunction(const DifferentialCombinationFunction& rhs) = default;

    std::shared_ptr<DifferentialCombinationFunction> clone() const
    {
        return std::dynamic_pointer_cast<DifferentialCombinationFunction>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override;

/**
@brief Replace the @c "scale" child (cloned; preserves prior state on failure).
@exception std::invalid_argument if @p scale_fn is null or fails to clone.
*/
    void set_scale(FunctionPtr scale_fn);
/**
@brief Set the expected recorded parameter count (odd >= 3; preserves prior state on failure).
@exception std::invalid_argument if @p number_of_parameters is < 3 or even.
*/
    void set_number_of_parameters(unsigned int number_of_parameters);

    Object generate() override;

    bool record(const std::vector<std::any>& params,
                const std::string& name = "") override;

    bool record(const std::vector<std::any>& params,
                std::shared_ptr<const Individual> parent,
                std::shared_ptr<const Individual> offspring,
                const std::string& name = "") override;

    void prepare() override;

    unsigned int number_of_parameters() const override;

protected:

    explicit DifferentialCombinationFunction(const char* scale_key);

    void setup_impl(const Configuration& config,
                    const PrototypeManager& pm,
                    const char* scale_key);

    void configure_impl(FunctionPtr scale_fn,
                        unsigned int number_of_parameters,
                        const char* scale_key);

    void set_scale_impl(FunctionPtr scale_fn);

    virtual const char* class_name() const noexcept;

private:

    std::vector<Object> parameters_;
    std::string scale_key_;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<DifferentialCombinationFunction>(*this);
    }
};

}

#endif
