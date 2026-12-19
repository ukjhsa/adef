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
    auto parse_required_child = [&](const char* key) -> FunctionPtr {
        auto child_config = config.get_config(key);
        if (!child_config.is_object()) {
            throw std::invalid_argument(
                std::string("JdeFFunction requires a valid \"") + key + "\" Function.");
        }
        auto fn = make_and_setup_type<Function<Object>>(child_config, pm);
        if (!fn) {
            throw std::invalid_argument(
                std::string("JdeFFunction requires a valid \"") + key + "\" Function.");
        }
        fn->set_function_name(key);
        return fn;
    };

    auto object = parse_required_child("object");
    auto lower_bound = parse_required_child("lower_bound");
    auto upper_bound = parse_required_child("upper_bound");
    auto tau = parse_required_child("tau");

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
    auto prepare_and_generate = [&](const char* key) -> Object {
        auto fn = get_function(key);
        if (!fn) {
            throw std::logic_error(
                std::string("JdeFFunction is missing \"") + key + "\" Function.");
        }
        fn->prepare();
        return fn->generate();
    };

    object_ = prepare_and_generate("object");
    lower_bound_ = prepare_and_generate("lower_bound");
    upper_bound_ = prepare_and_generate("upper_bound");
    tau_ = prepare_and_generate("tau");
}

unsigned int JdeFFunction::number_of_parameters() const
{
    return 0;
}

}
