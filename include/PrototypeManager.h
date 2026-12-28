#ifndef PROTOTYPE_MANAGER_H
#define PROTOTYPE_MANAGER_H

#include <map>
#include <string>
#include <memory>

namespace adef {

class Prototype;
class Configuration;

/// Registry mapping class names to Prototype instances for factory instantiation.
class PrototypeManager
{
public:

    /// Register a clone of @p type under @p name.
    void register_type(const std::string& name,
                       std::shared_ptr<Prototype> type);

    /// Instantiate a clone of the prototype registered under @p name.
    /// @exception std::logic_error if @p name is not registered.
    std::shared_ptr<Prototype> make_type(const std::string& name) const;

    /// Instantiate a clone registered under @p name cast to @p T (returns nullptr on type mismatch).
    /// @exception std::logic_error if @p name is not registered.
    template<typename T>
    std::shared_ptr<T> make_type(const std::string& name) const
    {
        return std::dynamic_pointer_cast<T>(make_type(name));
    }

private:

    std::map<std::string, std::shared_ptr<Prototype>> table_of_type_;

};

/// Instantiate and configure the prototype defined at @p config[@p name] using its `"classname"` field.
std::shared_ptr<Prototype> make_and_setup_type(const std::string& name,
                                               const Configuration& config,
                                               const PrototypeManager& pm);

template<typename T>
std::shared_ptr<T> make_and_setup_type(const std::string& name,
                                       const Configuration& config,
                                       const PrototypeManager& pm)
{
    return std::dynamic_pointer_cast<T>(make_and_setup_type(name,
                                                            config,
                                                            pm));
}

/// Instantiate and configure the prototype defined by @p config using its `"classname"` field.
std::shared_ptr<Prototype> make_and_setup_type(const Configuration& config,
                                               const PrototypeManager& pm);

template<typename T>
std::shared_ptr<T> make_and_setup_type(const Configuration& config,
                                       const PrototypeManager& pm)
{
    return std::dynamic_pointer_cast<T>(make_and_setup_type(config,
                                                            pm));
}

}

#endif

