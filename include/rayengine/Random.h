// RayEngine - random numbers for gameplay: a value between two, a chance, a point in a sphere. Different
// every time the game runs unless Seed is called with a number (then the same numbers each time: a test, a
// replay). Fast, not for anything secret.
#pragma once

#include "rayengine/Math.h"

#include <chrono>
#include <cstdint>

namespace ray::Random
{
    namespace detail
    {
        // (The generator's state: one per code library. xorshift64*, seeded from the clock on first use:
        // G. Marsaglia, "Xorshift RNGs", Journal of Statistical Software 2003, with S. Vigna's multiplier,
        // "An experimental exploration of Marsaglia's xorshift generators, scrambled", 2016. Seed mixes
        // with SplitMix64, also Vigna's. All three published for anyone to use.)
        inline uint64_t& State()
        {
            static uint64_t state = uint64_t(std::chrono::steady_clock::now().time_since_epoch().count()) | 1u;
            return state;
        }
        inline uint64_t Next()
        {
            uint64_t& s = State();
            s ^= s >> 12;
            s ^= s << 25;
            s ^= s >> 27;
            return s * 2685821657736338717ull;
        }
    }

    // The same numbers from here on every time the game runs with the same `seed` (any number).
    inline void Seed(uint64_t seed)
    {
        // (Mixed, so seeds 1, 2, 3 don't start alike; never 0, which the generator can't leave.)
        uint64_t z = seed + 0x9E3779B97F4A7C15ull;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        detail::State() = (z ^ (z >> 31)) | 1u;
    }
    // A number from 0 up to (not including) 1.
    inline float Value() { return float(detail::Next() >> 40) * (1.f / 16777216.f); }
    // A number from `low` up to (not including) `high`.
    inline float Range(float low, float high) { return low + (high - low) * Value(); }
    // A whole number from `low` to `high`, both included: `Range(1, 6)` is a die.
    inline int Range(int low, int high)
    {
        if (high <= low)
            return low;
        return low + int(detail::Next() % uint64_t(int64_t(high) - low + 1));
    }
    // True `chance` of the time (0 never, 0.25 one time in four, 1 always).
    inline bool Chance(float chance) { return Value() < chance; }
    // A direction, every way equally likely (length 1).
    inline Vec3 Direction()
    {
        const float z = Range(-1.f, 1.f);
        const float a = Range(0.f, 6.2831853f);
        const float r = std::sqrt(1.f - z * z);
        return { r * std::cos(a), r * std::sin(a), z };
    }
    // A point inside a ball of `radius` (metres) around the origin, every place equally likely: add it to
    // a position to scatter things around it.
    inline Vec3 InsideSphere(float radius = 1.f) { return Direction() * (radius * std::cbrt(Value())); }
    // A point inside a circle of `radius` on the ground (X and Z; Y 0), every place equally likely.
    inline Vec3 InsideCircle(float radius = 1.f)
    {
        const float a = Range(0.f, 6.2831853f);
        const float r = radius * std::sqrt(Value());
        return { r * std::cos(a), 0.f, r * std::sin(a) };
    }
}
