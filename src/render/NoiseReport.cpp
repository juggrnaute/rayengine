// RayEngine - what the noise meter measured, as numbers (NoiseReport.h).
// Copyright (c) 2026 RayEngine contributors.

#include "render/NoiseReport.h"

#include <cmath>

namespace ray
{
    double NoiseReading::Snr() const
    {
        return Valid() ? 10.0 * std::log10(light * light / power) : 0.0;
    }

    NoiseReading ReadNoise(const NoiseTiles& tiles)
    {
        NoiseReading r;
        r.frames = tiles.frames;
        if (tiles.Empty())
            return r;
        double pixels = 0.0;
        for (size_t i = 0; i + 8 <= tiles.values.size(); i += 8)
        {
            const float* v = tiles.values.data() + i;
            r.light += 0.2126 * v[0] + 0.7152 * v[1] + 0.0722 * v[2];
            pixels += v[3];
            r.power += v[4];
        }
        if (!(pixels > 0.0))
            return NoiseReading{ 0.0, 0.0, tiles.frames };
        r.light /= pixels;
        r.power /= pixels;
        return r;
    }
}
