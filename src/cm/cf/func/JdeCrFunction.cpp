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
    auto parse_required_child = [&](const char* key) -> FunctionPtr {
        auto child_config = config.get_config(key);
        if (!child_config.is_object()) {
            throw std::invalid_argument(
                std::string("JdeCrFunction requires a valid \"") + key + "\" Function.");
        }
        auto fn = make_and_setup_type<Function<Object>>(child_config, pm);
        if (!fn) {
            throw std::invalid_argument(
                std::string("JdeCrFunction requires a valid \"") + key + "\" Function.");
        }
        fn->set_function_name(key);
        return fn;
    };

    auto object = parse_required_child("object");
    auto tau = parse_required_child("tau");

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
    auto prepare_and_generate = [&](const char* key) -> Object {
        auto fn = get_function(key);
        if (!fn) {
            throw std::logic_error(
                std::string("JdeCrFunction is missing \"") + key + "\" Function.");
        }
        fn->prepare();
        return fn->generate();
    };

    object_ = prepare_and_generate("object");
    tau_ = prepare_and_generate("tau");
}

unsigned int JdeCrFunction::number_of_parameters() const
{
    return 0;
}

}
