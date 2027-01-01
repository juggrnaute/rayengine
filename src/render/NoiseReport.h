// RayEngine - what the noise meter (NoiseMeter.h) measured, as numbers: no GPU, tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>
#include <vector>

namespace ray
{
    // The still view so far, a tile of pixels at a time (NoiseMeterParameters.h).
    struct NoiseTiles
    {
        uint32_t frames = 0;         // added up
        std::vector<float> values;   // eight a tile: red, green, blue and pixels, noise power and three unused
        [[nodiscard]] bool Empty() const { return frames < 2 || values.empty(); }
    };

    // The whole picture's signal to noise.
    struct NoiseReading
    {
        double light = 0.0;     // the mean brightness
        double power = 0.0;     // one frame's noise power in one pixel, on average
        uint32_t frames = 0;
        [[nodiscard]] bool Valid() const { return light > 0.0 && power > 0.0; }
        // In decibels: the light over one frame's noise in one pixel.
        [[nodiscard]] double Snr() const;
    };
    NoiseReading ReadNoise(const NoiseTiles& tiles);
}
