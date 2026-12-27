#ifndef SCORED_FUNCTION_H
#define SCORED_FUNCTION_H

#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>
#include <string>
#include "Function.h"
#include "cm/ControlledObject.h"
#include "sf/ScoringFunction.h"

namespace adef {

/**
@brief Abstract base class for functions that score recorded trials via a ScoringFunction.

JSON keys:
- `"scoring_function"` (required): ScoringFunction object configuration.
*/
template<typename T>
class ScoredFunction : public Function<T>
{
public:

    using Score = double;

    ScoredFunction() = default;
    ScoredFunction(const ScoredFunction& rhs) : Function<T>(rhs)
    {
        if (rhs.scoring_function_) {
            scoring_function_ = rhs.scoring_function_->clone();
        }
    }
    virtual ~ScoredFunction() = default;

    std::shared_ptr<ScoredFunction> clone() const
    {
        return std::dynamic_pointer_cast<ScoredFunction>(clone_impl());
    }

    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override
    {
        auto scoring_function_config = config.get_config("scoring_function");
        auto parsed_scoring_function =
            Function<T>::template parse_prototype<ScoringFunction>(
                scoring_function_config, pm, "\"scoring_function\"", "ScoredFunction");
        scoring_function_ = std::move(parsed_scoring_function);
    }

    /**
    @brief Stores @p scoring_function directly without cloning (strong exception guarantee).
    @exception std::invalid_argument if @p scoring_function is null.
    */
    void set_scoring_function(std::shared_ptr<ScoringFunction> scoring_function)
    {
        if (!scoring_function) {
            throw std::invalid_argument(
                "ScoredFunction requires a non-null \"scoring_function\".");
        }
        scoring_function_ = std::move(scoring_function);
    }

    /// Returns the configured ScoringFunction, or nullptr if unset.
    std::shared_ptr<ScoringFunction> scoring_function() const noexcept
    {
        return scoring_function_;
    }

    virtual void init(std::shared_ptr<Repository> repos) override
    {
        Function<T>::init(repos);
        if (scoring_function_) {
            scoring_function_->init(repos);
        }
    }

protected:

    std::shared_ptr<ScoringFunction> scoring_function_;

private:

    virtual std::shared_ptr<Prototype> clone_impl() const override = 0;
};

}

#endif
