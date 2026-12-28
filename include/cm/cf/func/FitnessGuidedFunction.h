#ifndef FITNESS_GUIDED_FUNCTION_H
#define FITNESS_GUIDED_FUNCTION_H

#include <memory>
#include "Function.h"
#include "Problem.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;

/**
@brief Adapts a real-valued parameter using a fitness-guided probabilistic rule.

With probability @c tau:
- If @c current is strictly better than @c average (per Problem::problem_type()),
  interpolates @c object toward @c lower_bound using the normalized fitness
  ratio between @c current and @c average relative to the best fitness:
  @f$\text{lower\_bound} + (\text{object} - \text{lower\_bound}) \cdot \text{ratio}@f$.
- If @c average is better than or equal to @c current, draws uniformly from
  @f$[\text{lower\_bound}, \text{upper\_bound})@f$ (or returns @c lower_bound
  when both bounds are equal).
Otherwise retains @c object.

JSON config / recorded child keys:
- @c "object", @c "average", @c "current", @c "tau" (required real-valued Functions)
- exactly one of @c "best" (MIN or MAX), @c "min" (MIN only), or @c "max" (MAX only)
- @c "lower_bound", @c "upper_bound" (optional real-valued Functions or @c null;
  defaults: @c 0.0 and @c 1.0)
*/
class FitnessGuidedFunction : public Function<double>
{
public:

    using T = double;
    using Object = typename Function<T>::Object;
    using FunctionPtr = typename Function<T>::FunctionPtr;

/**
@brief Selects which named child supplies population best fitness:
@c "best" (MIN or MAX), @c "min" (MIN only), or @c "max" (MAX only).
*/
    enum class BestInputMode
    {
        Best,
        Min,
        Max
    };

    struct Config
    {
        FunctionPtr object;
        FunctionPtr best_input;
        BestInputMode best_input_mode = BestInputMode::Best;
        FunctionPtr average;
        FunctionPtr current;
        FunctionPtr tau;
        FunctionPtr lower_bound = nullptr;
        FunctionPtr upper_bound = nullptr;
    };

    explicit FitnessGuidedFunction(Object default_lower_bound = 0.0,
                                   Object default_upper_bound = 1.0);
/**
@brief Construct from a Config aggregate (all provided children are cloned;
null @c lower_bound / @c upper_bound default to 0.0 / 1.0).
@exception std::invalid_argument if any required child is null, fails to clone,
           or @c best_input_mode is invalid.
*/
    explicit FitnessGuidedFunction(Config config);
    FitnessGuidedFunction(const FitnessGuidedFunction& rhs) = default;

    std::shared_ptr<FitnessGuidedFunction> clone() const
    {
        return std::dynamic_pointer_cast<FitnessGuidedFunction>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override;

/**
@brief Replace the @c "object" child (cloned).
@exception std::invalid_argument if @p object is null or fails to clone.
*/
    void set_object(FunctionPtr object);
/**
@brief Replace the best-fitness child under the key for @p mode, removing any
prior best-input child (cloned; preserves prior state on failure).
@exception std::invalid_argument if @p best_input is null, fails to clone, or
           @p mode is invalid.
*/
    void set_best_input(FunctionPtr best_input,
                        BestInputMode mode = BestInputMode::Best);
/**
@brief Replace the @c "average" child (cloned).
@exception std::invalid_argument if @p average is null or fails to clone.
*/
    void set_average(FunctionPtr average);
/**
@brief Replace the @c "current" child (cloned).
@exception std::invalid_argument if @p current is null or fails to clone.
*/
    void set_current(FunctionPtr current);
/**
@brief Replace the @c "tau" child (cloned).
@exception std::invalid_argument if @p tau is null or fails to clone.
*/
    void set_tau(FunctionPtr tau);
/**
@brief Set or clear the optional @c "lower_bound" child (cloned; passing
@c nullptr restores the default; preserves prior state on failure).
@exception std::invalid_argument if bound overrides are disallowed on this
           subclass or a non-null child fails to clone.
*/
    void set_lower_bound(FunctionPtr lower_bound);
/**
@brief Set or clear the optional @c "upper_bound" child (cloned; passing
@c nullptr restores the default; preserves prior state on failure).
@exception std::invalid_argument if bound overrides are disallowed on this
           subclass or a non-null child fails to clone.
*/
    void set_upper_bound(FunctionPtr upper_bound);

    BestInputMode best_input_mode() const noexcept
    {
        return best_input_mode_;
    }

    void init(std::shared_ptr<Repository> repos) override;

    Object generate() override;

    void prepare() override;

    unsigned int number_of_parameters() const override;

protected:

    void setup_impl(const Configuration& config,
                    const PrototypeManager& pm,
                    bool allow_bound_config);

    void configure_from_parts(FunctionPtr object,
                              FunctionPtr best_input,
                              BestInputMode best_input_mode,
                              FunctionPtr average,
                              FunctionPtr current,
                              FunctionPtr tau,
                              FunctionPtr lower_bound,
                              FunctionPtr upper_bound,
                              bool allow_bound_config);

    virtual bool allows_bound_override() const noexcept;

    virtual const char* class_name() const noexcept;

private:

    static const char* best_input_name_for_mode(BestInputMode mode, const char* cls);
    const char* best_input_name() const noexcept;

    void install_children_and_reset(BestInputMode mode,
                                    FunctionPtr object_fn,
                                    FunctionPtr best_fn,
                                    FunctionPtr average_fn,
                                    FunctionPtr current_fn,
                                    FunctionPtr tau_fn,
                                    FunctionPtr lower_bound_fn,
                                    FunctionPtr upper_bound_fn);

    void replace_bound_child(const char* key,
                             FunctionPtr bound_fn,
                             bool& has_child,
                             Object& cached_value,
                             Object default_value);

    Object object_ = 0.0;
    Object best_ = 0.0;
    Object average_ = 0.0;
    Object current_ = 0.0;
    Object tau_ = 0.1;
    Object lower_bound_ = 0.0;
    Object upper_bound_ = 1.0;
    Object default_lower_bound_ = 0.0;
    Object default_upper_bound_ = 1.0;
    bool has_lower_bound_child_ = false;
    bool has_upper_bound_child_ = false;
    BestInputMode best_input_mode_ = BestInputMode::Min;
    Problem::ProblemKind problem_kind_ = Problem::MIN;

private:

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<FitnessGuidedFunction>(*this);
    }
};

}

#endif
