#ifndef PROBABILISTIC_SWITCH_FUNCTION_H
#define PROBABILISTIC_SWITCH_FUNCTION_H

#include <cmath>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include "Function.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Random.h"

namespace adef {

/**
@brief Lazily switches between a default branch (`"object"`) and an alternative branch
(`"candidate"`) with Bernoulli probability supplied by `"probability"`.

prepare() refreshes `"probability"` and resets per-branch lazy preparation flags; each
branch is prepared once on its first selection until the next prepare().

Child names / JSON keys:
- `"object"` (required): Function<Object> default branch.
- `"candidate"` (required): Function<Object> alternative branch.
- `"probability"` (required): Function<double> switch probability.
*/
template<typename T>
class ProbabilisticSwitchFunction : public Function<T>
{
public:

    using Object = typename Function<T>::Object;
    using FunctionPtr = typename Function<T>::FunctionPtr;

    ProbabilisticSwitchFunction() = default;

    /**
    @brief Clones @p object, @p candidate, and @p probability as named child functions.
    @exception std::invalid_argument if any child is null or fails to clone.
    */
    ProbabilisticSwitchFunction(FunctionPtr object,
                                FunctionPtr candidate,
                                std::shared_ptr<Function<double>> probability)
    {
        auto cloned_object = Function<T>::clone_named_child(object, kObjectKey, kClassName);
        auto cloned_candidate =
            Function<T>::clone_named_child(candidate, kCandidateKey, kClassName);
        auto cloned_probability =
            Function<T>::template clone_named_child<double>(probability, kProbabilityKey, kClassName);

        Function<T>::add_function(std::move(cloned_object));
        Function<T>::add_function(std::move(cloned_candidate));
        BaseFunction::add_function(std::move(cloned_probability));
        probability_ = 0.0;
        object_prepared_ = false;
        candidate_prepared_ = false;
    }

    ProbabilisticSwitchFunction(const ProbabilisticSwitchFunction& rhs) = default;

    std::shared_ptr<ProbabilisticSwitchFunction> clone() const
    {
        return std::dynamic_pointer_cast<ProbabilisticSwitchFunction>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        auto object = Function<T>::parse_required_child(config, pm, kObjectKey, kClassName);
        auto candidate = Function<T>::parse_required_child(config, pm, kCandidateKey, kClassName);
        auto probability =
            Function<T>::template parse_required_child<double>(config, pm, kProbabilityKey, kClassName);

        BaseFunction::functions_.clear();
        Function<T>::add_function(object);
        Function<T>::add_function(candidate);
        BaseFunction::add_function(probability);
        probability_ = 0.0;
        object_prepared_ = false;
        candidate_prepared_ = false;
    }

    /**
    @brief Replaces the `"object"` child with a clone of @p object (strong exception guarantee).
    @exception std::invalid_argument if @p object is null or fails to clone.
    */
    void set_object(FunctionPtr object)
    {
        auto cloned = Function<T>::clone_named_child(object, kObjectKey, kClassName);
        BaseFunction::replace_named_child(kObjectKey, std::move(cloned));
        object_prepared_ = false;
    }

    /**
    @brief Replaces the `"candidate"` child with a clone of @p candidate (strong exception guarantee).
    @exception std::invalid_argument if @p candidate is null or fails to clone.
    */
    void set_candidate(FunctionPtr candidate)
    {
        auto cloned = Function<T>::clone_named_child(candidate, kCandidateKey, kClassName);
        BaseFunction::replace_named_child(kCandidateKey, std::move(cloned));
        candidate_prepared_ = false;
    }

    /**
    @brief Replaces the `"probability"` child with a clone of @p probability (strong exception guarantee).
    @exception std::invalid_argument if @p probability is null or fails to clone.
    */
    void set_probability(std::shared_ptr<Function<double>> probability)
    {
        auto cloned =
            Function<T>::template clone_named_child<double>(probability, kProbabilityKey, kClassName);
        BaseFunction::replace_named_child(kProbabilityKey, std::move(cloned));
    }

    /**
    @exception std::logic_error if RNG is uninitialized or branches are missing.
    @exception std::invalid_argument if cached probability is non-finite.
    */
    Object generate() override
    {
        if (!BaseFunction::random_) {
            throw std::logic_error(
                "ProbabilisticSwitchFunction random generator is not initialized.");
        }
        if (!std::isfinite(probability_)) {
            throw std::invalid_argument(
                "ProbabilisticSwitchFunction probability must be finite.");
        }

        auto object = Function<T>::get_function(kObjectKey);
        auto candidate = Function<T>::get_function(kCandidateKey);
        if (!object || !candidate) {
            throw std::logic_error(
                "ProbabilisticSwitchFunction is not properly configured.");
        }

        std::uniform_real_distribution<double> unit_uniform;
        const bool use_candidate = BaseFunction::random_->generate(unit_uniform) < probability_;
        return use_candidate
                   ? generate_from_branch(*candidate, candidate_prepared_)
                   : generate_from_branch(*object, object_prepared_);
    }

    void prepare() override
    {
        probability_ =
            Function<T>::template prepare_and_generate_child<double>(kProbabilityKey, kClassName);
        object_prepared_ = false;
        candidate_prepared_ = false;
    }

    unsigned int number_of_parameters() const override
    {
        return 0;
    }

private:

    static constexpr const char* kClassName = "ProbabilisticSwitchFunction";
    static constexpr const char* kObjectKey = "object";
    static constexpr const char* kCandidateKey = "candidate";
    static constexpr const char* kProbabilityKey = "probability";

    double probability_ = 0.0;
    bool object_prepared_ = false;
    bool candidate_prepared_ = false;

    static Object generate_from_branch(Function<Object>& branch, bool& is_prepared)
    {
        if (!is_prepared) {
            branch.prepare();
            is_prepared = true;
        }
        return branch.generate();
    }

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<ProbabilisticSwitchFunction>(*this);
    }
};

using IntegerProbabilisticSwitchFunction = ProbabilisticSwitchFunction<int>;
using RealProbabilisticSwitchFunction = ProbabilisticSwitchFunction<double>;
using IntegerControlProbabilisticSwitchFunction =
    ProbabilisticSwitchFunction<std::shared_ptr<IntegerFunction>>;
using RealControlProbabilisticSwitchFunction =
    ProbabilisticSwitchFunction<std::shared_ptr<RealFunction>>;

}

#endif
