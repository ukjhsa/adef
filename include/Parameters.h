#ifndef PARAMETERS_H
#define PARAMETERS_H

#include <memory>
#include <string>
#include <map>
#include <stdexcept>
#include "Prototype.h"
#include "EvolutionaryState.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Repository;

/// Type-erased key-value store for sharing named parameters across evolutionary states.
class Parameters : public Prototype, public EvolutionaryState
{
public:

    Parameters() = default;
    Parameters(const Parameters& rhs);
    Parameters& operator=(const Parameters& rhs) = delete;

    std::shared_ptr<Parameters> clone() const
    {
        return std::dynamic_pointer_cast<Parameters>(clone_impl());
    }

    void setup(const Configuration& config,
               const PrototypeManager& pm) override;

    void init(std::shared_ptr<Repository> repos) override;

private:

    class BaseParameter
    {
    public:

        virtual ~BaseParameter() = default;

        std::shared_ptr<BaseParameter> clone() const
        {
            return clone_impl();
        }

    private:

        virtual std::shared_ptr<BaseParameter> clone_impl() const = 0;
    };

    template<typename T>
    class Parameter : public BaseParameter
    {
    public:

        using ValueType = T;

        Parameter() = delete;
        Parameter(const ValueType val) : value(val) {}
        Parameter(const Parameter& rhs) = delete;
        Parameter& operator=(const Parameter& rhs) = delete;

        std::shared_ptr<Parameter> clone() const
        {
            return std::static_pointer_cast<Parameter>(clone_impl());
        }

        ValueType value;

    private:

        std::shared_ptr<BaseParameter> clone_impl() const override
        {
            return std::make_shared<Parameter>(value);
        }
    };

public:

    template<typename T>
    void store(const std::string& name, const T& value)
    {
        store_impl(name, std::make_shared<Parameter<T>>(value));
    }

    bool contains(const std::string& name) const
    {
        return take_out_impl(name) != nullptr;
    }

    /// Retrieve the stored parameter @p name as type @p T.
    /// @exception std::out_of_range if @p name does not exist.
    /// @exception std::runtime_error if the stored type does not match @p T.
    template<typename T>
    T take_out(const std::string& name) const
    {
        auto base = take_out_impl(name);
        if (!base) {
            throw std::out_of_range("Parameter \"" + name + "\" not found");
        }
        auto param = std::dynamic_pointer_cast<Parameter<T>>(base);
        if (!param) {
            throw std::runtime_error("Parameter \"" + name + "\" type mismatch");
        }
        return param->value;
    }

private:

    void store_impl(const std::string& name,
                    std::shared_ptr<BaseParameter> value);
    std::shared_ptr<BaseParameter> take_out_impl(const std::string& name) const;

    std::map<std::string, std::shared_ptr<BaseParameter>> params_;

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<Parameters>(*this);
    }
};

}

#endif
