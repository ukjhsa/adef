#ifndef WEIGHTED_AVERAGE_FUNCTION_H
#define WEIGHTED_AVERAGE_FUNCTION_H

#include <memory>
#include <vector>
#include <string>
#include <any>
#include "ScoredFunction.h"
#include "MemoryRetention.h"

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
- member (optional)
    - name: "memory_retention"
    - value: <tt>"reset"</tt> (default when omitted or @c null) or <tt>"rolling"</tt>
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
@brief Aggregate configuration for direct C++ construction of WeightedAverageFunction.
*/
    struct Config
    {
        std::shared_ptr<ScoringFunction> scoring_function;
        unsigned int object_size = 0;
        Object initial_value = 0.0;
        MemoryRetention memory_retention = MemoryRetention::Reset;
    };

    WeightedAverageFunction() = default;
/**
@brief Construct a WeightedAverageFunction directly from a Config aggregate.
@param config Configuration specifying non-null scoring_function, capacity,
       initial value, and memory retention policy.
@exception std::invalid_argument if @c config.scoring_function is null or
           @c config.memory_retention is invalid.
*/
    explicit WeightedAverageFunction(Config config);
    WeightedAverageFunction(const WeightedAverageFunction& rhs) = default;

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
- memory_retention: "reset" (optional; defaults to "reset"; also supports "rolling")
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
    "initial_value" : 0.5,
    "memory_retention" : "reset"
}
@endcode
.
*/
    void setup(const Configuration& config, const PrototypeManager& pm) override;

/**
@brief Configure the sample buffer capacity and reset buffered entries.
*/
    void set_object_size(unsigned int object_size);
/**
@brief Return the configured sample buffer capacity.
*/
    unsigned int object_size() const noexcept { return object_size_; }
/**
@brief Configure the initial value and reset the current weighted average to @p initial_value.
*/
    void set_initial_value(Object initial_value);
/**
@brief Return the configured initial weighted average value.
*/
    Object initial_value() const noexcept { return initial_value_; }

/**
@brief Set the post-consolidation sample memory retention policy.
@exception std::invalid_argument if @a retention is invalid or conflicts with active generation-window mode.
*/
    void set_memory_retention(MemoryRetention retention);

    MemoryRetention memory_retention() const noexcept override;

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

/// The configured initial weighted average value.
    Object initial_value_ = 0.0;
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
/// The list of valued objects (non-generation-window reset or rolling mode).
    std::vector<ValuedObject> valued_objects_;
/// Post-consolidation retention policy for non-generation-window sample memory.
    MemoryRetention memory_retention_ = MemoryRetention::Reset;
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
