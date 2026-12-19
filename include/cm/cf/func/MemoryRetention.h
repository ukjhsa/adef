#ifndef MEMORY_RETENTION_H
#define MEMORY_RETENTION_H

#include <stdexcept>
#include <string>
#include "Configuration.h"

namespace adef {

/**
@brief Post-consolidation sample-memory retention policy for memory-backed Functions.

Supports JSON configuration via the optional `"memory_retention"` field on
MedianFunction, WeightedAverageFunction, and RouletteWheelSelectionFunction:
- omitted / `null` / `"reset"`: clears the recorded sample buffer after each
  `consolidate()` call (default; reset-on-consolidate / batch semantics).
- `"rolling"`: retains recorded samples across `consolidate()` calls as a
  fixed-capacity trailing sample-count window with strict FIFO eviction bounded
  by the function's configured capacity (`storage_size`, `object_size`, or
  per-candidate `score_size`).
*/
enum class MemoryRetention
{
/// Clear recorded sample memory after each consolidate() call (default).
    Reset,
/// Retain the trailing fixed-capacity sample window across consolidate() calls (FIFO).
    Rolling
};

/**
@brief Validate a MemoryRetention enumerator and its compatibility with generation-window mode.
@param retention Retention policy to validate.
@param class_name Owning function class name used in diagnostic messages.
@param generation_window_active Whether generation-tagged sliding-window mode is active.
@exception std::invalid_argument if @a retention is invalid or conflicts with active generation-window mode.
*/
inline void validate_memory_retention(MemoryRetention retention,
                                      const std::string& class_name,
                                      bool generation_window_active = false)
{
    if (retention != MemoryRetention::Reset &&
        retention != MemoryRetention::Rolling) {
        throw std::invalid_argument(
            "Invalid " + class_name + " \"memory_retention\" value: "
            "expected MemoryRetention::Reset or MemoryRetention::Rolling.");
    }
    if (generation_window_active && retention == MemoryRetention::Rolling) {
        throw std::invalid_argument(
            "Invalid " + class_name + " configuration: \"memory_retention\": \"rolling\" "
            "cannot be enabled while generation-window mode is active.");
    }
}

/**
@brief Validate toggling generation-window mode against the configured MemoryRetention policy.
@param enabled Target generation-window mode state.
@param retention Currently configured post-consolidation retention policy.
@param class_name Owning function class name used in diagnostic messages.
@exception std::invalid_argument if enabling generation-window mode while @a retention is MemoryRetention::Rolling.
*/
inline void validate_generation_window_mode(bool enabled,
                                            MemoryRetention retention,
                                            const std::string& class_name)
{
    if (enabled && retention == MemoryRetention::Rolling) {
        throw std::invalid_argument(
            "Invalid " + class_name + " configuration: generation-window mode "
            "cannot be enabled when \"memory_retention\" is \"rolling\".");
    }
}

/**
@brief Parse the optional `"memory_retention"` configuration field.
@param config The function configuration object.
@param class_name Owning function class name used in diagnostic messages.
@param default_retention Fallback policy used when `"memory_retention"` is omitted or null.
@return The parsed MemoryRetention value.
@exception std::invalid_argument if `"memory_retention"` has an invalid type or value,
           or if @a default_retention is not a valid MemoryRetention enumerator.
*/
inline MemoryRetention parse_memory_retention(
    const Configuration& config,
    const std::string& class_name,
    MemoryRetention default_retention = MemoryRetention::Reset)
{
    auto retention_config = config.get_config("memory_retention");
    if (retention_config.is_null()) {
        validate_memory_retention(default_retention, class_name);
        return default_retention;
    }
    if (retention_config.is_string()) {
        const std::string retention_str = retention_config.get_string_value();
        if (retention_str == "reset") {
            return MemoryRetention::Reset;
        }
        if (retention_str == "rolling") {
            return MemoryRetention::Rolling;
        }
        throw std::invalid_argument(
            "Invalid " + class_name + " \"memory_retention\": \"" + retention_str +
            "\". Expected \"reset\" or \"rolling\".");
    }
    throw std::invalid_argument(
        "Invalid " + class_name + " \"memory_retention\": "
        "expected \"reset\" or \"rolling\".");
}

} // namespace adef

#endif // MEMORY_RETENTION_H
