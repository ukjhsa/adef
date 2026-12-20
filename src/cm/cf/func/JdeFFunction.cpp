#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include "cm/cf/func/JdeFFunction.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Random.h"

namespace adef {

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
