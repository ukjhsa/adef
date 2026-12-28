#ifndef SINGLE_CONTROL_FUNCTION_H
#define SINGLE_CONTROL_FUNCTION_H

#include <memory>
#include "ControlFunction.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;
class BaseFunction;

/**
@brief ControlFunction managing a single BaseFunction instance.

JSON keys:
- `"Function"` (required): BaseFunction object configuration.
*/
class SingleControlFunction : public ControlFunction
{
public:

    SingleControlFunction() = default;

    /**
    @brief Stores @p function directly without cloning.
    @exception std::invalid_argument if @p function is null.
    */
    explicit SingleControlFunction(std::shared_ptr<BaseFunction> function);
    SingleControlFunction(const SingleControlFunction& rhs);

    std::shared_ptr<SingleControlFunction> clone() const
    {
        return std::dynamic_pointer_cast<SingleControlFunction>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override;

    /**
    @brief Stores @p function directly without cloning (strong exception guarantee).
    @exception std::invalid_argument if @p function is null.
    */
    void set_function(std::shared_ptr<BaseFunction> function);

    /// Returns the managed BaseFunction, or nullptr if unset.
    std::shared_ptr<BaseFunction> function() const noexcept
    {
        return function_;
    }

    /// @exception std::logic_error if no Function is configured.
    void init(std::shared_ptr<Repository> repos) override;

    /// Ignores the index and always returns the single managed function.
    std::shared_ptr<BaseFunction> at(std::size_t) override
    {
        return function_;
    }

    std::size_t number_of_functions() const override
    {
        return function_ ? 1 : 0;
    }

private:

    std::shared_ptr<BaseFunction> function_;

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<SingleControlFunction>(*this);
    }
};

}

#endif
