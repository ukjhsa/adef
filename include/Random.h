#ifndef RANDOM_H
#define RANDOM_H

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <random>
#include <stdexcept>
#include <type_traits>
#include <vector>
#include "Prototype.h"

namespace adef {

/**
@brief Polymorphic UniformRandomBitGenerator (defaults to `std::mt19937`).

Delegates draws through virtual next(). Optional JSON key `"seed"` accepts a
non-negative 32-bit integer, or `"auto"`, `"random"`, `null`, or omitted for
non-deterministic seeding.
*/
class Random : public Prototype
{
public:

    using result_type = std::uint32_t;
    using SeedType = std::uint32_t;

    /// Construct deterministically seeded with 0.
    Random();

    explicit Random(SeedType seed_value);

    Random(const Random& rhs);

    virtual ~Random();
    Random& operator=(const Random& rhs) = delete;

    static constexpr result_type min() noexcept
    {
        return std::numeric_limits<result_type>::min();
    }

    static constexpr result_type max() noexcept
    {
        return std::numeric_limits<result_type>::max();
    }

    result_type operator()()
    {
        return next();
    }

    std::shared_ptr<Random> clone() const
    {
        return std::dynamic_pointer_cast<Random>(clone_impl());
    }

    /// Configure `"seed"` (uint32 | `"auto"` | `"random"` | `null` | omitted).
    /// @exception std::invalid_argument on unsupported `"seed"` type or value.
    virtual void setup(const Configuration& config,
                       const PrototypeManager& pm) override;

    SeedType seed() const noexcept { return seed_; }

    bool is_auto_seeded() const noexcept { return auto_seeded_; }

    void seed(SeedType seed_value);

    /// Re-seed non-deterministically and return the generated seed.
    SeedType auto_seed();

    /// Generate a non-deterministic seed from OS entropy and clocks.
    static SeedType generate_seed();

    /// Deterministically derive a distinct stream seed from @p master_seed and @p stream_index.
    static SeedType derive_seed(SeedType master_seed,
                                std::size_t stream_index) noexcept;

    /// Create a new instance of the same dynamic type seeded with @p new_seed.
    virtual std::shared_ptr<Random> spawn(SeedType new_seed) const;

    /// Derive an independent per-run instance of the same dynamic type for @p stream_index.
    virtual std::shared_ptr<Random> derive(std::size_t stream_index) const;

    virtual result_type next();

    template<typename Distribution>
    typename std::decay_t<Distribution>::result_type
    generate(Distribution&& distribution)
    {
        static_assert(
            !std::is_const_v<std::remove_reference_t<Distribution>>,
            "Random::generate requires a non-const distribution.");
        return distribution(*this);
    }

    /// Generate a uniform integer in the closed interval `[min_val, max_val]`.
    /// @exception std::invalid_argument if @p min_val > @p max_val.
    template<typename IntType = std::size_t>
    IntType uniform_int(IntType min_val, IntType max_val)
    {
        static_assert(
            std::is_same_v<IntType, short> ||
                std::is_same_v<IntType, int> ||
                std::is_same_v<IntType, long> ||
                std::is_same_v<IntType, long long> ||
                std::is_same_v<IntType, unsigned short> ||
                std::is_same_v<IntType, unsigned int> ||
                std::is_same_v<IntType, unsigned long> ||
                std::is_same_v<IntType, unsigned long long>,
            "Random::uniform_int requires a cv-unqualified standard integer type.");
        if (min_val > max_val) {
            throw std::invalid_argument(
                "Invalid range for Random::uniform_int: min_val > max_val.");
        }
        std::uniform_int_distribution<IntType> dist(min_val, max_val);
        return generate(dist);
    }

    /// Generate a uniform index in the half-open interval `[0, bound)`.
    /// @exception std::invalid_argument if @p bound == 0.
    std::size_t uniform_index(std::size_t bound);

    /// Sample @p count distinct indices uniformly from `[min_inclusive, max_exclusive)` avoiding
    /// @p excluded, appending newly sampled indices to @p excluded.
    /// @exception std::invalid_argument if @p min_inclusive > @p max_exclusive or @p count exceeds available indices.
    /// @exception std::runtime_error if bounded rejection exhausts retries on a range larger than the fallback pool limit.
    std::vector<std::size_t> sample_exclusive_indices(
        std::size_t count,
        std::size_t min_inclusive,
        std::size_t max_exclusive,
        std::vector<std::size_t>& excluded);

    /// Sample @p count distinct indices uniformly from `[min_inclusive, max_exclusive)`.
    /// @exception std::invalid_argument if @p min_inclusive > @p max_exclusive or @p count exceeds available indices.
    /// @exception std::runtime_error if bounded rejection exhausts retries on a range larger than the fallback pool limit.
    std::vector<std::size_t> sample_exclusive_indices(
        std::size_t count,
        std::size_t min_inclusive,
        std::size_t max_exclusive);

protected:

    struct CustomEngineTag {};

    explicit Random(CustomEngineTag, SeedType seed_value = 0);

    virtual void seed_engine(SeedType seed_value);

    SeedType seed_;
    bool auto_seeded_;

private:

    std::unique_ptr<std::mt19937> generator_;

    virtual std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<Random>(*this);
    }
};

/// Adapter exposing any C++ `<random>` engine through the polymorphic Random interface.
template<typename Engine>
class EngineRandom : public Random
{
private:

    using AdaptedEngine = std::conditional_t<
        Engine::min() == 0 &&
            Engine::max() == std::numeric_limits<result_type>::max(),
        Engine,
        std::independent_bits_engine<Engine, 32, result_type>>;

public:

    EngineRandom() :
        Random(CustomEngineTag{}),
        engine_(static_cast<typename AdaptedEngine::result_type>(seed_))
    {
    }

    explicit EngineRandom(SeedType seed_value) :
        Random(CustomEngineTag{}, seed_value),
        engine_(static_cast<typename AdaptedEngine::result_type>(seed_value))
    {
    }

    EngineRandom(const EngineRandom& rhs) :
        Random(rhs),
        engine_(rhs.engine_)
    {
    }

    ~EngineRandom() override = default;
    EngineRandom& operator=(const EngineRandom& rhs) = delete;

    std::shared_ptr<EngineRandom> clone() const
    {
        return std::dynamic_pointer_cast<EngineRandom>(clone_impl());
    }

    result_type next() override
    {
        return static_cast<result_type>(engine_());
    }

protected:

    void seed_engine(SeedType seed_value) override
    {
        engine_.seed(static_cast<typename AdaptedEngine::result_type>(seed_value));
    }

private:

    AdaptedEngine engine_;

    std::shared_ptr<Prototype> clone_impl() const override
    {
        return std::make_shared<EngineRandom>(*this);
    }
};

using Mt19937Random = Random;
using Mt19937_64Random = EngineRandom<std::mt19937_64>;
using MinstdRandRandom = EngineRandom<std::minstd_rand>;

}

#endif
