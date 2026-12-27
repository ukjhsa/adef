#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include "cm/cf/func/JdeCrFunction.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Random.h"

namespace adef {

namespace {

constexpr const char* kClassName = "JdeCrFunction";
constexpr const char* kObjectKey = "object";
constexpr const char* kTauKey = "tau";
constexpr double kDefaultObject = 0.9;
constexpr double kDefaultTau = 0.1;

}

JdeCrFunction::JdeCrFunction(FunctionPtr object, FunctionPtr tau)
{
    auto cloned_object = clone_named_child(object, kObjectKey, kClassName);
    auto cloned_tau = clone_named_child(tau, kTauKey, kClassName);

    add_function(std::move(cloned_object));
    add_function(std::move(cloned_tau));
}

void JdeCrFunction::setup(const Configuration& config, const PrototypeManager& pm)
{
    auto object_fn = parse_required_child(config, pm, kObjectKey, kClassName);
    auto tau_fn = parse_required_child(config, pm, kTauKey, kClassName);

    functions_.clear();
    add_function(std::move(object_fn));
    add_function(std::move(tau_fn));

    object_ = kDefaultObject;
    tau_ = kDefaultTau;
}

void JdeCrFunction::set_object(FunctionPtr object)
{
    auto cloned = clone_named_child(object, kObjectKey, kClassName);
    replace_named_child(kObjectKey, std::move(cloned));
}

void JdeCrFunction::set_tau(FunctionPtr tau)
{
    auto cloned = clone_named_child(tau, kTauKey, kClassName);
    replace_named_child(kTauKey, std::move(cloned));
}

JdeCrFunction::Object JdeCrFunction::generate()
{
    if (!random_) {
        throw std::logic_error("JdeCrFunction random generator is not initialized.");
    }

    std::uniform_real_distribution<> unit_uniform;
    if (random_->generate(unit_uniform) < tau_) {
        return random_->generate(unit_uniform);
    }
    return object_;
}

void JdeCrFunction::prepare()
{
    object_ = prepare_and_generate_child(kObjectKey, kClassName);
    tau_ = prepare_and_generate_child(kTauKey, kClassName);
}

unsigned int JdeCrFunction::number_of_parameters() const
{
    return 0;
}

}
