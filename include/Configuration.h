#ifndef CONFIGURATION_H
#define CONFIGURATION_H

#include <string>
#include <memory>
#include <type_traits>

namespace adef {

class ConfigurationBuilder;
class ConfigurationData;

/// Hierarchical configuration view over objects, arrays, and primitive values.
class Configuration
{
public:

    Configuration() = default;
    /// Deep-copies the underlying configuration data while sharing the builder.
    Configuration(const Configuration& rhs);
    ~Configuration() = default;

    /// Load configuration from a `.json` file; returns false if opening or parsing fails.
    bool load_config(const std::string& filename);

    bool is_object() const;
    bool is_array() const;
    bool is_null() const;
    bool is_boolean() const;
    bool is_string() const;
    bool is_number() const;
    bool is_number_integer() const;
    bool is_number_floating_point() const;

    /// Access object member @p member_name (returns a null Configuration if absent).
    Configuration get_config(const std::string& member_name) const;
    /// @exception std::domain_error if member is missing or not a boolean.
    bool get_bool_value(const std::string& member_name) const;
    /// @exception std::domain_error if member is missing or not a string.
    std::string get_string_value(const std::string& member_name) const;
    /// @exception std::domain_error if member is missing or not a number.
    int get_int_value(const std::string& member_name) const;
    /// @exception std::domain_error if member is missing or not a number.
    unsigned int get_uint_value(const std::string& member_name) const;
    /// @exception std::domain_error if member is missing or not a number.
    double get_double_value(const std::string& member_name) const;

    unsigned int get_array_size() const;
    /// Access array element @p index (returns a null Configuration if out of range).
    Configuration get_config(unsigned int index) const;
    /// @exception std::domain_error if element is missing or not a boolean.
    bool get_bool_value(unsigned int index) const;
    /// @exception std::domain_error if element is missing or not a string.
    std::string get_string_value(unsigned int index) const;
    /// @exception std::domain_error if element is missing or not a number.
    int get_int_value(unsigned int index) const;
    /// @exception std::domain_error if element is missing or not a number.
    unsigned int get_uint_value(unsigned int index) const;
    /// @exception std::domain_error if element is missing or not a number.
    double get_double_value(unsigned int index) const;

    /// @exception std::domain_error if the value is not a boolean.
    bool get_bool_value() const;
    /// @exception std::domain_error if the value is not a string.
    std::string get_string_value() const;
    /// @exception std::domain_error if the value is not a number.
    int get_int_value() const;
    /// @exception std::domain_error if the value is not a number.
    unsigned int get_uint_value() const;
    /// @exception std::domain_error if the value is not a number.
    double get_double_value() const;

    /// @exception std::domain_error if the value is not a boolean.
    template<typename T,
             std::enable_if_t<std::is_same<T, bool>::value>* = nullptr
             >
    T get_value() const
    {
        return get_bool_value();
    }

    /// @exception std::domain_error if the value is not a string.
    template<typename T,
             std::enable_if_t<std::is_same<T, std::string>::value>* = nullptr
             >
    T get_value() const
    {
        return get_string_value();
    }

    /// @exception std::domain_error if the value is not a number.
    template<typename T,
             std::enable_if_t<std::is_same<T, int>::value>* = nullptr
             >
    T get_value() const
    {
        return get_int_value();
    }

    /// @exception std::domain_error if the value is not a number.
    template<typename T,
             std::enable_if_t<std::is_same<T, unsigned int>::value>* = nullptr
             >
    T get_value() const
    {
        return get_uint_value();
    }

    /// @exception std::domain_error if the value is not a number.
    template<typename T,
             std::enable_if_t<std::is_same<T, double>::value>* = nullptr
             >
    T get_value() const
    {
        return get_double_value();
    }

    Configuration& operator=(const Configuration& rhs);

protected:

private:

    std::shared_ptr<ConfigurationBuilder> builder_;
    std::shared_ptr<ConfigurationData> config_data_;

    Configuration empty_clone() const;
};

}

#endif
