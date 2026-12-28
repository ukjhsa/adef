#ifndef ROULETTE_WHEEL_SELECTION_FUNCTION_H
#define ROULETTE_WHEEL_SELECTION_FUNCTION_H

#include <memory>
#include <vector>
#include <string>
#include <random>
#include <list>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <any>
#include <algorithm>
#include <utility>
#include "ScoredFunction.h"
#include "MemoryRetention.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Random.h"
#include "Individual.h"

namespace adef {

/**
@brief Selects among candidate objects by roulette-wheel probabilities derived from scored trials.

JSON keys:
- `"scoring_function"` (required): ScoringFunction object.
- `"score_size"` (required): unsigned int per-candidate score buffer capacity.
- `"object"` (required): non-empty array of scalar values or Prototype objects matching @c Object.
- `"probability_floor"` (optional): finite non-negative double added prior to normalization (default 0.0).
- `"memory_retention"` (optional): `"reset"` (default) or `"rolling"`.
*/
template<typename T>
class RouletteWheelSelectionFunction : public ScoredFunction<T>
{
public:

    using Object = typename ScoredFunction<T>::Object;
    using Score = typename ScoredFunction<T>::Score;

    struct Config
    {
        std::shared_ptr<ScoringFunction> scoring_function;
        unsigned int score_size = 0;
        std::vector<Object> objects;
        Score probability_floor = Score{0};
        MemoryRetention memory_retention = MemoryRetention::Reset;
    };

    RouletteWheelSelectionFunction() :
        score_size_(0),
        probability_floor_(kZeroScore),
        memory_retention_(MemoryRetention::Reset),
        generation_window_mode_(false),
        active_generation_(kInitialGeneration)
    {
    }

    /**
    @brief Constructs directly from @p config; @c std::shared_ptr<Prototype> candidate objects are cloned.
    @exception std::invalid_argument if scoring_function is null, objects is empty or contains null/uncloneable elements,
               probability_floor is negative/non-finite, or memory_retention is invalid.
    */
    explicit RouletteWheelSelectionFunction(Config config) :
        score_size_(0),
        probability_floor_(kZeroScore),
        memory_retention_(MemoryRetention::Reset),
        generation_window_mode_(false),
        active_generation_(kInitialGeneration)
    {
        if (!config.scoring_function) {
            throw std::invalid_argument(
                "RouletteWheelSelectionFunction requires a non-null \"scoring_function\".");
        }
        validate_probability_floor(config.probability_floor);
        validate_memory_retention(config.memory_retention, kClassName, false);
        auto parsed_objects = make_valued_objects(config.objects);

        scoring_function_ = std::move(config.scoring_function);
        score_size_ = config.score_size;
        probability_floor_ = config.probability_floor;
        memory_retention_ = config.memory_retention;
        valued_objects_ = std::move(parsed_objects);
        generation_window_mode_ = false;
        active_generation_ = kInitialGeneration;
    }

    RouletteWheelSelectionFunction(const RouletteWheelSelectionFunction& rhs) :
        ScoredFunction<T>(rhs),
        score_size_(rhs.score_size_),
        probability_floor_(rhs.probability_floor_),
        memory_retention_(rhs.memory_retention_),
        generation_window_mode_(rhs.generation_window_mode_),
        active_generation_(rhs.active_generation_),
        valued_objects_(rhs.valued_objects_)
    {
    }

    std::shared_ptr<RouletteWheelSelectionFunction> clone() const
    {
        return std::dynamic_pointer_cast<RouletteWheelSelectionFunction>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        const auto parsed_retention = parse_memory_retention(config, kClassName);
        const unsigned int parsed_score_size =
            Function<T>::parse_required_uint(config, "score_size", kClassName);
        const Score parsed_floor = parse_probability_floor(config);
        auto parsed_objects = parse_valued_objects(config, pm);

        ScoredFunction<T>::setup(config, pm);

        score_size_ = parsed_score_size;
        probability_floor_ = parsed_floor;
        memory_retention_ = parsed_retention;
        valued_objects_ = std::move(parsed_objects);
        generation_window_mode_ = false;
        active_generation_ = kInitialGeneration;
    }

    /// Updates per-candidate score buffer capacity and resets all recorded scores.
    void set_score_size(unsigned int score_size)
    {
        score_size_ = score_size;
        for (auto& candidate : valued_objects_) {
            candidate.scores_.clear();
            candidate.windowed_scores_.clear();
            candidate.score_ = kZeroScore;
        }
    }

    unsigned int score_size() const noexcept
    {
        return score_size_;
    }

    /**
    @brief Atomically replaces candidate objects (strong exception guarantee); @c std::shared_ptr<Prototype> elements are cloned.
    @exception std::invalid_argument if @p objects is empty or contains null/uncloneable elements.
    */
    void set_objects(std::vector<Object> objects)
    {
        auto parsed_objects = make_valued_objects(objects);
        valued_objects_ = std::move(parsed_objects);
    }

    std::vector<Object> objects() const
    {
        std::vector<Object> candidates;
        candidates.reserve(valued_objects_.size());
        for (const auto& candidate : valued_objects_) {
            candidates.push_back(candidate.object_.object);
        }
        return candidates;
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

    /**
    @brief Sets the additive probability floor applied prior to normalization.
    @exception std::invalid_argument if @p floor is negative or non-finite.
    */
    void set_probability_floor(Score floor)
    {
        validate_probability_floor(floor);
        probability_floor_ = floor;
    }

    Score probability_floor() const noexcept
    {
        return probability_floor_;
    }

    void init(std::shared_ptr<Repository> repos) override
    {
        ScoredFunction<T>::init(repos);
        for_each_controlled_candidate([&repos](const auto& controlled) {
            controlled->init(repos);
        });
    }

    /// @exception std::logic_error if no candidate objects are configured.
    Object generate() override
    {
        if (valued_objects_.empty()) {
            throw std::logic_error("RouletteWheelSelectionFunction has no objects.");
        }

        const Score max_score = max_candidate_score();
        const Score scale =
            (probability_floor_ > max_score) ? probability_floor_ : max_score;
        if (!(scale > kZeroScore)) {
            return select_uniformly_when_no_positive_weights();
        }

        const WeightNormalization normalization{
            scale,
            probability_floor_,
            std::isinf(max_score)
        };
        return select_by_cumulative_probability(normalization);
    }

    bool record(const std::vector<std::any>&,
                const std::string& = "") override
    {
        return true;
    }

    /// @exception std::logic_error if @p params.front() is not a known candidate or scoring_function is unset.
    bool record(const std::vector<std::any>& params,
                std::shared_ptr<const Individual> parent,
                std::shared_ptr<const Individual> offspring,
                const std::string& = "") override
    {
        const auto recorded_object = std::any_cast<Object>(params.front());
        auto& candidate = find_candidate_or_throw(recorded_object);

        if (score_size_ == 0) {
            return true;
        }
        if (!scoring_function_) {
            throw std::logic_error(
                "RouletteWheelSelectionFunction is missing \"scoring_function\".");
        }

        const Score trial_score = scoring_function_->calculate_score(parent, offspring);
        if (generation_window_mode_) {
            active_generation_bucket(candidate).push_back(trial_score);
            return true;
        }
        append_bounded_score(candidate, trial_score);
        return true;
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
        for (auto& candidate : valued_objects_) {
            candidate.windowed_scores_.clear();
        }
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
        for (auto& candidate : valued_objects_) {
            candidate.windowed_scores_.erase(
                std::remove_if(candidate.windowed_scores_.begin(),
                               candidate.windowed_scores_.end(),
                               [min_generation](const GenerationScoreBucket& bucket) {
                                   return bucket.generation < min_generation;
                               }),
                candidate.windowed_scores_.end());
        }
    }

    void consolidate() override
    {
        if (generation_window_mode_) {
            rebuild_scores_from_windowed_memory();
            return;
        }
        rebuild_scores_from_memory();
    }

    void for_each_controlled_function(
        const std::function<void(BaseFunction::BaseFunctionPtr)>& func) const override
    {
        BaseFunction::for_each_controlled_function(func);
        for_each_controlled_candidate(func);
    }

    unsigned int number_of_parameters() const override
    {
        return 1;
    }

private:

    static constexpr const char* kClassName = "RouletteWheelSelectionFunction";
    static constexpr int kInitialGeneration = 1;
    static constexpr Score kZeroScore = Score{0};
    static constexpr Score kUnitWeight = Score{1};

    using CO = ControlledObject<Object>;

    struct GenerationScoreBucket {
        int generation = 0;
        std::vector<Score> scores;
    };

    struct ValuedObject {
        std::list<Score> scores_;
        std::vector<GenerationScoreBucket> windowed_scores_;
        Score score_ = kZeroScore;
        CO object_;
    };

    struct WeightNormalization {
        Score scale = kZeroScore;
        Score probability_floor = kZeroScore;
        bool has_infinite_score = false;

        Score weight_for(Score score) const noexcept
        {
            if (has_infinite_score) {
                return (std::isinf(score) && score > kZeroScore)
                           ? kUnitWeight
                           : kZeroScore;
            }
            const Score positive_score = (score > kZeroScore) ? score : kZeroScore;
            return (positive_score / scale) + (probability_floor / scale);
        }
    };

    unsigned int score_size_;
    Score probability_floor_;
    MemoryRetention memory_retention_;
    bool generation_window_mode_;
    int active_generation_;
    std::vector<ValuedObject> valued_objects_;

    using ScoredFunction<T>::scoring_function_;

    static void validate_probability_floor(Score floor)
    {
        if (!std::isfinite(floor) || floor < kZeroScore) {
            throw std::invalid_argument(
                "Invalid RouletteWheelSelectionFunction \"probability_floor\": "
                "must be a finite non-negative number.");
        }
    }

    static Score parse_probability_floor(const Configuration& config)
    {
        auto floor_config = config.get_config("probability_floor");
        if (floor_config.is_null()) {
            return kZeroScore;
        }
        if (floor_config.is_number()) {
            const Score parsed_floor = floor_config.get_double_value();
            validate_probability_floor(parsed_floor);
            return parsed_floor;
        }
        throw std::invalid_argument(
            "Invalid RouletteWheelSelectionFunction \"probability_floor\": "
            "expected a finite non-negative number.");
    }

    static std::vector<ValuedObject> parse_valued_objects(
        const Configuration& config,
        const PrototypeManager& pm)
    {
        auto object_config = config.get_config("object");
        const auto candidate_count =
            object_config.is_array() ? object_config.get_array_size() : 0u;
        if (candidate_count == 0) {
            throw std::invalid_argument(
                "RouletteWheelSelectionFunction requires a non-empty \"object\" array.");
        }

        std::vector<ValuedObject> parsed_objects;
        parsed_objects.reserve(candidate_count);
        for (unsigned int index = 0; index < candidate_count; ++index) {
            ValuedObject candidate;
            candidate.object_ = Function<T>::parse_controlled_object(
                object_config.get_config(index),
                pm,
                kClassName,
                "\"object\" element");
            parsed_objects.push_back(std::move(candidate));
        }
        return parsed_objects;
    }

    static std::vector<ValuedObject> make_valued_objects(const std::vector<Object>& objects)
    {
        if (objects.empty()) {
            throw std::invalid_argument(
                "RouletteWheelSelectionFunction requires a non-empty \"object\" list.");
        }
        std::vector<ValuedObject> parsed_objects;
        parsed_objects.reserve(objects.size());
        for (const auto& candidate_object : objects) {
            if constexpr (is_shared_ptr<Object>::value) {
                if (!candidate_object) {
                    throw std::invalid_argument(
                        "RouletteWheelSelectionFunction does not allow null \"object\" elements.");
                }
            }
            ValuedObject candidate;
            candidate.object_ = CO::create(candidate_object);
            if constexpr (is_shared_ptr<Object>::value) {
                if (!candidate.object_.object) {
                    throw std::invalid_argument(
                        "RouletteWheelSelectionFunction failed to clone \"object\" element.");
                }
            }
            parsed_objects.push_back(std::move(candidate));
        }
        return parsed_objects;
    }

    template<typename Action>
    void for_each_controlled_candidate(Action&& action) const
    {
        if constexpr (is_shared_ptr<Object>::value) {
            if constexpr (std::is_convertible_v<typename Object::element_type*, BaseFunction*>) {
                for (const auto& candidate : valued_objects_) {
                    if (candidate.object_.object) {
                        action(candidate.object_.object);
                    }
                }
            }
        }
    }

    Score max_candidate_score() const noexcept
    {
        Score max_score = kZeroScore;
        for (const auto& candidate : valued_objects_) {
            if (candidate.score_ > max_score) {
                max_score = candidate.score_;
            }
        }
        return max_score;
    }

    Object select_uniformly_when_no_positive_weights()
    {
        const auto selected_index = BaseFunction::random_->uniform_index(valued_objects_.size());
        return valued_objects_.at(selected_index).object_.object;
    }

    Object select_by_cumulative_probability(const WeightNormalization& normalization)
    {
        Score total_weight = kZeroScore;
        std::size_t fallback_positive_index = 0;
        for (std::size_t index = 0; index < valued_objects_.size(); ++index) {
            const Score weight = normalization.weight_for(valued_objects_[index].score_);
            if (weight > kZeroScore) {
                total_weight += weight;
                fallback_positive_index = index;
            }
        }

        std::uniform_real_distribution<Score> distribution(kZeroScore, total_weight);
        const Score spin_threshold = BaseFunction::random_->generate(distribution);

        Score cumulative_weight = kZeroScore;
        for (std::size_t index = 0; index < valued_objects_.size(); ++index) {
            const Score weight = normalization.weight_for(valued_objects_[index].score_);
            if (weight <= kZeroScore) {
                continue;
            }
            cumulative_weight += weight;
            if (spin_threshold < cumulative_weight) {
                return valued_objects_[index].object_.object;
            }
        }

        return valued_objects_.at(fallback_positive_index).object_.object;
    }

    ValuedObject& find_candidate_or_throw(const Object& target_object)
    {
        auto candidate_it = std::find_if(valued_objects_.begin(),
                                         valued_objects_.end(),
                                         [&target_object](const ValuedObject& candidate) {
                                             return candidate.object_.object == target_object;
                                         });
        if (candidate_it == valued_objects_.end()) {
            throw std::logic_error("RouletteWheelSelectionFunction accept wrong record parameter.");
        }
        return *candidate_it;
    }

    void append_bounded_score(ValuedObject& candidate, Score trial_score)
    {
        candidate.scores_.push_back(trial_score);
        if (candidate.scores_.size() > score_size_) {
            candidate.scores_.pop_front();
        }
    }

    std::vector<Score>& active_generation_bucket(ValuedObject& valued_object)
    {
        auto& buckets = valued_object.windowed_scores_;
        if (!buckets.empty() && buckets.back().generation == active_generation_) {
            return buckets.back().scores;
        }
        auto bucket_it = std::find_if(buckets.begin(),
                                      buckets.end(),
                                      [this](const GenerationScoreBucket& bucket) {
                                          return bucket.generation == active_generation_;
                                      });
        if (bucket_it == buckets.end()) {
            buckets.push_back(GenerationScoreBucket{ active_generation_, {} });
            return buckets.back().scores;
        }
        return bucket_it->scores;
    }

    void rebuild_scores_from_windowed_memory()
    {
        for (auto& candidate : valued_objects_) {
            Score score_sum = kZeroScore;
            std::size_t sample_count = 0;
            for (const auto& bucket : candidate.windowed_scores_) {
                for (const auto& trial_score : bucket.scores) {
                    score_sum += trial_score;
                }
                sample_count += bucket.scores.size();
            }
            candidate.score_ =
                (sample_count > 0) ? (score_sum / static_cast<Score>(sample_count)) : kZeroScore;
        }
    }

    void clear_score_memory_if_needed(ValuedObject& candidate)
    {
        if (memory_retention_ == MemoryRetention::Reset) {
            candidate.scores_.clear();
        }
    }

    void rebuild_scores_from_memory()
    {
        for (auto& candidate : valued_objects_) {
            candidate.score_ = kZeroScore;
            for (const auto& trial_score : candidate.scores_) {
                candidate.score_ += trial_score;
            }
            if (!candidate.scores_.empty()) {
                candidate.score_ /= static_cast<Score>(candidate.scores_.size());
            }
            clear_score_memory_if_needed(candidate);
        }
    }

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<RouletteWheelSelectionFunction>(*this);
    }
};

using IntegerRouletteWheelSelectionFunction = RouletteWheelSelectionFunction<int>;
using RealRouletteWheelSelectionFunction = RouletteWheelSelectionFunction<double>;
using IntegerControlRouletteWheelSelectionFunction = RouletteWheelSelectionFunction<std::shared_ptr<IntegerFunction>>;
using RealControlRouletteWheelSelectionFunction = RouletteWheelSelectionFunction<std::shared_ptr<RealFunction>>;

}

#endif
