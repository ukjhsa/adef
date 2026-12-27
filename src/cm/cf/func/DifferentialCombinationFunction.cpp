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

namespace {

constexpr const char* kClassName = "DifferentialCombinationFunction";
constexpr const char* kDefaultScaleKey = "scale";
constexpr const char* kNumberOfParametersKey = "number_of_parameters";
constexpr unsigned int kMinParameterCount = 3;

const char* resolve_scale_key(const char* scale_key) noexcept
{
    return scale_key ? scale_key : kDefaultScaleKey;
}

bool is_valid_parameter_count(std::size_t count) noexcept
{
    return count >= kMinParameterCount && count % 2 != 0;
}

void validate_parameter_count(unsigned int count, const char* owner)
{
    if (!is_valid_parameter_count(count)) {
        throw std::invalid_argument(
            std::string(owner) +
            " requires an odd integer \"number_of_parameters\" >= 3.");
    }
}

unsigned int parse_parameter_count(const Configuration& config, const char* owner)
{
    const auto count_config = config.get_config(kNumberOfParametersKey);
    if (!count_config.is_number_integer()) {
        throw std::invalid_argument(
            std::string(owner) +
            " requires an odd integer \"number_of_parameters\" >= 3.");
    }
    const double raw_count = count_config.get_double_value();
    if (!std::isfinite(raw_count) ||
        raw_count < static_cast<double>(kMinParameterCount) ||
        raw_count > static_cast<double>(std::numeric_limits<unsigned int>::max())) {
        throw std::invalid_argument(
            std::string(owner) +
            " requires an odd integer \"number_of_parameters\" >= 3.");
    }
    const unsigned int parameter_count = count_config.get_uint_value();
    validate_parameter_count(parameter_count, owner);
    return parameter_count;
}

bool is_addressed_to_child(const std::string& target_name,
                           const std::string& self_name) noexcept
{
    return !target_name.empty() && target_name != self_name;
}

DifferentialCombinationFunction::Object sum_pairwise_differences(
    const std::vector<DifferentialCombinationFunction::Object>& parameters)
{
    DifferentialCombinationFunction::Object pairwise_difference_sum = 0;
    const std::size_t parameter_count = parameters.size();
    for (std::size_t pair_index = 1; pair_index < parameter_count; pair_index += 2) {
        pairwise_difference_sum +=
            parameters.at(pair_index) - parameters.at(pair_index + 1);
    }
    return pairwise_difference_sum;
}

std::vector<DifferentialCombinationFunction::Object> extract_recorded_parameters(
    const std::vector<std::any>& raw_params)
{
    std::vector<DifferentialCombinationFunction::Object> extracted(raw_params.size());
    for (std::size_t index = 0; index < raw_params.size(); ++index) {
        extracted[index] =
            std::any_cast<DifferentialCombinationFunction::Object>(raw_params.at(index));
    }
    return extracted;
}

}

DifferentialCombinationFunction::DifferentialCombinationFunction() :
    scale_key_(kDefaultScaleKey)
{
}

DifferentialCombinationFunction::DifferentialCombinationFunction(
    FunctionPtr scale_fn,
    unsigned int number_of_parameters) :
    scale_key_(kDefaultScaleKey)
{
    configure_impl(std::move(scale_fn), number_of_parameters, kDefaultScaleKey);
}

DifferentialCombinationFunction::DifferentialCombinationFunction(const char* scale_key) :
    scale_key_(resolve_scale_key(scale_key))
{
}

const char* DifferentialCombinationFunction::class_name() const noexcept
{
    return kClassName;
}

void DifferentialCombinationFunction::setup(const Configuration& config,
                                            const PrototypeManager& pm)
{
    setup_impl(config, pm, kDefaultScaleKey);
}

void DifferentialCombinationFunction::configure_impl(FunctionPtr scale_fn,
                                                     unsigned int number_of_parameters,
                                                     const char* scale_key)
{
    const char* owner = class_name();
    const char* resolved_key = resolve_scale_key(scale_key);

    validate_parameter_count(number_of_parameters, owner);
    auto cloned_scale = clone_named_child(scale_fn, resolved_key, owner);
    std::vector<Object> reset_parameters(number_of_parameters, Object{0});

    functions_.clear();
    add_function(std::move(cloned_scale));
    parameters_.swap(reset_parameters);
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
    validate_parameter_count(number_of_parameters, class_name());
    parameters_.assign(number_of_parameters, Object{0});
}

void DifferentialCombinationFunction::setup_impl(const Configuration& config,
                                                 const PrototypeManager& pm,
                                                 const char* scale_key)
{
    const char* owner = class_name();

    auto scale = parse_required_child(config, pm, scale_key, owner);
    const unsigned int parameter_count = parse_parameter_count(config, owner);
    std::vector<Object> reset_parameters(parameter_count, Object{0});

    functions_.clear();
    add_function(std::move(scale));
    parameters_.swap(reset_parameters);
    scale_key_ = scale_key;
}

DifferentialCombinationFunction::Object DifferentialCombinationFunction::generate()
{
    if (!is_valid_parameter_count(parameters_.size())) {
        throw std::logic_error(
            std::string(class_name()) + " is not properly configured.");
    }
    auto scale = get_function(scale_key_);
    if (!scale) {
        throw std::logic_error(
            std::string(class_name()) + " is missing \"" + scale_key_ + "\" Function.");
    }

    const Object pairwise_difference_sum = sum_pairwise_differences(parameters_);
    return parameters_.at(0) + scale->generate() * pairwise_difference_sum;
}

bool DifferentialCombinationFunction::record(const std::vector<std::any>& params,
                                             const std::string& name)
{
    if (is_addressed_to_child(name, function_name())) {
        return Function<double>::record(params, name);
    }

    if (!is_valid_parameter_count(parameters_.size())) {
        throw std::logic_error(
            std::string(class_name()) + " is not properly configured.");
    }

    if (params.size() == parameters_.size()) {
        std::vector<Object> extracted = extract_recorded_parameters(params);
        parameters_.swap(extracted);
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
    if (is_addressed_to_child(name, function_name())) {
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
