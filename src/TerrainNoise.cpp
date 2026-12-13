// RayEngine - the noise a terrain's generated height steps are made from.
// Copyright (c) 2026 RayEngine contributors.

#include "TerrainNoise.h"

#include <algorithm>
#include <cmath>

namespace ray
{
    namespace
    {
        // An integer hash (lowbias32): the lattice point's gradient, from its position and the seed.
        uint32_t Hash(int32_t x, int32_t z, uint32_t seed)
        {
            uint32_t h = uint32_t(x) * 0x8da6b343u ^ uint32_t(z) * 0xd8163841u ^ seed * 0xcb1ab31fu;
            h ^= h >> 16;
            h *= 0x7feb352du;
            h ^= h >> 15;
            h *= 0x846ca68bu;
            h ^= h >> 16;
            return h;
        }

        float Gradient(int32_t x, int32_t z, uint32_t seed, float dx, float dz)
        {
            // One of 8 directions, evenly round the circle.
            static const float kDirections[8][2] = {
                { 1.f, 0.f }, { 0.7071068f, 0.7071068f }, { 0.f, 1.f }, { -0.7071068f, 0.7071068f },
                { -1.f, 0.f }, { -0.7071068f, -0.7071068f }, { 0.f, -1.f }, { 0.7071068f, -0.7071068f },
            };
            const float* g = kDirections[Hash(x, z, seed) & 7u];
            return g[0] * dx + g[1] * dz;
        }

        float Fade(float t)
        {
            return t * t * t * (t * (t * 6.f - 15.f) + 10.f);   // (quintic: no creases at the lattice lines)
        }

        // Octaves run from the largest to the finest; each a little turned and shifted, so their
        // lattices never line up (no grid showing through).
        constexpr float kTurnCos = 0.8f, kTurnSin = 0.6f;   // (about 37 degrees)
    }

    float GradientNoise(float x, float z, uint32_t seed)
    {
        const float fx = std::floor(x), fz = std::floor(z);
        const int32_t ix = int32_t(fx), iz = int32_t(fz);
        const float dx = x - fx, dz = z - fz;
        const float n00 = Gradient(ix, iz, seed, dx, dz);
        const float n10 = Gradient(ix + 1, iz, seed, dx - 1.f, dz);
        const float n01 = Gradient(ix, iz + 1, seed, dx, dz - 1.f);
        const float n11 = Gradient(ix + 1, iz + 1, seed, dx - 1.f, dz - 1.f);
        const float u = Fade(dx), v = Fade(dz);
        const float a = n00 + u * (n10 - n00);
        const float b = n01 + u * (n11 - n01);
        return std::clamp((a + v * (b - a)) * 1.4142135f, -1.f, 1.f);   // (scaled to about -1..1)
    }

    namespace
    {
        // A value scaled to about 0..1, its ends eased in (the last tenth at each end approaches 0 or
        // 1 without reaching it): never cut flat, so ridge crests and valley floors keep their shape.
        float EaseEnds(float x)
        {
            constexpr float m = 0.1f;
            if (x > 1.f - m)
                return 1.f - m + m * std::tanh((x - (1.f - m)) / m);
            if (x < m)
                return m - m * std::tanh((m - x) / m);
            return x;
        }

        // Octaves of one style at (x, z), already divided by the size, spread over 0 to 1 the same
        // way whatever the Octaves and Roughness (measured: each style's sum is scaled so about 1 in
        // 100 samples would pass the ends; EaseEnds keeps them inside).
        float Octaves(NoiseStyle style, uint32_t seed, int octaves, float roughness, float x, float z)
        {
            float total = 0.f, weightSum = 0.f, weightSquares = 0.f, amplitude = 1.f;
            float ridgeWeight = 1.f;   // (Ridged: finer crests mostly where the coarser ones are high)
            for (int o = 0; o < octaves; ++o)
            {
                const float n = GradientNoise(x, z, seed + uint32_t(o) * 1013u);
                float value = 0.f;
                switch (style)
                {
                case NoiseStyle::Fractal:
                    value = n;
                    break;
                case NoiseStyle::Ridged:
                {
                    const float ridge = 1.f - std::abs(n);
                    value = ridge * ridge * ridgeWeight;
                    ridgeWeight = std::clamp(value * 2.f, 0.f, 1.f);
                    break;
                }
                case NoiseStyle::Billow:
                    value = std::abs(n) - 0.2468f;   // (its average taken off: the sum stays centred)
                    break;
                }
                total += value * amplitude;
                weightSum += amplitude;
                weightSquares += amplitude * amplitude;
                amplitude *= roughness;
                // Next octave: twice as fine, turned and shifted.
                const float nx = (x * kTurnCos - z * kTurnSin) * 2.f + 17.31f;
                const float nz = (x * kTurnSin + z * kTurnCos) * 2.f - 9.73f;
                x = nx;
                z = nz;
            }
            if (weightSum <= 0.f)
                return 0.f;
            switch (style)
            {
            case NoiseStyle::Fractal:
                // Independent octaves add up like random steps: divided by the root of the squared
                // weights, the spread stays the same (about 0.3) at any Roughness or Octaves.
                return EaseEnds(0.5f + 0.5f * total / std::sqrt(weightSquares) / 0.76f);
            case NoiseStyle::Billow:
                // Lopsided (creases at the bottom, rounded tops): from about 1.6 spreads below the
                // middle to 2.85 above.
                return EaseEnds((total / std::sqrt(weightSquares) / 0.1775f + 1.6f) / 4.45f);
            case NoiseStyle::Ridged:
                // Each octave weighted by the one before, so not independent: averaged by the
                // weights, it lies between about 0.06 and 0.9 at any setting.
                return EaseEnds((total / weightSum - 0.06f) / 0.86f);
            }
            return 0.f;
        }
    }

    float TerrainNoise(const NoiseSettings& settings, float x, float z)
    {
        const float size = std::max(settings.size, 0.01f);
        int octaves = std::clamp(settings.octaves, 1, 12);
        if (settings.spacing > 0.f)
            while (octaves > 1 && size / float(1 << (octaves - 1)) < 2.f * settings.spacing)
                --octaves;
        const float roughness = std::clamp(settings.roughness, 0.f, 1.f);
        float px = x / size, pz = z / size;
        if (settings.warp > 0.f)
        {
            // Domain warping: the place read is pushed by two more noises of the same size, so
            // shapes swirl and stretch (the look of eroded, folded ground) instead of sitting round.
            const float wx = Octaves(NoiseStyle::Fractal, settings.seed ^ 0x51ed27u, 3, 0.5f, px + 5.2f, pz + 1.3f) * 2.f - 1.f;
            const float wz = Octaves(NoiseStyle::Fractal, settings.seed ^ 0x9e3779u, 3, 0.5f, px - 3.7f, pz + 8.1f) * 2.f - 1.f;
            const float amount = std::clamp(settings.warp, 0.f, 1.f);
            px += wx * amount;
            pz += wz * amount;
        }
        return std::clamp(Octaves(settings.style, settings.seed, octaves, roughness, px, pz), 0.f, 1.f);
    }

}
