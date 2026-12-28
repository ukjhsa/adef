#ifndef JSON_CONFIGURATION_DATA_H
#define JSON_CONFIGURATION_DATA_H

#include "ConfigurationData.h"
#include "json.hpp"

namespace adef {

class JsonConfigurationData : public ConfigurationData
{
public:

    std::shared_ptr<JsonConfigurationData> clone() const
    {
        return std::static_pointer_cast<JsonConfigurationData>(clone_impl());
    }

    nlohmann::json data;

private:

    std::shared_ptr<ConfigurationData> clone_impl() const override
    {
        return std::make_shared<JsonConfigurationData>(*this);
    }
};

}

#endif
