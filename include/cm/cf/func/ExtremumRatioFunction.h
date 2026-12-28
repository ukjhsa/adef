#ifndef EXTREMUM_RATIO_FUNCTION_H
#define EXTREMUM_RATIO_FUNCTION_H

#include <memory>
#include "Function.h"

namespace adef {

class Configuration;
class PrototypeManager;

/**
@brief Computes a lower-bounded spread ratio from @c "min" and @c "max" extrema:
- @f$\min = \max@f$ -> @c lower_bound
- @f$|\min| = |\max|@f$ -> @f$\max(\text{lower\_bound}, 0)@f$
- otherwise -> @f$\max\!\left(\text{lower\_bound},\; 1 - \frac{\min(|\min|, |\max|)}{\max(|\min|, |\max|)}\right)@f$

JSON config / recorded child keys:
- @c "min", @c "max" (required real-valued Functions)
- @c "lower_bound" (optional real-valued Function or @c null; default: @c 0.0)
*/
class ExtremumRatioFunction : public Function<double>
{
public:

    using T = double;
    using Object = typename Function<T>::Object;
    using FunctionPtr = typename Function<T>::FunctionPtr;

    ExtremumRatioFunction() = default;
/**
@brief Construct with cloned @c "min", @c "max", and optional @c "lower_bound"
children (defaults to @c nullptr, representing constant @c 0.0).
@exception std::invalid_argument if @p min_fn or @p max_fn is null, or any
           provided child fails to clone.
*/
    ExtremumRatioFunction(FunctionPtr min_fn,
                          FunctionPtr max_fn,
                          FunctionPtr lower_bound = nullptr);
    ExtremumRatioFunction(const ExtremumRatioFunction& rhs) = default;

    std::shared_ptr<ExtremumRatioFunction> clone() const
    {
        return std::dynamic_pointer_cast<ExtremumRatioFunction>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override;

/**
@brief Replace the @c "min" child (cloned; preserves prior state on failure).
@exception std::invalid_argument if @p min_fn is null or fails to clone.
*/
    void set_min(FunctionPtr min_fn);
/**
@brief Replace the @c "max" child (cloned; preserves prior state on failure).
@exception std::invalid_argument if @p max_fn is null or fails to clone.
*/
    void set_max(FunctionPtr max_fn);
/**
@brief Set or clear the optional @c "lower_bound" child (cloned; preserves prior
state on failure). Passing @c nullptr restores default @c 0.0 unless a subclass
requires a non-null child.
@exception std::invalid_argument if cloning fails or the subclass disallows null.
*/
    virtual void set_lower_bound(FunctionPtr lower_bound);

    Object generate() override;

    void prepare() override;

    unsigned int number_of_parameters() const override;

protected:

    void setup_impl(const Configuration& config,
                    const PrototypeManager& pm,
                    bool require_lower_bound);

    void configure_impl(FunctionPtr min_fn,
                        FunctionPtr max_fn,
                        FunctionPtr lower_bound,
                        bool require_lower_bound);

    virtual const char* class_name() const noexcept;

private:

    void install_children_and_reset(FunctionPtr min_fn,
                                    FunctionPtr max_fn,
                                    FunctionPtr lower_bound_fn);

    Object min_ = 0.0;
    Object max_ = 0.0;
    Object lower_bound_ = 0.0;
    bool has_lower_bound_child_ = false;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<ExtremumRatioFunction>(*this);
    }
};

}

#endif
