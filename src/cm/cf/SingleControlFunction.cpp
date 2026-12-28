#include <memory>
#include <stdexcept>
#include <utility>
#include "cm/cf/SingleControlFunction.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Repository.h"
#include "cm/cf/func/BaseFunction.h"

namespace adef {

SingleControlFunction::SingleControlFunction(std::shared_ptr<BaseFunction> function)
{
    set_function(std::move(function));
}

SingleControlFunction::SingleControlFunction(const SingleControlFunction& rhs) :
    ControlFunction(rhs),
    function_(rhs.function_ ? rhs.function_->clone() : nullptr)
{
}

void SingleControlFunction::setup(const Configuration& config, const PrototypeManager& pm)
{
    auto parsed_function = make_and_setup_type<BaseFunction>("Function", config, pm);
    if (!parsed_function) {
        throw std::invalid_argument(
            "SingleControlFunction requires a compatible \"Function\".");
    }
    function_ = std::move(parsed_function);
}

void SingleControlFunction::set_function(std::shared_ptr<BaseFunction> function)
{
    if (!function) {
        throw std::invalid_argument(
            "SingleControlFunction requires a non-null Function.");
    }
    function_ = std::move(function);
}

void SingleControlFunction::init(std::shared_ptr<Repository> repos)
{
    if (!function_) {
        throw std::logic_error(
            "SingleControlFunction has no Function configured.");
    }
    function_->init(repos);
}

}
