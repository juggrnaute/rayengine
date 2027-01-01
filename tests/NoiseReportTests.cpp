// RayEngine - the noise meter's numbers (src/render/NoiseReport.h): signal to noise over the whole picture.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "render/NoiseReport.h"

using namespace ray;

namespace
{
    // Four tiles of 256 pixels, grey, of brightness 1 on average, `power` one frame's noise in a pixel.
    NoiseTiles Picture(double power, uint32_t frames)
    {
        NoiseTiles t;
        t.frames = frames;
        for (double light : { 1.6, 1.4, 0.6, 0.4 })
            for (double v : { light * 256.0, light * 256.0, light * 256.0, 256.0, power * 256.0, 0.0, 0.0, 0.0 })
                t.values.push_back(float(v));
        return t;
    }
}

TEST_CASE("Noise meter: nothing until two frames are in")
{
    CHECK_FALSE(ReadNoise(NoiseTiles()).Valid());
    CHECK_FALSE(ReadNoise(Picture(10.0, 1)).Valid());
    CHECK(ReadNoise(Picture(10.0, 2)).Valid());
}

TEST_CASE("Noise meter: signal to noise in decibels, and half the noise power is 3 dB")
{
    const NoiseReading noisy = ReadNoise(Picture(10.0, 100));
    CHECK(noisy.frames == 100u);
    CHECK(noisy.light == doctest::Approx(1.0));
    CHECK(noisy.Snr() == doctest::Approx(-10.0).epsilon(0.001));
    CHECK(ReadNoise(Picture(5.0, 100)).Snr() - noisy.Snr() == doctest::Approx(3.0103).epsilon(0.001));
}

TEST_CASE("Noise meter: tiles with no surface don't count, and no noise is no reading")
{
    NoiseTiles sky = Picture(10.0, 100);
    for (int i = 0; i < 8; ++i)
        sky.values[size_t(i)] = 0.f;
    CHECK(ReadNoise(sky).light == doctest::Approx(0.8));
    CHECK(ReadNoise(sky).power == doctest::Approx(10.0));
    for (float& v : sky.values)
        v = 0.f;
    CHECK_FALSE(ReadNoise(sky).Valid());
    CHECK_FALSE(ReadNoise(Picture(0.0, 100)).Valid());
}
