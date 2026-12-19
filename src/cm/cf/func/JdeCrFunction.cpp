#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include "cm/cf/func/JdeCrFunction.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Random.h"

namespace adef {

void JdeCrFunction::setup(const Configuration& config, const PrototypeManager& pm)
{
    auto object = parse_required_child(config, pm, "object", "JdeCrFunction");
    auto tau = parse_required_child(config, pm, "tau", "JdeCrFunction");

    functions_.clear();
    add_function(object);
    add_function(tau);

    object_ = 0.9;
    tau_ = 0.1;
}

JdeCrFunction::Object JdeCrFunction::generate()
{
    if (!random_) {
        throw std::logic_error("JdeCrFunction random generator is not initialized.");
    }

    std::uniform_real_distribution<> uniform;
    if (random_->generate(uniform) < tau_) {
        return random_->generate(uniform);
    }
    else {
        return object_;
    }
}

void JdeCrFunction::prepare()
{
    object_ = prepare_and_generate_child("object", "JdeCrFunction");
    tau_ = prepare_and_generate_child("tau", "JdeCrFunction");
}

unsigned int JdeCrFunction::number_of_parameters() const
{
    return 0;
}

}
