// RayEngine - the noise a terrain's generated height steps are made from (terrain T3): seeded
// gradient noise in a few styles, layered in octaves, optionally warped. Plain maths, no GPU, the
// same on every machine (no random state: a seed and a position give the same value every time),
// so a terrain made from a seed looks the same tomorrow and on someone else's computer.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>

namespace ray
{
    // Gradient (Perlin) noise at (x, z) for a seed: about -1 to 1, smooth, a feature about every 1.
    float GradientNoise(float x, float z, uint32_t seed);

    enum class NoiseStyle
    {
        Fractal,    // rolling hills: octaves added up (fBm)
        Ridged,     // sharp crests and valleys between them: mountain ranges
        Billow,     // rounded lumps with creases between: dunes, puffy hills
    };

    struct NoiseSettings
    {
        NoiseStyle style = NoiseStyle::Fractal;
        uint32_t seed = 0;
        float size = 400.f;         // metres across the largest features
        int octaves = 6;            // layers of finer detail, each half the size of the one before
        float roughness = 0.5f;     // how much each finer layer counts against the one before (0 to 1)
        float warp = 0.f;           // how far the noise is pushed around by noise of its own, as a share of Size (0 to 1)
        // Metres between the samples it's read at (0: unknown): octaves finer than two samples
        // apart would only add speckle (and time), so they're left out.
        float spacing = 0.f;
    };

    // The noise at (x, z) metres, 0 to 1: each style spread over nearly all of it at any Octaves
    // and Roughness, its ends eased in (never cut flat).
    float TerrainNoise(const NoiseSettings& settings, float x, float z);
}
