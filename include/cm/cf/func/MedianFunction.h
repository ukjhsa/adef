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
@brief MedianFunction generates the median value
from gathering informations.
@tparam T The type of the object. It must be arithmetic type.

MedianFunction has the following feature:
- generate(): return the median value.
- record(): record parameters into the storage.
- prepare(): do nothing.
- consolidate(): update the median value from storage after a completed generation/period.

ADEF supports many kinds of MedianFunction:
- IntegerMedianFunction.
- RealMedianFunction.

@par The configuration
MedianFunction has extra configurations:
- member
    - name: "initial_value"
    - value: number configuration
- member (optional)
    - name: "memory_retention"
    - value: <tt>"reset"</tt> (default when omitted or @c null) or <tt>"rolling"</tt>
.
See setup() for the details.
*/
template<typename T>
class MedianFunction : public GatherInfoFunction<T>
{
    static_assert(std::is_arithmetic<T>::value,
                  "MedianFunction supports only arithmetic type");
public:

/// @copydoc GatherInfoFunction::Object
    using Object = typename GatherInfoFunction<T>::Object;

    MedianFunction() = default;
/**
@brief Construct a MedianFunction with explicit capacity, initial value, and memory retention.
@param storage_size Maximum number of buffered samples (0 disables sample recording).
@param initial_value Initial median returned prior to the first non-empty consolidation.
@param retention Post-consolidation sample memory retention policy (defaults to Reset).
@exception std::invalid_argument if @p retention is not a valid MemoryRetention enumerator.
*/
    MedianFunction(unsigned int storage_size,
                   Object initial_value,
                   MemoryRetention retention = MemoryRetention::Reset)
    {
        validate_memory_retention(retention, "MedianFunction", false);
        storage_size_ = storage_size;
        initial_value_ = initial_value;
        median_ = initial_value;
        memory_retention_ = retention;
        storage_.reserve(storage_size);
    }
    MedianFunction(const MedianFunction& rhs) = default;

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<MedianFunction> clone() const
    {
        return std::static_pointer_cast<MedianFunction>(clone_impl());
    }

/**
@brief Set up the internal states.

If @em SomeThing is the ::RealMedianFunction and
has the following configuration:
- storage_size: 50
- initial_value: 0.5
- memory_retention: "reset" (optional; defaults to "reset"; also supports "rolling")
.
its configuration should be
- JSON configuration
@code
"SomeThing" : {
    "classname" : "RealMedianFunction",
    "storage_size" : 50,
    "initial_value" : 0.5,
    "memory_retention" : "reset"
}
@endcode
.
*/
    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        const auto parsed_retention = parse_memory_retention(config, "MedianFunction");
        const Object parsed_initial_value = Function<T>::parse_controlled_object(
            config.get_config("initial_value"), pm, "MedianFunction", "\"initial_value\"").object;
        const unsigned int parsed_storage_size = Function<T>::parse_required_uint(
            config, "storage_size", "MedianFunction");
        std::vector<Object> parsed_storage;
        parsed_storage.reserve(parsed_storage_size);
        GatherInfoFunction<T>::setup(config, pm);

        initial_value_ = parsed_initial_value;
        median_ = parsed_initial_value;
        memory_retention_ = parsed_retention;

        storage_counter_ = 0;
        storage_.swap(parsed_storage);

        generation_window_mode_ = false;
        active_generation_ = 1;
        windowed_storage_.clear();
    }

/**
@brief Configure the sample storage capacity and reset buffered samples.
*/
    void set_storage_size(unsigned int storage_size)
    {
        std::vector<Object> next_storage;
        next_storage.reserve(storage_size);
        storage_size_ = storage_size;
        storage_counter_ = 0;
        storage_.swap(next_storage);
        windowed_storage_.clear();
    }
/**
@brief Return the configured sample storage capacity.
*/
    unsigned int storage_size() const noexcept
    {
        return storage_size_;
    }
/**
@brief Configure the initial value and reset the current median to @p initial_value.
*/
    void set_initial_value(Object initial_value)
    {
        initial_value_ = initial_value;
        median_ = initial_value;
    }
/**
@brief Return the configured initial median value.
*/
    Object initial_value() const noexcept
    {
        return initial_value_;
    }

/**
@brief Set the post-consolidation sample memory retention policy.
@exception std::invalid_argument if @a retention is invalid or conflicts with active generation-window mode.
*/
    void set_memory_retention(MemoryRetention retention)
    {
        validate_memory_retention(retention, "MedianFunction", generation_window_mode_);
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
                const std::string& /*name*/ = "") override
    {
        if (storage_size_ == 0) {
            return true;
        }
        if (generation_window_mode_) {
            if (params.empty()) {
                return true;
            }
            auto& bucket_values = active_generation_bucket();
            for (auto&& param : params) {
                bucket_values.push_back(std::any_cast<Object>(param));
            }
            return true;
        }
        for (auto&& param : params) {
            const auto value = std::any_cast<Object>(param);
            if (storage_.size() < storage_size_) {
                storage_.push_back(value);
            }
            else {
                storage_[storage_counter_] = value;
            }
            storage_counter_ = (storage_counter_ + 1) % storage_size_;
        }
        return true;
    }

    bool record(const std::vector<std::any>& params,
                std::shared_ptr<const Individual> /*parent*/,
                std::shared_ptr<const Individual> /*offspring*/,
                const std::string& name = "") override
    {
        return record(params, name);
    }

    void set_generation_window_mode(bool enabled) override
    {
        validate_generation_window_mode(enabled, memory_retention_, "MedianFunction");
        generation_window_mode_ = enabled;
        reset_generation_window();
    }

    void reset_generation_window() override
    {
        active_generation_ = 1;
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
            std::size_t total_size = 0;
            for (const auto& bucket : windowed_storage_) {
                total_size += bucket.values.size();
            }
            if (total_size == 0) {
                return;
            }

            std::vector<Object> sorted_storage;
            sorted_storage.reserve(total_size);
            for (const auto& bucket : windowed_storage_) {
                sorted_storage.insert(sorted_storage.end(),
                                      bucket.values.begin(),
                                      bucket.values.end());
            }
            update_median_from_values(sorted_storage);
            return;
        }

        if (storage_.empty()) {
            return;
        }

        auto sorted_storage = storage_;
        update_median_from_values(sorted_storage);

        if (memory_retention_ == MemoryRetention::Reset) {
            storage_.clear();
            storage_counter_ = 0;
        }
    }
/**
@brief Return the number of parameters to be recorded.
@return The maximum of the number of parameters.
*/
    unsigned int number_of_parameters() const override
    {
        return storage_size_;
    }

private:

    struct GenerationBucket {
        int generation = 0;
        std::vector<Object> values;
    };

/// The configured initial median value.
    Object initial_value_{};
/// The median value.
    Object median_{};
/// @copydoc GatherInfoFunction::storage_size_
    using GatherInfoFunction<T>::storage_size_;
/// The counter of the storage.
    unsigned int storage_counter_ = 0;
/// The storage for non-generation-window mode (reset or rolling retention).
    std::vector<Object> storage_;
/// Post-consolidation retention policy for non-generation-window sample memory.
    MemoryRetention memory_retention_ = MemoryRetention::Reset;
/// Whether generation-tagged sliding-window retention is active.
    bool generation_window_mode_ = false;
/// Current 1-indexed generation stamped onto recorded values in sliding-window mode.
    int active_generation_ = 1;
/// Generation-tagged buckets for sliding-window mode.
    std::vector<GenerationBucket> windowed_storage_;

private:

    std::vector<Object>& active_generation_bucket()
    {
        if (!windowed_storage_.empty() &&
            windowed_storage_.back().generation == active_generation_) {
            return windowed_storage_.back().values;
        }
        auto it = std::find_if(windowed_storage_.begin(),
                               windowed_storage_.end(),
                               [this](const GenerationBucket& bucket) {
                                   return bucket.generation == active_generation_;
                               });
        if (it == windowed_storage_.end()) {
            windowed_storage_.push_back(GenerationBucket{ active_generation_, {} });
            return windowed_storage_.back().values;
        }
        return it->values;
    }

    void update_median_from_values(std::vector<Object>& values)
    {
        const auto size = values.size();
        const auto mid_it = values.begin() + static_cast<std::ptrdiff_t>(size / 2);
        std::nth_element(values.begin(), mid_it, values.end());

        if (size % 2 == 0) {
            const Object hi = *mid_it;
            const Object lo = *std::max_element(values.begin(), mid_it);
            if constexpr (std::is_floating_point_v<Object>) {
                const Object sum = lo + hi;
                median_ = std::isfinite(sum) ? (sum / 2) : (lo / 2 + hi / 2);
            }
            else {
                if constexpr (std::is_signed_v<Object>) {
                    if ((lo < 0) != (hi < 0)) {
                        median_ = (lo + hi) / 2;
                    }
                    else {
                        median_ = (lo / 2) + (hi / 2) + ((lo % 2 + hi % 2) / 2);
                    }
                }
                else {
                    median_ = lo + (hi - lo) / 2;
                }
            }
        }
        else {
            median_ = *mid_it;
        }
    }

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<MedianFunction>(*this);
    }
};

/**
@brief IntegerMedianFunction is the MedianFunction that
controls the integer number.
*/
using IntegerMedianFunction = MedianFunction<int>;
/**
@brief RealMedianFunction is the MedianFunction that
controls the real number.
*/
using RealMedianFunction = MedianFunction<double>;

}

#endif // MEDIAN_FUNCTION_H
