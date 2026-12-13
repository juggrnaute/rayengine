// RayEngine - tone mapping (shaders/post/ToneCurves.h): what each curve must do with black, grey,
// white and very bright light, and AgX's way with bright saturated colours.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "post/ToneCurves.h"

using namespace ray::shader;

namespace
{
    float Grey(uint32_t mapper, float v) { return ToneMapWith(mapper, float3(v, v, v)).y; }
    float Max3(float3 c) { return std::max(c.x, std::max(c.y, c.z)); }
    float Min3(float3 c) { return std::min(c.x, std::min(c.y, c.z)); }
}

TEST_CASE("Tone curves: black stays black, brighter stays brighter, nothing passes 1")
{
    for (uint32_t mapper : { TONE_MAPPER_AGX, TONE_MAPPER_NEUTRAL, TONE_MAPPER_ACES, TONE_MAPPER_NONE, TONE_MAPPER_REINHARD })
    {
        CAPTURE(mapper);
        CHECK(Grey(mapper, 0.f) <= 0.002f);
        float previous = -1.f;
        for (float v = 0.001f; v < 1000.f; v *= 1.25f)
        {
            const float out = Grey(mapper, v);
            CHECK(out >= previous - 1e-5f);
            CHECK(out <= 1.f);
            previous = out;
        }
    }
}

TEST_CASE("Tone curves: grey stays grey")
{
    for (uint32_t mapper : { TONE_MAPPER_AGX, TONE_MAPPER_NEUTRAL, TONE_MAPPER_ACES })
    {
        CAPTURE(mapper);
        const float3 out = ToneMapWith(mapper, float3(0.18f, 0.18f, 0.18f));
        CHECK(out.x == doctest::Approx(out.y).epsilon(0.01));
        CHECK(out.z == doctest::Approx(out.y).epsilon(0.01));
    }
}

TEST_CASE("Tone curves: middle grey lands in the middle, very bright light near white")
{
    // 18% grey shows as a mid tone (display linear 0.1 to 0.3: sRGB about 90 to 150 of 255).
    for (uint32_t mapper : { TONE_MAPPER_AGX, TONE_MAPPER_ACES })
    {
        CAPTURE(mapper);
        const float mid = Grey(mapper, 0.18f);
        CHECK(mid > 0.1f);
        CHECK(mid < 0.3f);
        CHECK(Grey(mapper, 100.f) > 0.9f);
    }
}

TEST_CASE("Tone curves: PBR Neutral leaves colours below its knee as they are")
{
    // (Minus its small black offset: 0.04, less near black.)
    const float3 c(0.5f, 0.3f, 0.2f);
    const float3 out = ToneMapWith(TONE_MAPPER_NEUTRAL, c);
    CHECK(out.x == doctest::Approx(0.46f).epsilon(0.001));
    CHECK(out.y == doctest::Approx(0.26f).epsilon(0.001));
    CHECK(out.z == doctest::Approx(0.16f).epsilon(0.001));
}

TEST_CASE("Tone curves: AgX takes a very bright saturated light towards white, not a flat hue")
{
    // A bright orange sun: None clips it to orange; AgX lifts its weaker channels as it brightens.
    const float3 sun(400.f, 120.f, 20.f);
    const float3 clipped = ToneMapWith(TONE_MAPPER_NONE, sun);
    const float3 agx = ToneMapWith(TONE_MAPPER_AGX, sun);
    CHECK(Min3(clipped) == doctest::Approx(1.f));   // (all three clip: white, but only by luck of brightness)
    const float3 dimSun(4.f, 1.2f, 0.2f);
    const float3 dim = ToneMapWith(TONE_MAPPER_AGX, dimSun);
    // Brighter: less saturated (the weakest channel closer to the strongest).
    CHECK(Min3(agx) / Max3(agx) > Min3(dim) / Max3(dim));
    // And still the right hue at a moderate brightness: red over green over blue.
    CHECK(dim.x > dim.y);
    CHECK(dim.y > dim.z);
}

TEST_CASE("Tone curves: Reinhard, the first curve (2026-10-25), is c / (1 + c) on each colour")
{
    const float3 c = ToneMapWith(TONE_MAPPER_REINHARD, float3(1.f, 3.f, 0.25f));
    CHECK(c.x == doctest::Approx(0.5f));
    CHECK(c.y == doctest::Approx(0.75f));
    CHECK(c.z == doctest::Approx(0.2f));
}
