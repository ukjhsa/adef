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

JdeFFunction::JdeFFunction(FunctionPtr object,
                           FunctionPtr lower_bound,
                           FunctionPtr upper_bound,
                           FunctionPtr tau)
{
    auto cloned_object = clone_named_child(object, "object", "JdeFFunction");
    auto cloned_lb = clone_named_child(lower_bound, "lower_bound", "JdeFFunction");
    auto cloned_ub = clone_named_child(upper_bound, "upper_bound", "JdeFFunction");
    auto cloned_tau = clone_named_child(tau, "tau", "JdeFFunction");

    add_function(std::move(cloned_object));
    add_function(std::move(cloned_lb));
    add_function(std::move(cloned_ub));
    add_function(std::move(cloned_tau));
}

void JdeFFunction::setup(const Configuration& config, const PrototypeManager& pm)
{
    auto object = parse_required_child(config, pm, "object", "JdeFFunction");
    auto lower_bound = parse_required_child(config, pm, "lower_bound", "JdeFFunction");
    auto upper_bound = parse_required_child(config, pm, "upper_bound", "JdeFFunction");
    auto tau = parse_required_child(config, pm, "tau", "JdeFFunction");

    functions_.clear();
    add_function(object);
    add_function(lower_bound);
    add_function(upper_bound);
    add_function(tau);

    object_ = 0.5;
    lower_bound_ = 0.1;
    upper_bound_ = 0.9;
    tau_ = 0.1;
}

void JdeFFunction::set_object(FunctionPtr object)
{
    auto cloned = clone_named_child(object, "object", "JdeFFunction");
    replace_named_child("object", std::move(cloned));
}

void JdeFFunction::set_lower_bound(FunctionPtr lower_bound)
{
    auto cloned = clone_named_child(lower_bound, "lower_bound", "JdeFFunction");
    replace_named_child("lower_bound", std::move(cloned));
}

void JdeFFunction::set_upper_bound(FunctionPtr upper_bound)
{
    auto cloned = clone_named_child(upper_bound, "upper_bound", "JdeFFunction");
    replace_named_child("upper_bound", std::move(cloned));
}

void JdeFFunction::set_tau(FunctionPtr tau)
{
    auto cloned = clone_named_child(tau, "tau", "JdeFFunction");
    replace_named_child("tau", std::move(cloned));
}

JdeFFunction::Object JdeFFunction::generate()
{
    if (!random_) {
        throw std::logic_error("JdeFFunction random generator is not initialized.");
    }

    std::uniform_real_distribution<> uniform;
    if (random_->generate(uniform) < tau_) {
        return lower_bound_ +
               random_->generate(uniform) * upper_bound_;
    }
    else {
        return object_;
    }
}

void JdeFFunction::prepare()
{
    object_ = prepare_and_generate_child("object", "JdeFFunction");
    lower_bound_ = prepare_and_generate_child("lower_bound", "JdeFFunction");
    upper_bound_ = prepare_and_generate_child("upper_bound", "JdeFFunction");
    tau_ = prepare_and_generate_child("tau", "JdeFFunction");
}

unsigned int JdeFFunction::number_of_parameters() const
{
    return 0;
}

}
