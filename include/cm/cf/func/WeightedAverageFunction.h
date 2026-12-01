#ifndef WEIGHTED_AVERAGE_FUNCTION_H
#define WEIGHTED_AVERAGE_FUNCTION_H

#include <memory>
#include <vector>
#include <string>
#include <any>
#include "ScoredFunction.h"

namespace adef {

class Configuration;
class PrototypeManager;
class Individual;

/**
@brief WeightedAverageFunction calculates the weighted average value.

WeightedAverageFunction has the following feature:
- generate(): return the weighted average.
- record(): record values into the memory.
- prepare(): do nothing.
- consolidate(): update the weighted average value after a completed generation/period.

ADEF supports many kinds of WeightedAverageFunction:
- WeightedAverageFunction.

@par The configuration
WeightedAverageFunction has extra configurations:
- member
    - name: "object_size"
    - value: <tt>unsigned int</tt>
- member
    - name: "initial_value"
    - value: number configuration
             depends on WeightedAverageFunction::Object.
.
See setup() for the details.
*/
class WeightedAverageFunction : public ScoredFunction<double>
{
public:

    using T = double;
/// @copydoc Function::Object
    using Object = typename Function<T>::Object;
/// @copydoc ScoredFunction::Score
    using Score = typename ScoredFunction<T>::Score;

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<WeightedAverageFunction> clone() const
    {
        return std::dynamic_pointer_cast<WeightedAverageFunction>(clone_impl());
    }
/**
@brief Set up the internal states.

If @em SomeThing is the WeightedAverageFunction and
has the following configuration:
- scoring_function: SuccessScoringFunction
- object_size: 50
- initial_value: 0.5
.
its configuration should be
- JSON configuration
@code
"SomeThing" : {
    "classname" : WeightedAverageFunction,
    "scoring_function" : {
        "classname" : "SuccessScoringFunction"
    },
    "object_size" : 50,
    "initial_value" : 0.5
}
@endcode
.
*/
    void setup(const Configuration& config, const PrototypeManager& pm) override;

    Object generate() override;

    bool record(const std::vector<std::any>& params, const std::string& name = "") override;

    bool record(const std::vector<std::any>& params,
                std::shared_ptr<const Individual> parent,
                std::shared_ptr<const Individual> offspring,
                const std::string& name = "") override;

    void set_generation_window_mode(bool enabled) override;

    void reset_generation_window() override;

    void set_active_generation(int generation) override;

    void evict_before_generation(int min_generation) override;

    void consolidate() override;

    unsigned int number_of_parameters() const override;

private:

/// The value of weighted average.
    Object weighted_average_ = 0.0;
/// The size of valued object.
    unsigned int object_size_ = 0;

/// The type of the encapsulated object.
    using CO = ControlledObject<Object>;

/// ValuedObject contains informations of the object including its score.
    struct ValuedObject {

        Score score_ = 0.0;  ///< The score of the object.
        CO object_;          ///< The object.
    };
/// Generation-tagged bucket of scored values for sliding-window mode.
    struct GenerationBucket {
        int generation = 0;
        std::vector<ValuedObject> entries;
    };
/// The counter of the valued object.
    unsigned int valued_object_counter_ = 0;
/// The list of valued objects (fixed-period mode).
    std::vector<ValuedObject> valued_objects_;
/// Whether generation-tagged sliding-window retention is active.
    bool generation_window_mode_ = false;
/// Current 1-indexed generation stamped onto recorded values in sliding-window mode.
    int active_generation_ = 1;
/// Generation-tagged buckets for sliding-window mode.
    std::vector<GenerationBucket> windowed_buckets_;

    using ScoredFunction<T>::scoring_function_;

private:

    std::vector<ValuedObject>& active_generation_bucket();

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<WeightedAverageFunction>(*this);
    }
};

}

#endif // WEIGHTED_AVERAGE_FUNCTION_H
