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

template<typename ForEachEntry>
void update_weighted_average_from_entries(WeightedAverageFunction::Object& weighted_average,
                                          ForEachEntry&& for_each_entry)
{
    using Score = WeightedAverageFunction::Score;
    using Object = WeightedAverageFunction::Object;

    Score max_score = 0;
    for_each_entry([&max_score](Score score, Object /*object*/) {
        if (score > max_score) {
            max_score = score;
        }
    });

    if (!(max_score > Score{0})) {
        return;
    }

    const bool has_infinite_score = std::isinf(max_score);
    auto normalized_weight = [max_score, has_infinite_score](Score score) -> Score {
        if (has_infinite_score) {
            return (std::isinf(score) && score > Score{0}) ? Score{1} : Score{0};
        }
        return score > Score{0} ? score / max_score : Score{0};
    };

    Score sum_weight = 0;
    Object weighted_sum = 0;
    for_each_entry([&](Score score, Object object) {
        const Score weight = normalized_weight(score);
        if (weight > Score{0}) {
            sum_weight += weight;
            weighted_sum += weight * object;
        }
    });

    if (sum_weight > Score{0}) {
        if (std::isfinite(weighted_sum)) {
            weighted_average = weighted_sum / sum_weight;
        }
        else {
            Object safe_average = 0;
            for_each_entry([&](Score score, Object object) {
                const Score weight = normalized_weight(score);
                if (weight > Score{0}) {
                    safe_average += (weight / sum_weight) * object;
                }
            });
            weighted_average = safe_average;
        }
    }
}

} // namespace

WeightedAverageFunction::WeightedAverageFunction(Config config)
{
    if (!config.scoring_function) {
        throw std::invalid_argument(
            "WeightedAverageFunction requires a non-null \"scoring_function\".");
    }
    validate_memory_retention(config.memory_retention, "WeightedAverageFunction", false);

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
    active_generation_ = 1;
    windowed_buckets_.clear();
}

void WeightedAverageFunction::setup(const Configuration & config, const PrototypeManager & pm)
{
    const auto parsed_retention = parse_memory_retention(config, "WeightedAverageFunction");
    const unsigned int parsed_object_size =
        Function<T>::parse_required_uint(config, "object_size", "WeightedAverageFunction");
    const Object parsed_initial_value = Function<T>::parse_controlled_object(
        config.get_config("initial_value"), pm, "WeightedAverageFunction", "\"initial_value\"").object;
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
    active_generation_ = 1;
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
    validate_memory_retention(retention, "WeightedAverageFunction", generation_window_mode_);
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

bool WeightedAverageFunction::record(const std::vector<std::any>& /*params*/, const std::string& /*name*/)
{
    return true;
}

bool WeightedAverageFunction::record(const std::vector<std::any>& params, std::shared_ptr<const Individual> parent, std::shared_ptr<const Individual> offspring, const std::string& /*name*/)
{
    if (object_size_ == 0) {
        return true;
    }
    if (!scoring_function_) {
        throw std::logic_error(
            "WeightedAverageFunction is missing \"scoring_function\".");
    }

    ValuedObject entry;
    // only one param
    entry.object_ = CO::create(std::any_cast<Object>(params.front()));
    entry.score_ = scoring_function_->calculate_score(parent, offspring);

    if (generation_window_mode_) {
        active_generation_bucket().push_back(entry);
        return true;
    }

    if (valued_objects_.size() < object_size_) {
        valued_objects_.push_back(entry);
    }
    else {
        valued_objects_[valued_object_counter_] = entry;
    }

    valued_object_counter_ = (valued_object_counter_ + 1) % object_size_;
    return true;
}

void WeightedAverageFunction::set_generation_window_mode(bool enabled)
{
    validate_generation_window_mode(enabled, memory_retention_, "WeightedAverageFunction");
    generation_window_mode_ = enabled;
    reset_generation_window();
}

void WeightedAverageFunction::reset_generation_window()
{
    active_generation_ = 1;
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
                    for (const auto& valued_object : bucket.entries) {
                        callback(valued_object.score_, valued_object.object_.object);
                    }
                }
            });
        return;
    }

    update_weighted_average_from_entries(
        weighted_average_,
        [this](auto&& callback) {
            for (const auto& valued_object : valued_objects_) {
                callback(valued_object.score_, valued_object.object_.object);
            }
        });

    if (memory_retention_ == MemoryRetention::Reset) {
        valued_objects_.clear();
        valued_object_counter_ = 0;
    }
}

unsigned int WeightedAverageFunction::number_of_parameters() const
{
    return 1;
}

std::vector<WeightedAverageFunction::ValuedObject>&
WeightedAverageFunction::active_generation_bucket()
{
    if (!windowed_buckets_.empty() &&
        windowed_buckets_.back().generation == active_generation_) {
        return windowed_buckets_.back().entries;
    }
    auto it = std::find_if(windowed_buckets_.begin(),
                           windowed_buckets_.end(),
                           [this](const GenerationBucket& bucket) {
                               return bucket.generation == active_generation_;
                           });
    if (it == windowed_buckets_.end()) {
        windowed_buckets_.push_back(GenerationBucket{ active_generation_, {} });
        return windowed_buckets_.back().entries;
    }
    return it->entries;
}

}
