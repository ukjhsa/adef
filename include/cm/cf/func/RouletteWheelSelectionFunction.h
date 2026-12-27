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
@brief RouletteWheelSelectionFunction generates the object according to
the method of roulette wheel selection.

RouletteWheelSelectionFunction has the following feature:
- generate(): select the object according to
              the method of roulette wheel selection.
- record(): record trial scores.
- prepare(): do nothing.
- consolidate(): update candidate scores after a completed generation/period.

ADEF supports many kinds of RouletteWheelSelectionFunction:
- ::IntegerRouletteWheelSelectionFunction.
- ::RealRouletteWheelSelectionFunction.
- ::IntegerControlRouletteWheelSelectionFunction.
- ::RealControlRouletteWheelSelectionFunction.

@par The configuration
RouletteWheelSelectionFunction has extra configurations:
- member
    - name: "score_size"
    - value: <tt>unsigned int</tt>
- member (optional)
    - name: "probability_floor"
    - value: non-negative finite @c double (default: @c 0.0)
- member (optional)
    - name: "memory_retention"
    - value: <tt>"reset"</tt> (default when omitted or @c null) or <tt>"rolling"</tt>
- member:
    - name: "object"
    - value: non-empty array configurations
        - value: number configurations or object configurations
                 depends on RouletteWheelSelectionFunction::Object.
.
See setup() for the details.
*/
template<typename T>
class RouletteWheelSelectionFunction : public ScoredFunction<T>
{
public:

/// @copydoc ScoredFunction::Object
    using Object = typename ScoredFunction<T>::Object;

/// @copydoc ScoredFunction::Score
    using Score = typename ScoredFunction<T>::Score;

/**
@brief Aggregate configuration for direct C++ construction of RouletteWheelSelectionFunction.
*/
    struct Config
    {
        std::shared_ptr<ScoringFunction> scoring_function;
        unsigned int score_size = 0;
        std::vector<Object> objects;
        Score probability_floor = Score{0};
        MemoryRetention memory_retention = MemoryRetention::Reset;
    };

/**
@brief The default constructor.

The default value of the maximum of score size is 0, probability floor is 0.0,
and memory retention is MemoryRetention::Reset.
*/
    RouletteWheelSelectionFunction() :
        score_size_(0),
        probability_floor_(Score{0}),
        memory_retention_(MemoryRetention::Reset),
        generation_window_mode_(false),
        active_generation_(1)
    {
    }
/**
@brief Construct a RouletteWheelSelectionFunction directly from a Config aggregate.
@param config Configuration specifying non-null scoring_function, per-candidate
       score capacity, non-empty objects list (cloned via ControlledObject::create()
       for @c std::shared_ptr<Prototype> types), finite non-negative probability_floor,
       and memory_retention policy.
@exception std::invalid_argument if any configuration invariant is violated.
*/
    explicit RouletteWheelSelectionFunction(Config config) :
        score_size_(0),
        probability_floor_(Score{0}),
        memory_retention_(MemoryRetention::Reset),
        generation_window_mode_(false),
        active_generation_(1)
    {
        if (!config.scoring_function) {
            throw std::invalid_argument(
                "RouletteWheelSelectionFunction requires a non-null \"scoring_function\".");
        }
        validate_probability_floor(config.probability_floor);
        validate_memory_retention(
            config.memory_retention, "RouletteWheelSelectionFunction", false);
        auto parsed_objects = make_valued_objects(config.objects);

        scoring_function_ = std::move(config.scoring_function);
        score_size_ = config.score_size;
        probability_floor_ = config.probability_floor;
        memory_retention_ = config.memory_retention;
        valued_objects_ = std::move(parsed_objects);
        generation_window_mode_ = false;
        active_generation_ = 1;
    }
/**
@brief The copy constructor.
*/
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

/**
@brief Clone the current class.
@sa clone_impl()
*/
    std::shared_ptr<RouletteWheelSelectionFunction> clone() const
    {
        return std::dynamic_pointer_cast<RouletteWheelSelectionFunction>(clone_impl());
    }
/**
@brief Set up the internal states.

If @em SomeThing is the ::RealRouletteWheelSelectionFunction and
has the following configuration:
- scoring_function: SuccessScoringFunction
- score_size: 50
- memory_retention: "reset" (optional; defaults to "reset"; also supports "rolling")
- object: 0.3, 0.5
.
its configuration should be
- JSON configuration
@code
"SomeThing" : {
    "classname" : "RealRouletteWheelSelectionFunction",
    "scoring_function" : {
        "classname" : "SuccessScoringFunction"
    },
    "score_size" : 50,
    "memory_retention" : "reset",
    "object" : [
        0.3,
        0.5
    ]
}
@endcode
.
If @em SomeThing is the ::RealControlRouletteWheelSelectionFunction and
has the following configuration:
- scoring_function: SuccessScoringFunction
- score_size: 50
- object: ::RealConstantFunction of value 0.5,
          ::RealConstantFunction of value 1.0
.
its configuration should be
- JSON configuration
@code
"SomeThing" : {
    "classname" : "RealControlRouletteWheelSelectionFunction",
    "scoring_function" : {
        "classname" : "SuccessScoringFunction"
    },
    "score_size" : 50,
    "object" : [
        {
            "classname" : "RealConstantFunction",
            "value" : 0.5
        },
        {
            "classname" : "RealConstantFunction",
            "value" : 1.0
        }
    ]
}
@endcode
.
*/
    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        const auto parsed_retention =
            parse_memory_retention(config, "RouletteWheelSelectionFunction");
        const unsigned int parsed_score_size = Function<T>::parse_required_uint(
            config, "score_size", "RouletteWheelSelectionFunction");

        Score parsed_floor = Score{0};
        auto floor_config = config.get_config("probability_floor");
        if (floor_config.is_null()) {
            parsed_floor = Score{0};
        }
        else if (floor_config.is_number()) {
            parsed_floor = floor_config.get_double_value();
            validate_probability_floor(parsed_floor);
        }
        else {
            throw std::invalid_argument(
                "Invalid RouletteWheelSelectionFunction \"probability_floor\": "
                "expected a finite non-negative number.");
        }

        auto object_config = config.get_config("object");
        auto object_size = object_config.is_array() ? object_config.get_array_size() : 0u;
        if (object_size == 0) {
            throw std::invalid_argument(
                "RouletteWheelSelectionFunction requires a non-empty \"object\" array.");
        }

        std::vector<ValuedObject> parsed_objects;
        parsed_objects.reserve(object_size);
        for (decltype(object_size) idx = 0; idx < object_size; ++idx) {
            ValuedObject v;
            v.score_counter_ = 0;
            v.score_ = 0;
            v.object_ = Function<T>::parse_controlled_object(
                object_config.get_config(idx),
                pm,
                "RouletteWheelSelectionFunction",
                "\"object\" element");
            parsed_objects.push_back(std::move(v));
        }

        ScoredFunction<T>::setup(config, pm);

        score_size_ = parsed_score_size;
        probability_floor_ = parsed_floor;
        memory_retention_ = parsed_retention;
        valued_objects_ = std::move(parsed_objects);
        generation_window_mode_ = false;
        active_generation_ = 1;
    }

/**
@brief Configure the per-candidate score buffer capacity and reset recorded scores.
*/
    void set_score_size(unsigned int score_size)
    {
        score_size_ = score_size;
        for (auto& valued_object : valued_objects_) {
            valued_object.score_counter_ = 0;
            valued_object.scores_.clear();
            valued_object.windowed_scores_.clear();
            valued_object.score_ = 0;
        }
    }
/**
@brief Return the configured per-candidate score buffer capacity.
*/
    unsigned int score_size() const noexcept
    {
        return score_size_;
    }
/**
@brief Atomically replace the candidate objects list.
@param objects Non-empty vector of candidates. For @c std::shared_ptr<Prototype>
       types, every element must be non-null and is cloned via ControlledObject::create().
@exception std::invalid_argument if @p objects is empty or contains a null/uncloneable
           @c std::shared_ptr element (preserving prior state).
*/
    void set_objects(std::vector<Object> objects)
    {
        auto parsed_objects = make_valued_objects(objects);
        valued_objects_ = std::move(parsed_objects);
    }
/**
@brief Return the configured candidate objects in slot order.
*/
    std::vector<Object> objects() const
    {
        std::vector<Object> result;
        result.reserve(valued_objects_.size());
        for (const auto& valued_object : valued_objects_) {
            result.push_back(valued_object.object_.object);
        }
        return result;
    }

/**
@brief Set the post-consolidation sample memory retention policy.
@exception std::invalid_argument if @a retention is invalid or conflicts with active generation-window mode.
*/
    void set_memory_retention(MemoryRetention retention)
    {
        validate_memory_retention(
            retention, "RouletteWheelSelectionFunction", generation_window_mode_);
        memory_retention_ = retention;
    }

    MemoryRetention memory_retention() const noexcept override
    {
        return memory_retention_;
    }

/**
@brief Set the additive probability floor (@f$\varepsilon \ge 0@f$) applied prior to normalization.
@exception std::invalid_argument if @a floor is negative or non-finite.
*/
    void set_probability_floor(Score floor)
    {
        validate_probability_floor(floor);
        probability_floor_ = floor;
    }

/**
@brief Return the configured additive probability floor (@f$\varepsilon@f$).
*/
    Score probability_floor() const noexcept
    {
        return probability_floor_;
    }

    void init(std::shared_ptr<Repository> repos) override
    {
        ScoredFunction<T>::init(repos);
        if constexpr (is_shared_ptr<Object>::value) {
            if constexpr (std::is_convertible_v<typename Object::element_type*, BaseFunction*>) {
                for (auto& valued_object : valued_objects_) {
                    if (valued_object.object_.object) {
                        valued_object.object_.object->init(repos);
                    }
                }
            }
        }
    }

    Object generate() override
    {
        if (valued_objects_.empty()) {
            throw std::logic_error("RouletteWheelSelectionFunction has no objects.");
        }

        Score max_raw_score = 0;
        for (const auto& valued_object : valued_objects_) {
            if (valued_object.score_ > max_raw_score) {
                max_raw_score = valued_object.score_;
            }
        }

        const Score scale = (probability_floor_ > max_raw_score)
                                ? probability_floor_
                                : max_raw_score;

        // If all scores are non-positive and no probability floor is configured,
        // select uniformly at random.
        if (!(scale > Score{0})) {
            auto index = BaseFunction::random_->uniform_index(valued_objects_.size());
            return valued_objects_.at(index).object_.object;
        }

        const bool has_infinite_score = std::isinf(max_raw_score);
        const Score floor = probability_floor_;
        auto normalized_weight = [scale, has_infinite_score, floor](Score score) -> Score {
            if (has_infinite_score) {
                return (std::isinf(score) && score > Score{0}) ? Score{1} : Score{0};
            }
            const Score raw_pos = (score > Score{0}) ? score : Score{0};
            return (raw_pos / scale) + (floor / scale);
        };

        Score sum_weight = 0;
        std::size_t last_positive_index = 0;
        for (std::size_t idx = 0; idx < valued_objects_.size(); ++idx) {
            const Score weight = normalized_weight(valued_objects_[idx].score_);
            if (weight > Score{0}) {
                sum_weight += weight;
                last_positive_index = idx;
            }
        }

        std::uniform_real_distribution<Score> uniform(Score{0}, sum_weight);
        const Score rnd = BaseFunction::random_->generate(uniform);

        Score cumulative_weight = 0;
        for (std::size_t idx = 0; idx < valued_objects_.size(); ++idx) {
            const Score weight = normalized_weight(valued_objects_[idx].score_);
            if (weight <= Score{0}) {
                continue;
            }
            cumulative_weight += weight;
            if (rnd < cumulative_weight) {
                return valued_objects_[idx].object_.object;
            }
        }

        // Fallback for floating-point rounding at the upper boundary.
        return valued_objects_.at(last_positive_index).object_.object;
    }

    bool record(const std::vector<std::any>& /*params*/,
                const std::string& /*name*/ = "") override
    {
        return true;
    }

    bool record(const std::vector<std::any>& params,
                std::shared_ptr<const Individual> parent,
                std::shared_ptr<const Individual> offspring,
                const std::string& /*name*/ = "") override
    {
        // only one param
        auto param = std::any_cast<Object>(params.front());
        auto result = std::find_if(valued_objects_.begin(),
                                   valued_objects_.end(),
                                   [&param](const ValuedObject& object) {
                                       return object.object_.object == param;
                                   });
        if (result == valued_objects_.end()) {
            throw std::logic_error("RouletteWheelSelectionFunction accept wrong record parameter.");
        }

        if (score_size_ == 0) {
            return true;
        }
        if (!scoring_function_) {
            throw std::logic_error(
                "RouletteWheelSelectionFunction is missing \"scoring_function\".");
        }

        if (generation_window_mode_) {
            const Score score = scoring_function_->calculate_score(parent, offspring);
            active_generation_bucket(*result).push_back(score);
            return true;
        }

        result->scores_.push_back(scoring_function_->calculate_score(parent, offspring));

        if (result->scores_.size() > score_size_) {
            result->scores_.pop_front();
        }
        return true;
    }

    void set_generation_window_mode(bool enabled) override
    {
        validate_generation_window_mode(
            enabled, memory_retention_, "RouletteWheelSelectionFunction");
        generation_window_mode_ = enabled;
        reset_generation_window();
    }

    void reset_generation_window() override
    {
        active_generation_ = 1;
        for (auto& valued_object : valued_objects_) {
            valued_object.windowed_scores_.clear();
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
        for (auto& valued_object : valued_objects_) {
            valued_object.windowed_scores_.erase(
                std::remove_if(valued_object.windowed_scores_.begin(),
                               valued_object.windowed_scores_.end(),
                               [min_generation](const GenerationScoreBucket& bucket) {
                                   return bucket.generation < min_generation;
                               }),
                valued_object.windowed_scores_.end());
        }
    }

    void consolidate() override
    {
        if (generation_window_mode_) {
            for (auto& valued_object : valued_objects_) {
                Score sum = Score{0};
                std::size_t count = 0;
                for (const auto& bucket : valued_object.windowed_scores_) {
                    for (const auto& score : bucket.scores) {
                        sum += score;
                    }
                    count += bucket.scores.size();
                }
                valued_object.score_ =
                    (count > 0) ? (sum / static_cast<Score>(count)) : Score{0};
            }
            return;
        }

        for (auto& valued_object : valued_objects_) {

            // update score from score_memory
            valued_object.score_ = 0;
            for (const auto& score : valued_object.scores_) {
                valued_object.score_ += score;
            }
            if (!valued_object.scores_.empty()) {
                valued_object.score_ /= static_cast<Score>(valued_object.scores_.size());
            }
            if (memory_retention_ == MemoryRetention::Reset) {
                // clear
                valued_object.scores_.clear();
            }
        }
    }

    void for_each_controlled_function(
        const std::function<void(BaseFunction::BaseFunctionPtr)>& func) const override
    {
        BaseFunction::for_each_controlled_function(func);
        if constexpr (is_shared_ptr<Object>::value) {
            if constexpr (std::is_convertible_v<typename Object::element_type*, BaseFunction*>) {
                for (const auto& valued_object : valued_objects_) {
                    if (valued_object.object_.object) {
                        func(valued_object.object_.object);
                    }
                }
            }
        }
    }

    unsigned int number_of_parameters() const override
    {
        return 1;
    }

private:

/// The size of score
    unsigned int score_size_;
/// Additive probability floor (epsilon >= 0) applied prior to normalization.
    Score probability_floor_;
/// Post-consolidation retention policy for non-generation-window score memory.
    MemoryRetention memory_retention_;
/// Whether generation-tagged sliding-window retention is active.
    bool generation_window_mode_;
/// Current 1-indexed generation stamped onto recorded scores in sliding-window mode.
    int active_generation_;

/// The type of the encapsulated object.
    using CO = ControlledObject<Object>;
/// Generation-tagged score bucket for sliding-window mode.
    struct GenerationScoreBucket {
        int generation = 0;
        std::vector<Score> scores;
    };
/**
@brief ValuedObject contains informations of the object including
its score, and scores.
*/
    struct ValuedObject {

/// The counter of the score.
        unsigned int score_counter_;
/// The list of scores of the object (non-generation-window reset or rolling mode).
        std::list<Score> scores_;
/// Generation-tagged score buckets (sliding-window mode).
        std::vector<GenerationScoreBucket> windowed_scores_;
/// The score of the object.
        Score score_;
/// The object.
        CO object_;
    };
/// The list of valued objects.
    std::vector<ValuedObject> valued_objects_;

/// @copydoc ScoredFunction::scoring_function_
    using ScoredFunction<T>::scoring_function_;

private:

    static void validate_probability_floor(Score floor)
    {
        if (!std::isfinite(floor) || floor < Score{0}) {
            throw std::invalid_argument(
                "Invalid RouletteWheelSelectionFunction \"probability_floor\": "
                "must be a finite non-negative number.");
        }
    }

    static std::vector<ValuedObject> make_valued_objects(const std::vector<Object>& objects)
    {
        if (objects.empty()) {
            throw std::invalid_argument(
                "RouletteWheelSelectionFunction requires a non-empty \"object\" list.");
        }
        std::vector<ValuedObject> parsed_objects;
        parsed_objects.reserve(objects.size());
        for (const auto& elem : objects) {
            if constexpr (is_shared_ptr<Object>::value) {
                if (!elem) {
                    throw std::invalid_argument(
                        "RouletteWheelSelectionFunction does not allow null \"object\" elements.");
                }
            }
            ValuedObject v;
            v.score_counter_ = 0;
            v.score_ = 0;
            v.object_ = CO::create(elem);
            if constexpr (is_shared_ptr<Object>::value) {
                if (!v.object_.object) {
                    throw std::invalid_argument(
                        "RouletteWheelSelectionFunction failed to clone \"object\" element.");
                }
            }
            parsed_objects.push_back(std::move(v));
        }
        return parsed_objects;
    }

    std::vector<Score>& active_generation_bucket(ValuedObject& valued_object)
    {
        auto& buckets = valued_object.windowed_scores_;
        if (!buckets.empty() && buckets.back().generation == active_generation_) {
            return buckets.back().scores;
        }
        auto it = std::find_if(buckets.begin(),
                               buckets.end(),
                               [this](const GenerationScoreBucket& bucket) {
                                   return bucket.generation == active_generation_;
                               });
        if (it == buckets.end()) {
            buckets.push_back(GenerationScoreBucket{ active_generation_, {} });
            return buckets.back().scores;
        }
        return it->scores;
    }

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<RouletteWheelSelectionFunction>(*this);
    }
};

/**
@brief IntegerRouletteWheelSelectionFunction is the
RouletteWheelSelectionFunction that controls the integer number.
*/
using IntegerRouletteWheelSelectionFunction = RouletteWheelSelectionFunction<int>;
/**
@brief RealRouletteWheelSelectionFunction is the
RouletteWheelSelectionFunction that controls the real number.
*/
using RealRouletteWheelSelectionFunction = RouletteWheelSelectionFunction<double>;
/**
@brief IntegerControlRouletteWheelSelectionFunction is the
RouletteWheelSelectionFunction that controls the ::IntegerFunction.
*/
using IntegerControlRouletteWheelSelectionFunction = RouletteWheelSelectionFunction<std::shared_ptr<IntegerFunction>>;
/**
@brief RealControlRouletteWheelSelectionFunction is the
RouletteWheelSelectionFunction that controls the ::RealFunction.
*/
using RealControlRouletteWheelSelectionFunction = RouletteWheelSelectionFunction<std::shared_ptr<RealFunction>>;

}

#endif // ROULETTE_WHEEL_SELECTION_FUNCTION_H
