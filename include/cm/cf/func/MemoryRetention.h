#ifndef MEMORY_RETENTION_H
#define MEMORY_RETENTION_H

#include <stdexcept>
#include <string>
#include "Configuration.h"

namespace adef {

namespace detail {

constexpr const char* kMemoryRetentionKey = "memory_retention";
constexpr const char* kResetRetentionName = "reset";
constexpr const char* kRollingRetentionName = "rolling";

}

/**
@brief Post-consolidation sample-memory retention policy for memory-backed Functions.

JSON field `"memory_retention"` (optional):
- omitted / null / `"reset"`: clears recorded samples after consolidate() (default).
- `"rolling"`: retains a trailing fixed-capacity FIFO window across consolidate() calls.
*/
enum class MemoryRetention
{
    Reset,
    Rolling
};

/**
@brief Validates @p retention and its compatibility with active generation-window mode.
@exception std::invalid_argument if @p retention is invalid or conflicts with active generation-window mode.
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
@brief Validates toggling generation-window mode against @p retention.
@exception std::invalid_argument if enabling generation-window mode while @p retention is MemoryRetention::Rolling.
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
@brief Parses the optional `"memory_retention"` field, falling back to @p default_retention when omitted or null.
@exception std::invalid_argument if `"memory_retention"` has an invalid type/value or @p default_retention is invalid.
*/
inline MemoryRetention parse_memory_retention(
    const Configuration& config,
    const std::string& class_name,
    MemoryRetention default_retention = MemoryRetention::Reset)
{
    auto retention_config = config.get_config(detail::kMemoryRetentionKey);
    if (retention_config.is_null()) {
        validate_memory_retention(default_retention, class_name);
        return default_retention;
    }
    if (retention_config.is_string()) {
        const std::string retention_name = retention_config.get_string_value();
        if (retention_name == detail::kResetRetentionName) {
            return MemoryRetention::Reset;
        }
        if (retention_name == detail::kRollingRetentionName) {
            return MemoryRetention::Rolling;
        }
        throw std::invalid_argument(
            "Invalid " + class_name + " \"memory_retention\": \"" + retention_name +
            "\". Expected \"reset\" or \"rolling\".");
    }
    throw std::invalid_argument(
        "Invalid " + class_name + " \"memory_retention\": "
        "expected \"reset\" or \"rolling\".");
}

}

#endif
