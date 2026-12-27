#ifndef CONFIGURATION_DATA_H
#define CONFIGURATION_DATA_H

#include <memory>

namespace adef {

/// Abstract base class for format-specific configuration payloads managed by ConfigurationBuilder.
class ConfigurationData
{
public:

    virtual ~ConfigurationData() = default;

    std::shared_ptr<ConfigurationData> clone() const
    {
        return std::static_pointer_cast<ConfigurationData>(clone_impl());
    }

private:

    virtual std::shared_ptr<ConfigurationData> clone_impl() const = 0;
};

}

#endif
