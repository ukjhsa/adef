#include <memory>
#include <string>
#include <map>
#include "Parameters.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"

namespace adef {

Parameters::Parameters(const Parameters& rhs)
{
    for (const auto& entry : rhs.params_) {
        if (entry.second) {
            params_[entry.first] = entry.second->clone();
        }
    }
}

void Parameters::setup(const Configuration&, const PrototypeManager&)
{
}

void Parameters::init(std::shared_ptr<Repository>)
{
}

void Parameters::store_impl(const std::string& name,
                            std::shared_ptr<BaseParameter> param)
{
    params_[name] = param;
}

std::shared_ptr<Parameters::BaseParameter> Parameters::take_out_impl(const std::string& name) const
{
    const auto entry = params_.find(name);
    if (entry != params_.end()) {
        return entry->second;
    }
    return nullptr;
}

}
