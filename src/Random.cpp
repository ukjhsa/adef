#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_set>
#include <utility>
#include <vector>
#include "Random.h"
#include "Configuration.h"
#include "PrototypeManager.h"

namespace adef {

namespace {

constexpr std::uint64_t kGoldenRatio64 = 0x9e3779b97f4a7c15ULL;
constexpr std::uint64_t kSplitMixMultiplier1 = 0xbf58476d1ce4e5b9ULL;
constexpr std::uint64_t kSplitMixMultiplier2 = 0x94d049bb133111ebULL;
constexpr std::uint32_t kGoldenRatio32 = 0x9e3779b9U;
constexpr std::uint32_t kLowBias32Multiplier1 = 0x7feb352dU;
constexpr std::uint32_t kLowBias32Multiplier2 = 0x846ca68bU;
constexpr std::size_t kSmallExcludedThreshold = 16;
constexpr std::size_t kMaxRejectionsPerDraw = 64;
constexpr std::size_t kMaxFallbackPoolSize = 1000000;

std::uint64_t splitmix64(std::uint64_t state) noexcept
{
    state += kGoldenRatio64;
    state = (state ^ (state >> 30)) * kSplitMixMultiplier1;
    state = (state ^ (state >> 27)) * kSplitMixMultiplier2;
    return state ^ (state >> 31);
}

std::uint64_t read_os_entropy_or_fallback()
{
    try {
        std::random_device device;
        return (static_cast<std::uint64_t>(device()) << 32) ^
               static_cast<std::uint64_t>(device());
    }
    catch (...) {
        return kGoldenRatio64;
    }
}

Random::SeedType mix_entropy_sources(std::uint64_t os_entropy,
                                     std::uint64_t steady_ticks,
                                     std::uint64_t system_ticks,
                                     std::uint64_t sequence,
                                     std::uint64_t thread_hash) noexcept
{
    std::uint64_t mixed = splitmix64(os_entropy ^ steady_ticks);
    mixed = splitmix64(mixed ^ system_ticks ^ (sequence * kGoldenRatio64));
    mixed = splitmix64(mixed ^ thread_hash);
    return static_cast<Random::SeedType>(mixed ^ (mixed >> 32));
}

std::uint32_t apply_lowbias32_finalizer(std::uint32_t value) noexcept
{
    value ^= value >> 16;
    value *= kLowBias32Multiplier1;
    value ^= value >> 15;
    value *= kLowBias32Multiplier2;
    value ^= value >> 16;
    return value;
}

std::string to_lower_ascii(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char ch) {
                       return static_cast<char>(std::tolower(ch));
                   });
    return text;
}

std::unordered_set<std::size_t> collect_in_range(
    const std::vector<std::size_t>& values,
    std::size_t min_inclusive,
    std::size_t max_exclusive)
{
    std::unordered_set<std::size_t> in_range;
    in_range.reserve(values.size());
    for (std::size_t value : values) {
        if (value >= min_inclusive && value < max_exclusive) {
            in_range.insert(value);
        }
    }
    return in_range;
}

std::size_t count_unique_in_range(
    const std::vector<std::size_t>& values,
    std::size_t min_inclusive,
    std::size_t max_exclusive,
    std::unordered_set<std::size_t>& set_cache)
{
    if (values.size() > kSmallExcludedThreshold) {
        set_cache = collect_in_range(values, min_inclusive, max_exclusive);
        return set_cache.size();
    }
    std::size_t unique_count = 0;
    for (auto it = values.begin(); it != values.end(); ++it) {
        if (*it >= min_inclusive && *it < max_exclusive &&
            std::find(values.begin(), it, *it) == it) {
            ++unique_count;
        }
    }
    return unique_count;
}

std::unordered_set<std::size_t>& ensure_excluded_set(
    const std::vector<std::size_t>& excluded,
    std::size_t min_inclusive,
    std::size_t max_exclusive,
    std::unordered_set<std::size_t>& excluded_set)
{
    if (excluded_set.empty() && !excluded.empty()) {
        excluded_set = collect_in_range(excluded, min_inclusive, max_exclusive);
    }
    return excluded_set;
}

bool should_use_fisher_yates(std::size_t count,
                             std::size_t used_in_range,
                             std::size_t range_size) noexcept
{
    const std::size_t half_range_ceil = range_size / 2 + (range_size % 2);
    return count + used_in_range >= half_range_ceil;
}

std::size_t compute_max_rejection_attempts(std::size_t count) noexcept
{
    if (count > std::numeric_limits<std::size_t>::max() / kMaxRejectionsPerDraw) {
        return std::numeric_limits<std::size_t>::max();
    }
    return count * kMaxRejectionsPerDraw;
}

void sample_by_partial_fisher_yates(
    Random& rng,
    std::size_t target_count,
    std::size_t min_inclusive,
    std::size_t max_exclusive,
    std::vector<std::size_t>& excluded,
    std::unordered_set<std::size_t>& excluded_set,
    std::vector<std::size_t>& sampled)
{
    const auto& used =
        ensure_excluded_set(excluded, min_inclusive, max_exclusive, excluded_set);
    const std::size_t range_size = max_exclusive - min_inclusive;
    std::vector<std::size_t> available_pool;
    available_pool.reserve(range_size - used.size());
    for (std::size_t candidate = min_inclusive; candidate < max_exclusive; ++candidate) {
        if (used.find(candidate) == used.end()) {
            available_pool.push_back(candidate);
        }
    }
    const std::size_t remaining = target_count - sampled.size();
    for (std::size_t slot = 0; slot < remaining; ++slot) {
        const std::size_t swap_index =
            rng.uniform_int<std::size_t>(slot, available_pool.size() - 1);
        std::swap(available_pool[slot], available_pool[swap_index]);
        sampled.push_back(available_pool[slot]);
        excluded.push_back(available_pool[slot]);
    }
}

std::vector<std::size_t> sample_by_bounded_rejection(
    Random& rng,
    std::size_t count,
    std::size_t min_inclusive,
    std::size_t max_exclusive,
    std::vector<std::size_t>& excluded,
    std::unordered_set<std::size_t>& excluded_set)
{
    const bool use_hash =
        !excluded_set.empty() || (excluded.size() + count > kSmallExcludedThreshold);
    if (use_hash) {
        ensure_excluded_set(excluded, min_inclusive, max_exclusive, excluded_set);
    }

    const std::size_t range_size = max_exclusive - min_inclusive;
    const std::size_t max_attempts = compute_max_rejection_attempts(count);
    const std::size_t initial_excluded_size = excluded.size();

    std::vector<std::size_t> sampled;
    sampled.reserve(count);

    for (std::size_t attempts = 0; sampled.size() < count; ++attempts) {
        if (attempts >= max_attempts) {
            if (range_size <= kMaxFallbackPoolSize) {
                sample_by_partial_fisher_yates(rng,
                                               count,
                                               min_inclusive,
                                               max_exclusive,
                                               excluded,
                                               excluded_set,
                                               sampled);
                return sampled;
            }
            excluded.resize(initial_excluded_size);
            throw std::runtime_error(
                "Random::sample_exclusive_indices failed to find distinct "
                "indices after excessive rejections.");
        }

        const std::size_t candidate =
            rng.uniform_int<std::size_t>(min_inclusive, max_exclusive - 1);
        const bool already_used = use_hash
            ? (excluded_set.find(candidate) != excluded_set.end())
            : (std::find(excluded.begin(), excluded.end(), candidate) != excluded.end());
        if (!already_used) {
            sampled.push_back(candidate);
            excluded.push_back(candidate);
            if (use_hash) {
                excluded_set.insert(candidate);
            }
        }
    }

    return sampled;
}

}

Random::Random() :
    seed_(0),
    auto_seeded_(false),
    generator_(std::make_unique<std::mt19937>(0))
{
}

Random::Random(SeedType seed_value) :
    seed_(seed_value),
    auto_seeded_(false),
    generator_(std::make_unique<std::mt19937>(seed_value))
{
}

Random::Random(CustomEngineTag, SeedType seed_value) :
    seed_(seed_value),
    auto_seeded_(false),
    generator_(nullptr)
{
}

Random::Random(const Random& rhs) :
    Prototype(rhs),
    seed_(rhs.seed_),
    auto_seeded_(rhs.auto_seeded_),
    generator_(rhs.generator_ ? std::make_unique<std::mt19937>(*rhs.generator_)
                              : nullptr)
{
}

Random::~Random() = default;

void Random::setup(const Configuration& config,
                   const PrototypeManager&)
{
    auto seed_config = config.get_config("seed");
    if (seed_config.is_null()) {
        auto_seed();
        return;
    }

    if (seed_config.is_string()) {
        const std::string mode = to_lower_ascii(seed_config.get_string_value());
        if (mode == "auto" || mode == "random") {
            auto_seed();
            return;
        }
        throw std::invalid_argument(
            "Invalid Random \"seed\" mode: \"" + seed_config.get_string_value() +
            "\". Expected a non-negative integer, \"auto\", or \"random\".");
    }

    if (seed_config.is_number_integer()) {
        const double numeric_value = seed_config.get_double_value();
        if (numeric_value < 0.0 ||
            numeric_value > static_cast<double>(std::numeric_limits<SeedType>::max())) {
            throw std::invalid_argument(
                "Invalid Random \"seed\": must be a non-negative 32-bit integer.");
        }
        seed(static_cast<SeedType>(seed_config.get_uint_value()));
        return;
    }

    throw std::invalid_argument(
        "Invalid Random \"seed\" type: expected a non-negative integer, "
        "\"auto\", \"random\", or null.");
}

void Random::seed(SeedType seed_value)
{
    seed_ = seed_value;
    auto_seeded_ = false;
    seed_engine(seed_value);
}

Random::SeedType Random::auto_seed()
{
    seed_ = generate_seed();
    auto_seeded_ = true;
    seed_engine(seed_);
    return seed_;
}

Random::SeedType Random::generate_seed()
{
    // Mix clocks, atomic counter, and thread ID because std::random_device may be deterministic or throw on some platforms.
    static std::atomic<std::uint64_t> sequence_counter{0};
    const std::uint64_t os_entropy = read_os_entropy_or_fallback();
    const auto steady_ticks = static_cast<std::uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count());
    const auto system_ticks = static_cast<std::uint64_t>(
        std::chrono::system_clock::now().time_since_epoch().count());
    const auto sequence =
        sequence_counter.fetch_add(1, std::memory_order_relaxed) + 1ULL;
    const auto thread_hash = static_cast<std::uint64_t>(
        std::hash<std::thread::id>{}(std::this_thread::get_id()));

    return mix_entropy_sources(
        os_entropy, steady_ticks, system_ticks, sequence, thread_hash);
}

Random::SeedType Random::derive_seed(SeedType master_seed,
                                     std::size_t stream_index) noexcept
{
    const auto strided = static_cast<std::uint32_t>(
        static_cast<std::uint64_t>(master_seed) +
        (static_cast<std::uint64_t>(stream_index) + 1ULL) *
            static_cast<std::uint64_t>(kGoldenRatio32));
    return apply_lowbias32_finalizer(strided);
}

std::shared_ptr<Random> Random::spawn(SeedType new_seed) const
{
    auto instance = clone();
    instance->seed(new_seed);
    return instance;
}

std::shared_ptr<Random> Random::derive(std::size_t stream_index) const
{
    return spawn(derive_seed(seed_, stream_index));
}

Random::result_type Random::next()
{
    if (!generator_) {
        generator_ = std::make_unique<std::mt19937>(seed_);
    }
    return static_cast<result_type>((*generator_)());
}

void Random::seed_engine(SeedType seed_value)
{
    if (generator_) {
        generator_->seed(seed_value);
    }
    else {
        generator_ = std::make_unique<std::mt19937>(seed_value);
    }
}

std::size_t Random::uniform_index(std::size_t bound)
{
    if (bound == 0) {
        throw std::invalid_argument(
            "Invalid bound for Random::uniform_index: bound must be > 0.");
    }
    return uniform_int<std::size_t>(0, bound - 1);
}

std::vector<std::size_t> Random::sample_exclusive_indices(
    std::size_t count,
    std::size_t min_inclusive,
    std::size_t max_exclusive,
    std::vector<std::size_t>& excluded)
{
    if (min_inclusive > max_exclusive) {
        throw std::invalid_argument(
            "Invalid range for Random::sample_exclusive_indices: "
            "min_inclusive > max_exclusive.");
    }
    if (count == 0) {
        return {};
    }

    const std::size_t range_size = max_exclusive - min_inclusive;
    std::unordered_set<std::size_t> excluded_set;
    const std::size_t used_in_range =
        count_unique_in_range(excluded, min_inclusive, max_exclusive, excluded_set);
    if (count > range_size - used_in_range) {
        throw std::invalid_argument(
            "Requested number of exclusive random indices exceeds available range.");
    }

    if (should_use_fisher_yates(count, used_in_range, range_size)) {
        std::vector<std::size_t> sampled;
        sampled.reserve(count);
        sample_by_partial_fisher_yates(*this,
                                       count,
                                       min_inclusive,
                                       max_exclusive,
                                       excluded,
                                       excluded_set,
                                       sampled);
        return sampled;
    }

    return sample_by_bounded_rejection(
        *this, count, min_inclusive, max_exclusive, excluded, excluded_set);
}

std::vector<std::size_t> Random::sample_exclusive_indices(
    std::size_t count,
    std::size_t min_inclusive,
    std::size_t max_exclusive)
{
    std::vector<std::size_t> excluded;
    return sample_exclusive_indices(count, min_inclusive, max_exclusive, excluded);
}

}
