#include <algorithm>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>
#include <string>
#include <any>
#include <cmath>
#include "cm/cf/func/WeightedAverageFunction.h"
#include "cm/cf/func/MemoryRetention.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Individual.h"

namespace adef {

namespace {

constexpr const char* kClassName = "WeightedAverageFunction";
constexpr int kInitialGeneration = 1;
constexpr WeightedAverageFunction::Score kZeroScore = 0.0;
constexpr WeightedAverageFunction::Score kUnitWeight = 1.0;

struct WeightNormalization {
    WeightedAverageFunction::Score max_score = kZeroScore;
    bool has_infinite_score = false;

    WeightedAverageFunction::Score weight_for(
        WeightedAverageFunction::Score score) const noexcept
    {
        if (has_infinite_score) {
            return (std::isinf(score) && score > kZeroScore) ? kUnitWeight : kZeroScore;
        }
        return score > kZeroScore ? (score / max_score) : kZeroScore;
    }
};

template<typename ForEachEntry>
WeightedAverageFunction::Score find_max_positive_score(ForEachEntry&& for_each_entry)
{
    WeightedAverageFunction::Score max_score = kZeroScore;
    for_each_entry([&max_score](WeightedAverageFunction::Score score,
                                WeightedAverageFunction::Object) {
        if (score > max_score) {
            max_score = score;
        }
    });
    return max_score;
}

template<typename ForEachEntry>
WeightedAverageFunction::Object compute_overflow_safe_weighted_average(
    const WeightNormalization& normalization,
    WeightedAverageFunction::Score total_weight,
    ForEachEntry&& for_each_entry)
{
    WeightedAverageFunction::Object safe_average = 0.0;
    for_each_entry([&](WeightedAverageFunction::Score score,
                       WeightedAverageFunction::Object object) {
        const auto weight = normalization.weight_for(score);
        if (weight > kZeroScore) {
            safe_average += (weight / total_weight) * object;
        }
    });
    return safe_average;
}

template<typename ForEachEntry>
void update_weighted_average_from_entries(WeightedAverageFunction::Object& weighted_average,
                                          ForEachEntry&& for_each_entry)
{
    const auto max_score = find_max_positive_score(for_each_entry);
    if (!(max_score > kZeroScore)) {
        return;
    }

    const WeightNormalization normalization{ max_score, std::isinf(max_score) };

    WeightedAverageFunction::Score total_weight = kZeroScore;
    WeightedAverageFunction::Object weighted_sum = 0.0;
    for_each_entry([&](WeightedAverageFunction::Score score,
                       WeightedAverageFunction::Object object) {
        const auto weight = normalization.weight_for(score);
        if (weight > kZeroScore) {
            total_weight += weight;
            weighted_sum += weight * object;
        }
    });

    if (total_weight > kZeroScore) {
        weighted_average = std::isfinite(weighted_sum)
                               ? (weighted_sum / total_weight)
                               : compute_overflow_safe_weighted_average(
                                     normalization, total_weight, for_each_entry);
    }
}

}

WeightedAverageFunction::WeightedAverageFunction(Config config)
{
    if (!config.scoring_function) {
        throw std::invalid_argument(
            "WeightedAverageFunction requires a non-null \"scoring_function\".");
    }
    validate_memory_retention(config.memory_retention, kClassName, false);

    std::vector<ValuedObject> parsed_objects;
    parsed_objects.reserve(config.object_size);

    scoring_function_ = std::move(config.scoring_function);
    object_size_ = config.object_size;
    initial_value_ = config.initial_value;
    weighted_average_ = config.initial_value;
    memory_retention_ = config.memory_retention;
    valued_objects_.swap(parsed_objects);
    valued_object_counter_ = 0;
    generation_window_mode_ = false;
    active_generation_ = kInitialGeneration;
    windowed_buckets_.clear();
}

void WeightedAverageFunction::setup(const Configuration& config, const PrototypeManager& pm)
{
    const auto parsed_retention = parse_memory_retention(config, kClassName);
    const unsigned int parsed_object_size =
        Function<T>::parse_required_uint(config, "object_size", kClassName);
    const Object parsed_initial_value = Function<T>::parse_controlled_object(
        config.get_config("initial_value"), pm, kClassName, "\"initial_value\"").object;
    std::vector<ValuedObject> parsed_objects;
    parsed_objects.reserve(parsed_object_size);
    ScoredFunction<T>::setup(config, pm);

    object_size_ = parsed_object_size;
    memory_retention_ = parsed_retention;
    valued_objects_.swap(parsed_objects);

    valued_object_counter_ = 0;
    initial_value_ = parsed_initial_value;
    weighted_average_ = parsed_initial_value;

    generation_window_mode_ = false;
    active_generation_ = kInitialGeneration;
    windowed_buckets_.clear();
}

void WeightedAverageFunction::set_object_size(unsigned int object_size)
{
    std::vector<ValuedObject> next_objects;
    next_objects.reserve(object_size);
    object_size_ = object_size;
    valued_object_counter_ = 0;
    valued_objects_.swap(next_objects);
    windowed_buckets_.clear();
}

void WeightedAverageFunction::set_initial_value(Object initial_value)
{
    initial_value_ = initial_value;
    weighted_average_ = initial_value;
}

void WeightedAverageFunction::set_memory_retention(MemoryRetention retention)
{
    validate_memory_retention(retention, kClassName, generation_window_mode_);
    memory_retention_ = retention;
}

MemoryRetention WeightedAverageFunction::memory_retention() const noexcept
{
    return memory_retention_;
}

WeightedAverageFunction::Object WeightedAverageFunction::generate()
{
    return weighted_average_;
}

bool WeightedAverageFunction::record(const std::vector<std::any>&, const std::string&)
{
    return true;
}

bool WeightedAverageFunction::record(const std::vector<std::any>& params,
                                     std::shared_ptr<const Individual> parent,
                                     std::shared_ptr<const Individual> offspring,
                                     const std::string&)
{
    if (object_size_ == 0) {
        return true;
    }
    if (!scoring_function_) {
        throw std::logic_error(
            "WeightedAverageFunction is missing \"scoring_function\".");
    }

    ValuedObject entry;
    entry.object_ = CO::create(std::any_cast<Object>(params.front()));
    entry.score_ = scoring_function_->calculate_score(parent, offspring);

    if (generation_window_mode_) {
        active_generation_bucket().push_back(entry);
        return true;
    }

    append_to_ring_buffer(entry);
    return true;
}

void WeightedAverageFunction::set_generation_window_mode(bool enabled)
{
    validate_generation_window_mode(enabled, memory_retention_, kClassName);
    generation_window_mode_ = enabled;
    reset_generation_window();
}

void WeightedAverageFunction::reset_generation_window()
{
    active_generation_ = kInitialGeneration;
    windowed_buckets_.clear();
}

void WeightedAverageFunction::set_active_generation(int generation)
{
    active_generation_ = generation;
}

void WeightedAverageFunction::evict_before_generation(int min_generation)
{
    if (!generation_window_mode_) {
        return;
    }
    windowed_buckets_.erase(
        std::remove_if(windowed_buckets_.begin(),
                       windowed_buckets_.end(),
                       [min_generation](const GenerationBucket& bucket) {
                           return bucket.generation < min_generation;
                       }),
        windowed_buckets_.end());
}

void WeightedAverageFunction::consolidate()
{
    if (generation_window_mode_) {
        update_weighted_average_from_entries(
            weighted_average_,
            [this](auto&& callback) {
                for (const auto& bucket : windowed_buckets_) {
                    for (const auto& entry : bucket.entries) {
                        callback(entry.score_, entry.object_.object);
                    }
                }
            });
        return;
    }

    update_weighted_average_from_entries(
        weighted_average_,
        [this](auto&& callback) {
            for (const auto& entry : valued_objects_) {
                callback(entry.score_, entry.object_.object);
            }
        });

    clear_buffered_entries_if_needed();
}

unsigned int WeightedAverageFunction::number_of_parameters() const
{
    return 1;
}

void WeightedAverageFunction::append_to_ring_buffer(const ValuedObject& entry)
{
    if (valued_objects_.size() < object_size_) {
        valued_objects_.push_back(entry);
    }
    else {
        valued_objects_[valued_object_counter_] = entry;
    }
    valued_object_counter_ = (valued_object_counter_ + 1) % object_size_;
}

void WeightedAverageFunction::clear_buffered_entries_if_needed()
{
    if (memory_retention_ == MemoryRetention::Reset) {
        valued_objects_.clear();
        valued_object_counter_ = 0;
    }
}

std::vector<WeightedAverageFunction::ValuedObject>&
WeightedAverageFunction::active_generation_bucket()
{
    if (!windowed_buckets_.empty() &&
        windowed_buckets_.back().generation == active_generation_) {
        return windowed_buckets_.back().entries;
    }
    auto bucket_it = std::find_if(windowed_buckets_.begin(),
                                  windowed_buckets_.end(),
                                  [this](const GenerationBucket& bucket) {
                                      return bucket.generation == active_generation_;
                                  });
    if (bucket_it == windowed_buckets_.end()) {
        windowed_buckets_.push_back(GenerationBucket{ active_generation_, {} });
        return windowed_buckets_.back().entries;
    }
    return bucket_it->entries;
}

}
