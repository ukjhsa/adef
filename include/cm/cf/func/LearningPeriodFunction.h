#ifndef LEARNING_PERIOD_FUNCTION_H
#define LEARNING_PERIOD_FUNCTION_H

#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>
#include <string>
#include "Function.h"
#include "MemoryRetention.h"
#include "VariableFunction.h"
#include "Configuration.h"
#include "PrototypeManager.h"
#include "Individual.h"

namespace adef {

/// Consolidation schedule and memory-window mode for LearningPeriodFunction.
enum class LearningPeriodMode
{
    /// Consolidate once every LP completed generations (G = LP, 2*LP, ...) with per-block reset.
    FixedPeriod,
    /// Warm up for generations 1..(LP - 1), then consolidate every generation G >= LP over trailing [G - LP + 1, G].
    SlidingWindow
};

/**
@brief Gates consolidation of a wrapped `"object"` Function by completed generation count.

Child names: `"object"`, `"generation"` (auto-created IntegerVariableFunction).

JSON keys:
- `"object"` (required): Function<T> to wrap.
- `"learning_period"` (required): unsigned int generation period.
- `"mode"` (optional): `"fixed_period"` (default) or `"sliding_window"`;
  `"sliding_window"` cannot wrap an object using `"memory_retention": "rolling"`.
*/
template<typename T>
class LearningPeriodFunction : public Function<T>
{
public:

    using Object = typename Function<T>::Object;
    using FunctionPtr = typename Function<T>::FunctionPtr;

    /// Initializes with learning_period 0 and LearningPeriodMode::FixedPeriod.
    LearningPeriodFunction() :
        learning_period_(0),
        mode_(LearningPeriodMode::FixedPeriod),
        last_updated_generation_(std::nullopt)
    {
    }

    /**
    @brief Clones @p object as `"object"` and creates the internal `"generation"` counter.
    @exception std::invalid_argument if @p object is null, contains a nested
               LearningPeriodFunction in its consolidate() chain, uses
               MemoryRetention::Rolling under LearningPeriodMode::SlidingWindow,
               or if @p mode is invalid.
    */
    LearningPeriodFunction(FunctionPtr object,
                           unsigned int learning_period,
                           LearningPeriodMode mode = LearningPeriodMode::FixedPeriod) :
        learning_period_(0),
        mode_(LearningPeriodMode::FixedPeriod),
        last_updated_generation_(std::nullopt)
    {
        validate_mode(mode);
        auto cloned_object = prepare_object_child(object, learning_period, mode);
        auto generation = make_generation_child();

        Function<T>::add_function(std::move(cloned_object));
        BaseFunction::add_function(std::move(generation));

        learning_period_ = learning_period;
        mode_ = mode;
        last_updated_generation_.reset();
    }

    /// Deep-copies children and configuration while resetting per-run generation deduplication.
    LearningPeriodFunction(const LearningPeriodFunction& rhs) :
        Function<T>(rhs),
        learning_period_(rhs.learning_period_),
        mode_(rhs.mode_),
        last_updated_generation_(std::nullopt)
    {
    }

    std::shared_ptr<LearningPeriodFunction> clone() const
    {
        return std::dynamic_pointer_cast<LearningPeriodFunction>(clone_impl());
    }

    void setup(const Configuration& config, const PrototypeManager& pm) override
    {
        const auto parsed_mode = parse_mode(config);
        const unsigned int parsed_learning_period = Function<T>::parse_required_uint(
            config, kLearningPeriodKey, kClassName);

        auto object = Function<T>::parse_required_child(
            config, pm, kObjectKey, kClassName);
        validate_no_nested_learning_period(*object);
        validate_sliding_window_compatibility(*object, parsed_mode);
        object->set_generation_window_mode(
            should_enable_generation_window(parsed_mode, parsed_learning_period));

        auto generation = make_generation_child();

        BaseFunction::functions_.clear();
        Function<T>::add_function(object);
        BaseFunction::add_function(generation);

        mode_ = parsed_mode;
        learning_period_ = parsed_learning_period;
        last_updated_generation_.reset();
    }

    /**
    @brief Replaces the wrapped `"object"` child with a clone and ensures the `"generation"` child exists (strong exception guarantee).
    @exception std::invalid_argument if @p object is null, contains a nested
               LearningPeriodFunction, or uses MemoryRetention::Rolling under SlidingWindow.
    */
    void set_object(FunctionPtr object)
    {
        auto cloned_object = prepare_object_child(object, learning_period_, mode_);
        BaseFunction::replace_named_child(kObjectKey, std::move(cloned_object));
        ensure_generation_child();
        last_updated_generation_.reset();
    }

    /// Sets the learning period and synchronizes generation-window mode on `"object"`.
    void set_learning_period(unsigned int learning_period)
    {
        if (auto object = BaseFunction::get_function(kObjectKey)) {
            object->set_generation_window_mode(
                should_enable_generation_window(mode_, learning_period));
        }
        learning_period_ = learning_period;
        last_updated_generation_.reset();
    }

    /**
    @brief Sets the schedule mode and synchronizes generation-window mode on `"object"` (strong exception guarantee).
    @exception std::invalid_argument if @p mode is invalid or conflicts with MemoryRetention::Rolling on `"object"`.
    */
    void set_mode(LearningPeriodMode mode)
    {
        validate_mode(mode);
        if (auto object = BaseFunction::get_function(kObjectKey)) {
            validate_sliding_window_compatibility(*object, mode);
            object->set_generation_window_mode(
                should_enable_generation_window(mode, learning_period_));
        }
        mode_ = mode;
        last_updated_generation_.reset();
    }

    void init(std::shared_ptr<Repository> repos) override
    {
        Function<T>::init(repos);
        last_updated_generation_.reset();
    }

    /// @exception std::logic_error if `"object"` child is missing.
    Object generate() override
    {
        auto object = Function<T>::get_function(kObjectKey);
        if (!object) {
            throw std::logic_error(
                "LearningPeriodFunction is missing \"object\" Function.");
        }
        return object->generate();
    }

    void prepare() override
    {
        if (auto object = BaseFunction::get_function(kObjectKey)) {
            object->prepare();
        }
    }

    void consolidate() override
    {
        auto generation = std::dynamic_pointer_cast<Function<int>>(
            BaseFunction::get_function(kGenerationKey));
        if (!generation) {
            return;
        }
        generation->consolidate();
        const auto current_generation = generation->generate();

        auto object = BaseFunction::get_function(kObjectKey);
        if (!object) {
            return;
        }
        if (mode_ == LearningPeriodMode::FixedPeriod) {
            consolidate_fixed_epoch(*object, current_generation);
            return;
        }
        consolidate_sliding_window(*object, current_generation);
    }

    bool is_learning_period_function() const noexcept override
    {
        return true;
    }

    MemoryRetention memory_retention() const noexcept override
    {
        return MemoryRetention::Reset;
    }

    /// @exception std::invalid_argument if @p enabled is true.
    void set_generation_window_mode(bool enabled) override
    {
        if (enabled) {
            throw std::invalid_argument(
                "Invalid LearningPeriodFunction configuration: LearningPeriodFunction manages "
                "its own learning-period schedule and cannot be placed under generation-window mode.");
        }
    }

    void reset_generation_window() override
    {
    }

    void set_active_generation(int) override
    {
    }

    void evict_before_generation(int) override
    {
    }

    unsigned int number_of_parameters() const override
    {
        return 1;
    }

    LearningPeriodMode mode() const noexcept
    {
        return mode_;
    }

    unsigned int learning_period() const noexcept
    {
        return learning_period_;
    }

private:

    static constexpr const char* kClassName = "LearningPeriodFunction";
    static constexpr const char* kObjectKey = "object";
    static constexpr const char* kGenerationKey = "generation";
    static constexpr const char* kModeKey = "mode";
    static constexpr const char* kLearningPeriodKey = "learning_period";
    static constexpr const char* kFixedPeriodModeName = "fixed_period";
    static constexpr const char* kSlidingWindowModeName = "sliding_window";

    unsigned int learning_period_;
    LearningPeriodMode mode_;
    std::optional<int> last_updated_generation_;

    static LearningPeriodMode parse_mode(const Configuration& config)
    {
        auto mode_config = config.get_config(kModeKey);
        if (mode_config.is_null()) {
            return LearningPeriodMode::FixedPeriod;
        }
        if (mode_config.is_string()) {
            const std::string mode_name = mode_config.get_string_value();
            if (mode_name == kFixedPeriodModeName) {
                return LearningPeriodMode::FixedPeriod;
            }
            if (mode_name == kSlidingWindowModeName) {
                return LearningPeriodMode::SlidingWindow;
            }
            throw std::invalid_argument(
                "Invalid LearningPeriodFunction \"mode\": \"" + mode_name +
                "\". Expected \"fixed_period\" or \"sliding_window\".");
        }
        throw std::invalid_argument(
            "Invalid LearningPeriodFunction \"mode\": expected \"fixed_period\" or \"sliding_window\".");
    }

    static void validate_mode(LearningPeriodMode mode)
    {
        if (mode != LearningPeriodMode::FixedPeriod &&
            mode != LearningPeriodMode::SlidingWindow) {
            throw std::invalid_argument(
                "Invalid LearningPeriodFunction \"mode\": "
                "expected LearningPeriodMode::FixedPeriod or LearningPeriodMode::SlidingWindow.");
        }
    }

    static void validate_no_nested_learning_period(const BaseFunction& object)
    {
        if (object.contains_learning_period_in_consolidate_chain()) {
            throw std::invalid_argument(
                "Invalid LearningPeriodFunction configuration: nested LearningPeriodFunction "
                "sharing the same consolidate() chain is not supported.");
        }
    }

    static void validate_sliding_window_compatibility(const BaseFunction& object,
                                                      LearningPeriodMode mode)
    {
        if (mode == LearningPeriodMode::SlidingWindow &&
            object.memory_retention() == MemoryRetention::Rolling) {
            throw std::invalid_argument(
                "Invalid LearningPeriodFunction configuration: \"mode\": \"sliding_window\" "
                "uses generation-age windowing and cannot be combined with a wrapped object "
                "using \"memory_retention\": \"rolling\".");
        }
    }

    static bool should_enable_generation_window(LearningPeriodMode mode,
                                                unsigned int learning_period) noexcept
    {
        return mode == LearningPeriodMode::SlidingWindow && learning_period > 0;
    }

    static FunctionPtr prepare_object_child(const FunctionPtr& object,
                                            unsigned int learning_period,
                                            LearningPeriodMode mode)
    {
        auto cloned = Function<T>::clone_named_child(object, kObjectKey, kClassName);
        validate_no_nested_learning_period(*cloned);
        validate_sliding_window_compatibility(*cloned, mode);
        cloned->set_generation_window_mode(
            should_enable_generation_window(mode, learning_period));
        return cloned;
    }

    static std::shared_ptr<Function<int>> make_generation_child()
    {
        auto generation = std::make_shared<IntegerVariableFunction>();
        generation->set_function_name(kGenerationKey);
        return generation;
    }

    void ensure_generation_child()
    {
        if (!BaseFunction::get_function(kGenerationKey)) {
            BaseFunction::add_function(make_generation_child());
        }
    }

    bool is_unprocessed_generation(int current_generation) const noexcept
    {
        return !last_updated_generation_.has_value() ||
               *last_updated_generation_ != current_generation;
    }

    bool is_fixed_epoch_ready(int current_generation) const noexcept
    {
        return learning_period_ > 0 &&
               current_generation >= 1 &&
               static_cast<unsigned int>(current_generation) % learning_period_ == 0 &&
               is_unprocessed_generation(current_generation);
    }

    void consolidate_fixed_epoch(BaseFunction& object, int current_generation)
    {
        if (!is_fixed_epoch_ready(current_generation)) {
            return;
        }
        object.consolidate();
        last_updated_generation_ = current_generation;
    }

    bool is_sliding_window_ready(int current_generation) const noexcept
    {
        return static_cast<unsigned int>(current_generation) >= learning_period_ &&
               is_unprocessed_generation(current_generation);
    }

    void evict_expired_generations(BaseFunction& object, int current_generation) const
    {
        const int oldest_retained_generation = static_cast<int>(
            static_cast<unsigned int>(current_generation) - learning_period_ + 1u);
        object.evict_before_generation(oldest_retained_generation);
    }

    static void advance_active_generation(BaseFunction& object, int current_generation)
    {
        if (current_generation < std::numeric_limits<int>::max()) {
            object.set_active_generation(current_generation + 1);
        }
    }

    void consolidate_sliding_window(BaseFunction& object, int current_generation)
    {
        if (learning_period_ == 0 || current_generation < 1) {
            return;
        }
        if (is_sliding_window_ready(current_generation)) {
            evict_expired_generations(object, current_generation);
            object.consolidate();
            last_updated_generation_ = current_generation;
        }
        advance_active_generation(object, current_generation);
    }

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<LearningPeriodFunction>(*this);
    }
};

using IntegerLearningPeriodFunction = LearningPeriodFunction<int>;
using RealLearningPeriodFunction = LearningPeriodFunction<double>;
using IntegerControlLearningPeriodFunction = LearningPeriodFunction<std::shared_ptr<IntegerFunction>>;
using RealControlLearningPeriodFunction = LearningPeriodFunction<std::shared_ptr<RealFunction>>;

}

#endif
