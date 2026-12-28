#ifndef MULTIPLE_CONTROL_FUNCTION_H
#define MULTIPLE_CONTROL_FUNCTION_H

#include <memory>
#include <vector>
#include "ControlFunction.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;
class BaseFunction;

/**
@brief ControlFunction managing an indexed list of BaseFunction instances.

JSON keys:
- `"number_of_functions"` (required): unsigned int slot count.
- `"Function"` (required): BaseFunction prototype cloned per slot.
*/
class MultipleControlFunction : public ControlFunction
{
public:

    MultipleControlFunction() = default;

    /**
    @brief Clones @p prototype into @p number_of_functions independent slots.
    @exception std::invalid_argument if @p prototype is null or fails to clone.
    */
    MultipleControlFunction(unsigned int number_of_functions,
                            std::shared_ptr<const BaseFunction> prototype);

    /**
    @brief Stores @p functions directly without cloning.
    @exception std::invalid_argument if any element is null.
    */
    explicit MultipleControlFunction(std::vector<std::shared_ptr<BaseFunction>> functions);
    MultipleControlFunction(const MultipleControlFunction& rhs);

    std::shared_ptr<MultipleControlFunction> clone() const
    {
        return std::dynamic_pointer_cast<MultipleControlFunction>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override;

    /**
    @brief Atomically replaces managed slots with @p number_of_functions independent clones of @p prototype.
    @exception std::invalid_argument if @p prototype is null or fails to clone (strong exception guarantee).
    */
    void set_functions(unsigned int number_of_functions,
                       std::shared_ptr<const BaseFunction> prototype);

    /**
    @brief Atomically replaces managed slots with @p functions stored directly without cloning.
    @exception std::invalid_argument if any element is null (strong exception guarantee).
    */
    void set_functions(std::vector<std::shared_ptr<BaseFunction>> functions);

    const std::vector<std::shared_ptr<BaseFunction>>& functions() const noexcept
    {
        return functions_;
    }

    /// @exception std::logic_error if any slot is null.
    void init(std::shared_ptr<Repository> repos) override;

    std::shared_ptr<BaseFunction> at(std::size_t index) override;

    std::size_t number_of_functions() const override
    {
        return functions_.size();
    }

private:

    std::vector<std::shared_ptr<BaseFunction>> functions_;

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<MultipleControlFunction>(*this);
    }
};

}

#endif
