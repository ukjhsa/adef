#include <any>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include "cm/cf/func/DifferentialCombinationFunction.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Individual.h"

namespace adef {

DifferentialCombinationFunction::DifferentialCombinationFunction() :
    scale_key_("scale")
{
}

DifferentialCombinationFunction::DifferentialCombinationFunction(
    FunctionPtr scale_fn,
    unsigned int number_of_parameters) :
    scale_key_("scale")
{
    configure_impl(std::move(scale_fn), number_of_parameters, "scale");
}

DifferentialCombinationFunction::DifferentialCombinationFunction(const char* scale_key) :
    scale_key_(scale_key ? scale_key : "scale")
{
}

const char* DifferentialCombinationFunction::class_name() const noexcept
{
    return "DifferentialCombinationFunction";
}

void DifferentialCombinationFunction::setup(const Configuration& config,
                                            const PrototypeManager& pm)
{
    setup_impl(config, pm, "scale");
}

void DifferentialCombinationFunction::configure_impl(FunctionPtr scale_fn,
                                                     unsigned int number_of_parameters,
                                                     const char* scale_key)
{
    const char* cls_cstr = class_name();
    const std::string cls = cls_cstr;
    const char* resolved_key = scale_key ? scale_key : "scale";

    if (number_of_parameters < 3 || number_of_parameters % 2 == 0) {
        throw std::invalid_argument(
            cls + " requires an odd integer \"number_of_parameters\" >= 3.");
    }
    auto cloned_scale = clone_named_child(scale_fn, resolved_key, cls_cstr);
    std::vector<Object> parsed_params(number_of_parameters, Object{0});

    functions_.clear();
    add_function(std::move(cloned_scale));
    parameters_.swap(parsed_params);
    scale_key_ = resolved_key;
}

void DifferentialCombinationFunction::set_scale(FunctionPtr scale_fn)
{
    set_scale_impl(std::move(scale_fn));
}

void DifferentialCombinationFunction::set_scale_impl(FunctionPtr scale_fn)
{
    auto cloned = clone_named_child(scale_fn, scale_key_.c_str(), class_name());
    replace_named_child(scale_key_, std::move(cloned));
}

void DifferentialCombinationFunction::set_number_of_parameters(
    unsigned int number_of_parameters)
{
    if (number_of_parameters < 3 || number_of_parameters % 2 == 0) {
        throw std::invalid_argument(
            std::string(class_name()) +
            " requires an odd integer \"number_of_parameters\" >= 3.");
    }
    parameters_.assign(number_of_parameters, Object{0});
}

void DifferentialCombinationFunction::setup_impl(const Configuration& config,
                                                 const PrototypeManager& pm,
                                                 const char* scale_key)
{
    const char* cls_cstr = class_name();
    const std::string cls = cls_cstr;

    auto scale = parse_required_child(config, pm, scale_key, cls_cstr);

    auto num_config = config.get_config("number_of_parameters");
    if (!num_config.is_number_integer()) {
        throw std::invalid_argument(
            cls + " requires an odd integer \"number_of_parameters\" >= 3.");
    }
    const double raw_num = num_config.get_double_value();
    if (!std::isfinite(raw_num) ||
        raw_num < 3.0 ||
        raw_num > static_cast<double>(std::numeric_limits<unsigned int>::max())) {
        throw std::invalid_argument(
            cls + " requires an odd integer \"number_of_parameters\" >= 3.");
    }
    const unsigned int parsed_num = num_config.get_uint_value();
    if (parsed_num < 3 || parsed_num % 2 == 0) {
        throw std::invalid_argument(
            cls + " requires an odd integer \"number_of_parameters\" >= 3.");
    }

    std::vector<Object> parsed_params(parsed_num, Object{0});

    functions_.clear();
    add_function(scale);
    parameters_.swap(parsed_params);
    scale_key_ = scale_key;
}

DifferentialCombinationFunction::Object DifferentialCombinationFunction::generate()
{
    if (parameters_.size() < 3 || parameters_.size() % 2 == 0) {
        throw std::logic_error(
            std::string(class_name()) + " is not properly configured.");
    }
    auto scale = get_function(scale_key_);
    if (!scale) {
        throw std::logic_error(
            std::string(class_name()) + " is missing \"" + scale_key_ + "\" Function.");
    }

    Object diff = 0;
    const auto size = parameters_.size();
    for (std::size_t idx = 1; idx < size; idx += 2) {
        diff += parameters_.at(idx) - parameters_.at(idx + 1);
    }
    return parameters_.at(0) + scale->generate() * diff;
}

bool DifferentialCombinationFunction::record(const std::vector<std::any>& params,
                                             const std::string& name)
{
    // A parent forwards the routing name of this function unchanged.
    if (!name.empty() && name != function_name()) {
        return Function<double>::record(params, name);
    }

    if (parameters_.size() < 3 || parameters_.size() % 2 == 0) {
        throw std::logic_error(
            std::string(class_name()) + " is not properly configured.");
    }

    if (params.size() == parameters_.size()) {
        std::vector<Object> parsed_params(params.size());
        for (std::size_t idx = 0; idx < params.size(); ++idx) {
            parsed_params[idx] = std::any_cast<Object>(params.at(idx));
        }
        parameters_.swap(parsed_params);
        return true;
    }

    throw std::logic_error(std::string(class_name()) + " accept wrong parameters.");
}

bool DifferentialCombinationFunction::record(
    const std::vector<std::any>& params,
    std::shared_ptr<const Individual> parent,
    std::shared_ptr<const Individual> offspring,
    const std::string& name)
{
    if (!name.empty() && name != function_name()) {
        return Function<double>::record(params, parent, offspring, name);
    }
    return record(params, name);
}

void DifferentialCombinationFunction::prepare()
{
    auto scale = get_function(scale_key_);
    if (!scale) {
        throw std::logic_error(
            std::string(class_name()) + " is missing \"" + scale_key_ + "\" Function.");
    }
    scale->prepare();
}

unsigned int DifferentialCombinationFunction::number_of_parameters() const
{
    return static_cast<unsigned int>(parameters_.size());
}

}
