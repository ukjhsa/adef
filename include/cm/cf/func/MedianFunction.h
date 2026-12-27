#ifndef MEDIAN_FUNCTION_H
#define MEDIAN_FUNCTION_H

#include <memory>
#include <vector>
#include <string>
#include <any>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <type_traits>
#include "GatherInfoFunction.h"
#include "MemoryRetention.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "cm/ControlledObject.h"
#include "Individual.h"

namespace adef {

/**
@brief Computes the median of buffered arithmetic samples on consolidate().

JSON keys:
- `"storage_size"` (required): unsigned int sample capacity (0 disables recording).
- `"initial_value"` (required): initial median returned prior to first non-empty consolidation.
- `"memory_retention"` (optional): `"reset"` (default) or `"rolling"`.
*/
template<typename T>
class MedianFunction : public GatherInfoFunction<T>
{
    static_assert(std::is_arithmetic<T>::value,
                  "MedianFunction supports only arithmetic type");
public:

    using Object = typename GatherInfoFunction<T>::Object;

    MedianFunction() = default;

    /**
    @brief Initializes capacity (@p storage_size == 0 disables recording), initial median, and retention policy.
    @exception std::invalid_argument if @p retention is invalid.
    */
    MedianFunction(unsigned int storage_size,
                   Object initial_value,
                   MemoryRetention retention = MemoryRetention::Reset)
    {
        validate_memory_retention(retention, kClassName, false);
        storage_size_ = storage_size;
        initial_value_ = initial_value;
        median_ = initial_value;
        memory_retention_ = retention;
        storage_.reserve(storage_size);
    }
    MedianFunction(const MedianFunction& rhs) = default;

    std::shared_ptr<MedianFunction> clone() const
    {
        return std::static_pointer_cast<MedianFunction>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        const auto parsed_retention = parse_memory_retention(config, kClassName);
        const Object parsed_initial_value = Function<T>::parse_controlled_object(
            config.get_config("initial_value"), pm, kClassName, "\"initial_value\"").object;
        const unsigned int parsed_storage_size = Function<T>::parse_required_uint(
            config, "storage_size", kClassName);
        std::vector<Object> parsed_storage;
        parsed_storage.reserve(parsed_storage_size);
        GatherInfoFunction<T>::setup(config, pm);

        initial_value_ = parsed_initial_value;
        median_ = parsed_initial_value;
        memory_retention_ = parsed_retention;

        storage_counter_ = 0;
        storage_.swap(parsed_storage);

        generation_window_mode_ = false;
        active_generation_ = kInitialGeneration;
        windowed_storage_.clear();
    }

    /// Updates sample capacity and clears buffered entries.
    void set_storage_size(unsigned int storage_size)
    {
        std::vector<Object> next_storage;
        next_storage.reserve(storage_size);
        storage_size_ = storage_size;
        storage_counter_ = 0;
        storage_.swap(next_storage);
        windowed_storage_.clear();
    }

    unsigned int storage_size() const noexcept
    {
        return storage_size_;
    }

    /// Updates initial_value and resets the current median to @p initial_value.
    void set_initial_value(Object initial_value)
    {
        initial_value_ = initial_value;
        median_ = initial_value;
    }

    Object initial_value() const noexcept
    {
        return initial_value_;
    }

    /// @exception std::invalid_argument if @p retention is invalid or conflicts with generation-window mode.
    void set_memory_retention(MemoryRetention retention)
    {
        validate_memory_retention(retention, kClassName, generation_window_mode_);
        memory_retention_ = retention;
    }

    MemoryRetention memory_retention() const noexcept override
    {
        return memory_retention_;
    }

    Object generate() override
    {
        return median_;
    }

    bool record(const std::vector<std::any>& params,
                const std::string& = "") override
    {
        if (storage_size_ == 0) {
            return true;
        }
        if (generation_window_mode_) {
            if (params.empty()) {
                return true;
            }
            auto& bucket_values = active_generation_bucket();
            for (const auto& param : params) {
                bucket_values.push_back(std::any_cast<Object>(param));
            }
            return true;
        }
        for (const auto& param : params) {
            record_into_ring_buffer(std::any_cast<Object>(param));
        }
        return true;
    }

    bool record(const std::vector<std::any>& params,
                std::shared_ptr<const Individual>,
                std::shared_ptr<const Individual>,
                const std::string& name = "") override
    {
        return record(params, name);
    }

    void set_generation_window_mode(bool enabled) override
    {
        validate_generation_window_mode(enabled, memory_retention_, kClassName);
        generation_window_mode_ = enabled;
        reset_generation_window();
    }

    void reset_generation_window() override
    {
        active_generation_ = kInitialGeneration;
        windowed_storage_.clear();
    }

    void set_active_generation(int generation) override
    {
        active_generation_ = generation;
    }

    void evict_before_generation(int min_generation) override
    {
        if (!generation_window_mode_) {
            return;
        }
        windowed_storage_.erase(
            std::remove_if(windowed_storage_.begin(),
                           windowed_storage_.end(),
                           [min_generation](const GenerationBucket& bucket) {
                               return bucket.generation < min_generation;
                           }),
            windowed_storage_.end());
    }

    void consolidate() override
    {
        if (generation_window_mode_) {
            consolidate_windowed_samples();
            return;
        }
        consolidate_buffered_samples();
    }

    unsigned int number_of_parameters() const override
    {
        return storage_size_;
    }

private:

    static constexpr const char* kClassName = "MedianFunction";
    static constexpr int kInitialGeneration = 1;

    struct GenerationBucket {
        int generation = 0;
        std::vector<Object> values;
    };

    Object initial_value_{};
    Object median_{};
    using GatherInfoFunction<T>::storage_size_;
    unsigned int storage_counter_ = 0;
    std::vector<Object> storage_;
    MemoryRetention memory_retention_ = MemoryRetention::Reset;
    bool generation_window_mode_ = false;
    int active_generation_ = kInitialGeneration;
    std::vector<GenerationBucket> windowed_storage_;

    void record_into_ring_buffer(Object value)
    {
        if (storage_.size() < storage_size_) {
            storage_.push_back(value);
        }
        else {
            storage_[storage_counter_] = value;
        }
        storage_counter_ = (storage_counter_ + 1) % storage_size_;
    }

    std::vector<Object> collect_windowed_samples() const
    {
        std::size_t total_count = 0;
        for (const auto& bucket : windowed_storage_) {
            total_count += bucket.values.size();
        }
        std::vector<Object> samples;
        samples.reserve(total_count);
        for (const auto& bucket : windowed_storage_) {
            samples.insert(samples.end(), bucket.values.begin(), bucket.values.end());
        }
        return samples;
    }

    void consolidate_windowed_samples()
    {
        auto samples = collect_windowed_samples();
        if (samples.empty()) {
            return;
        }
        update_median_from_values(samples);
    }

    void consolidate_buffered_samples()
    {
        if (storage_.empty()) {
            return;
        }
        auto samples = storage_;
        update_median_from_values(samples);

        if (memory_retention_ == MemoryRetention::Reset) {
            storage_.clear();
            storage_counter_ = 0;
        }
    }

    std::vector<Object>& active_generation_bucket()
    {
        if (!windowed_storage_.empty() &&
            windowed_storage_.back().generation == active_generation_) {
            return windowed_storage_.back().values;
        }
        auto bucket_it = std::find_if(windowed_storage_.begin(),
                                      windowed_storage_.end(),
                                      [this](const GenerationBucket& bucket) {
                                          return bucket.generation == active_generation_;
                                      });
        if (bucket_it == windowed_storage_.end()) {
            windowed_storage_.push_back(GenerationBucket{ active_generation_, {} });
            return windowed_storage_.back().values;
        }
        return bucket_it->values;
    }

    static Object midpoint_without_overflow(Object lower_middle, Object upper_middle)
    {
        if constexpr (std::is_floating_point_v<Object>) {
            const Object sum = lower_middle + upper_middle;
            return std::isfinite(sum) ? (sum / 2) : (lower_middle / 2 + upper_middle / 2);
        }
        else if constexpr (std::is_signed_v<Object>) {
            if ((lower_middle < 0) != (upper_middle < 0)) {
                return (lower_middle + upper_middle) / 2;
            }
            return (lower_middle / 2) + (upper_middle / 2) +
                   ((lower_middle % 2 + upper_middle % 2) / 2);
        }
        else {
            return lower_middle + (upper_middle - lower_middle) / 2;
        }
    }

    void update_median_from_values(std::vector<Object>& values)
    {
        const auto count = values.size();
        const auto middle_it = values.begin() + static_cast<std::ptrdiff_t>(count / 2);
        std::nth_element(values.begin(), middle_it, values.end());

        if (count % 2 == 0) {
            const Object upper_middle = *middle_it;
            const Object lower_middle = *std::max_element(values.begin(), middle_it);
            median_ = midpoint_without_overflow(lower_middle, upper_middle);
        }
        else {
            median_ = *middle_it;
        }
    }

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<MedianFunction>(*this);
    }
};

using IntegerMedianFunction = MedianFunction<int>;
using RealMedianFunction = MedianFunction<double>;

}

#endif
