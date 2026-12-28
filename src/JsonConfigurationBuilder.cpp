#include <exception>
#include <iostream>
#include <istream>
#include <memory>
#include <stdexcept>
#include <string>
#include "JsonConfigurationBuilder.h"
#include "JsonConfigurationData.h"
#include "json.hpp"

using json = nlohmann::json;

namespace adef {

namespace {

std::shared_ptr<const JsonConfigurationData> as_json_data(
    const std::shared_ptr<const ConfigurationData>& config_data)
{
    return std::dynamic_pointer_cast<const JsonConfigurationData>(config_data);
}

template<typename Predicate>
bool inspect_json(const std::shared_ptr<const ConfigurationData>& config_data,
                  Predicate predicate)
{
    if (const auto json_data = as_json_data(config_data)) {
        return predicate(json_data->data);
    }
    return false;
}

std::shared_ptr<JsonConfigurationData> make_json_data(const json& value)
{
    auto node = std::make_shared<JsonConfigurationData>();
    node->data = value;
    return node;
}

}

bool JsonConfigurationBuilder::load_config(
                   std::istream& is,
                   std::shared_ptr<ConfigurationData> config_data) const
{
    auto json_config_data =
        std::dynamic_pointer_cast<JsonConfigurationData>(config_data);
    try {
        json_config_data->data = json::parse(is);
        return true;
    }
    catch (const std::exception& ex) {
        std::cout << ex.what() << std::endl;
        return false;
    }
}

bool JsonConfigurationBuilder::is_object(
            std::shared_ptr<const ConfigurationData> config_data) const
{
    return inspect_json(config_data, [](const json& node) {
        return node.is_object();
    });
}

bool JsonConfigurationBuilder::is_array(
            std::shared_ptr<const ConfigurationData> config_data) const
{
    return inspect_json(config_data, [](const json& node) {
        return node.is_array();
    });
}

bool JsonConfigurationBuilder::is_null(
            std::shared_ptr<const ConfigurationData> config_data) const
{
    return inspect_json(config_data, [](const json& node) {
        return node.is_null();
    });
}

bool JsonConfigurationBuilder::is_boolean(
            std::shared_ptr<const ConfigurationData> config_data) const
{
    return inspect_json(config_data, [](const json& node) {
        return node.is_boolean();
    });
}

bool JsonConfigurationBuilder::is_string(
            std::shared_ptr<const ConfigurationData> config_data) const
{
    return inspect_json(config_data, [](const json& node) {
        return node.is_string();
    });
}

bool JsonConfigurationBuilder::is_number(
            std::shared_ptr<const ConfigurationData> config_data) const
{
    return inspect_json(config_data, [](const json& node) {
        return node.is_number();
    });
}

bool JsonConfigurationBuilder::is_number_integer(
        std::shared_ptr<const ConfigurationData> config_data) const
{
    return inspect_json(config_data, [](const json& node) {
        return node.is_number_integer();
    });
}

bool JsonConfigurationBuilder::is_number_floating_point(
        std::shared_ptr<const ConfigurationData> config_data) const
{
    return inspect_json(config_data, [](const json& node) {
        return node.is_number_float();
    });
}

std::shared_ptr<ConfigurationData> JsonConfigurationBuilder::get_config_data(
                    const std::string& member_name,
                    std::shared_ptr<const ConfigurationData> config_data) const
{
    if (is_object(config_data)) {
        const auto json_data = as_json_data(config_data);
        const auto member_it = json_data->data.find(member_name);
        if (member_it != json_data->data.end()) {
            return make_json_data(*member_it);
        }
    }
    return std::make_shared<JsonConfigurationData>();
}

unsigned int JsonConfigurationBuilder::get_array_size(
            std::shared_ptr<const ConfigurationData> config_data) const
{
    if (is_array(config_data)) {
        return static_cast<unsigned int>(as_json_data(config_data)->data.size());
    }
    return 0;
}

std::shared_ptr<ConfigurationData> JsonConfigurationBuilder::get_config_data(
                    unsigned int index,
                    std::shared_ptr<const ConfigurationData> config_data) const
{
    if (is_array(config_data) && index < get_array_size(config_data)) {
        return make_json_data(as_json_data(config_data)->data[index]);
    }
    return std::make_shared<JsonConfigurationData>();
}

bool JsonConfigurationBuilder::get_bool_value(
            std::shared_ptr<const ConfigurationData> config_data) const
{
    if (!is_boolean(config_data)) {
        throw std::domain_error("configuration data bool does not exist.");
    }
    return as_json_data(config_data)->data.get<bool>();
}

std::string JsonConfigurationBuilder::get_string_value(
            std::shared_ptr<const ConfigurationData> config_data) const
{
    if (!is_string(config_data)) {
        throw std::domain_error("configuration data string does not exist.");
    }
    return as_json_data(config_data)->data.get<std::string>();
}

int JsonConfigurationBuilder::get_int_value(
            std::shared_ptr<const ConfigurationData> config_data) const
{
    if (!is_number(config_data)) {
        throw std::domain_error("configuration data int does not exist.");
    }
    return as_json_data(config_data)->data.get<int>();
}

unsigned int JsonConfigurationBuilder::get_uint_value(
            std::shared_ptr<const ConfigurationData> config_data) const
{
    if (!is_number(config_data)) {
        throw std::domain_error("configuration data uint does not exist.");
    }
    return as_json_data(config_data)->data.get<unsigned int>();
}

double JsonConfigurationBuilder::get_double_value(
            std::shared_ptr<const ConfigurationData> config_data) const
{
    if (!is_number(config_data)) {
        throw std::domain_error("configuration data double does not exist.");
    }
    return as_json_data(config_data)->data.get<double>();
}

}
