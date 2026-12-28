#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include "cm/cf/func/JdeFFunction.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Random.h"

namespace adef {

namespace {

constexpr const char* kClassName = "JdeFFunction";
constexpr const char* kObjectKey = "object";
constexpr const char* kLowerBoundKey = "lower_bound";
constexpr const char* kUpperBoundKey = "upper_bound";
constexpr const char* kTauKey = "tau";
constexpr double kDefaultObject = 0.5;
constexpr double kDefaultLowerBound = 0.1;
constexpr double kDefaultUpperBound = 0.9;
constexpr double kDefaultTau = 0.1;

}

JdeFFunction::JdeFFunction(FunctionPtr object,
                           FunctionPtr lower_bound,
                           FunctionPtr upper_bound,
                           FunctionPtr tau)
{
    auto cloned_object = clone_named_child(object, kObjectKey, kClassName);
    auto cloned_lower_bound = clone_named_child(lower_bound, kLowerBoundKey, kClassName);
    auto cloned_upper_bound = clone_named_child(upper_bound, kUpperBoundKey, kClassName);
    auto cloned_tau = clone_named_child(tau, kTauKey, kClassName);

    add_function(std::move(cloned_object));
    add_function(std::move(cloned_lower_bound));
    add_function(std::move(cloned_upper_bound));
    add_function(std::move(cloned_tau));
}

void JdeFFunction::setup(const Configuration& config, const PrototypeManager& pm)
{
    auto object_fn = parse_required_child(config, pm, kObjectKey, kClassName);
    auto lower_bound_fn = parse_required_child(config, pm, kLowerBoundKey, kClassName);
    auto upper_bound_fn = parse_required_child(config, pm, kUpperBoundKey, kClassName);
    auto tau_fn = parse_required_child(config, pm, kTauKey, kClassName);

    functions_.clear();
    add_function(std::move(object_fn));
    add_function(std::move(lower_bound_fn));
    add_function(std::move(upper_bound_fn));
    add_function(std::move(tau_fn));

    object_ = kDefaultObject;
    lower_bound_ = kDefaultLowerBound;
    upper_bound_ = kDefaultUpperBound;
    tau_ = kDefaultTau;
}

void JdeFFunction::set_object(FunctionPtr object)
{
    auto cloned = clone_named_child(object, kObjectKey, kClassName);
    replace_named_child(kObjectKey, std::move(cloned));
}

void JdeFFunction::set_lower_bound(FunctionPtr lower_bound)
{
    auto cloned = clone_named_child(lower_bound, kLowerBoundKey, kClassName);
    replace_named_child(kLowerBoundKey, std::move(cloned));
}

void JdeFFunction::set_upper_bound(FunctionPtr upper_bound)
{
    auto cloned = clone_named_child(upper_bound, kUpperBoundKey, kClassName);
    replace_named_child(kUpperBoundKey, std::move(cloned));
}

void JdeFFunction::set_tau(FunctionPtr tau)
{
    auto cloned = clone_named_child(tau, kTauKey, kClassName);
    replace_named_child(kTauKey, std::move(cloned));
}

JdeFFunction::Object JdeFFunction::generate()
{
    if (!random_) {
        throw std::logic_error("JdeFFunction random generator is not initialized.");
    }

    std::uniform_real_distribution<> unit_uniform;
    if (random_->generate(unit_uniform) < tau_) {
        return lower_bound_ +
               random_->generate(unit_uniform) * upper_bound_;
    }
    return object_;
}

void JdeFFunction::prepare()
{
    object_ = prepare_and_generate_child(kObjectKey, kClassName);
    lower_bound_ = prepare_and_generate_child(kLowerBoundKey, kClassName);
    upper_bound_ = prepare_and_generate_child(kUpperBoundKey, kClassName);
    tau_ = prepare_and_generate_child(kTauKey, kClassName);
}

unsigned int JdeFFunction::number_of_parameters() const
{
    return 0;
}

}
