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
@brief Computes a score-weighted average of buffered real samples on consolidate().

JSON keys:
- `"scoring_function"` (required): ScoringFunction object.
- `"object_size"` (required): unsigned int sample buffer capacity (0 disables recording).
- `"initial_value"` (required): initial weighted average returned prior to first positive-weight consolidation.
- `"memory_retention"` (optional): `"reset"` (default) or `"rolling"`.
*/
class WeightedAverageFunction : public ScoredFunction<double>
{
public:

    using T = double;
    using Object = typename Function<T>::Object;
    using Score = typename ScoredFunction<T>::Score;

    struct Config
    {
        std::shared_ptr<ScoringFunction> scoring_function;
        unsigned int object_size = 0;
        Object initial_value = 0.0;
        MemoryRetention memory_retention = MemoryRetention::Reset;
    };

    WeightedAverageFunction() = default;

    /// @exception std::invalid_argument if @c config.scoring_function is null or @c config.memory_retention is invalid.
    explicit WeightedAverageFunction(Config config);
    WeightedAverageFunction(const WeightedAverageFunction& rhs) = default;

    std::shared_ptr<WeightedAverageFunction> clone() const
    {
        return std::dynamic_pointer_cast<WeightedAverageFunction>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override;

    /// Updates sample buffer capacity and resets buffered entries.
    void set_object_size(unsigned int object_size);

    unsigned int object_size() const noexcept { return object_size_; }

    /// Updates initial_value and resets the current weighted average to @p initial_value.
    void set_initial_value(Object initial_value);

    Object initial_value() const noexcept { return initial_value_; }

    /// @exception std::invalid_argument if @p retention is invalid or conflicts with generation-window mode.
    void set_memory_retention(MemoryRetention retention);

    MemoryRetention memory_retention() const noexcept override;

    Object generate() override;

    bool record(const std::vector<std::any>& params, const std::string& name = "") override;

    /// @exception std::logic_error if scoring_function is unset when object_size > 0.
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

    using CO = ControlledObject<Object>;

    struct ValuedObject {
        Score score_ = 0.0;
        CO object_;
    };

    struct GenerationBucket {
        int generation = 0;
        std::vector<ValuedObject> entries;
    };

    Object initial_value_ = 0.0;
    Object weighted_average_ = 0.0;
    unsigned int object_size_ = 0;
    unsigned int valued_object_counter_ = 0;
    std::vector<ValuedObject> valued_objects_;
    MemoryRetention memory_retention_ = MemoryRetention::Reset;
    bool generation_window_mode_ = false;
    int active_generation_ = 1;
    std::vector<GenerationBucket> windowed_buckets_;

    using ScoredFunction<T>::scoring_function_;

    void append_to_ring_buffer(const ValuedObject& entry);
    void clear_buffered_entries_if_needed();
    std::vector<ValuedObject>& active_generation_bucket();

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<WeightedAverageFunction>(*this);
    }
};

}

#endif
