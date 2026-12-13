// RayEngine - the colour picker's numbers (src/editor/ColorMath), on Unity's scales.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "editor/ColorMath.h"

using namespace ray;
using namespace donut::math;

namespace
{
    bool Near(const float3& a, const float3& b) { return length(a - b) < 1e-4f; }
}

TEST_CASE("Colour picker: hue in degrees, as Unity shows it")
{
    CHECK(RgbToHsv(float3(1.f, 0.f, 0.f)).hue == doctest::Approx(0.f));
    CHECK(RgbToHsv(float3(0.f, 1.f, 0.f)).hue == doctest::Approx(120.f));
    CHECK(RgbToHsv(float3(0.f, 0.f, 1.f)).hue == doctest::Approx(240.f));
    // the author's case: 210 is a sky blue (in ImGui's 0-255 hue it was magenta).
    CHECK(Near(HsvToRgb({ 210.f, 100.f, 100.f }), float3(0.f, 0.5f, 1.f)));
    const ColorHsv blue = RgbToHsv(float3(0.f, 0.5f, 1.f));
    CHECK(blue.hue == doctest::Approx(210.f));
    CHECK(blue.saturation == doctest::Approx(100.f));
    CHECK(blue.value == doctest::Approx(100.f));
    CHECK(Near(HsvToRgb({ 360.f, 100.f, 100.f }), float3(1.f, 0.f, 0.f)));   // all the way round: red again
}

TEST_CASE("Colour picker: round trips, and grey and black keep the hue being edited")
{
    for (float h : { 0.f, 15.f, 75.f, 130.f, 200.f, 290.f, 345.f })
        for (float s : { 10.f, 60.f, 100.f })
        {
            const ColorHsv back = RgbToHsv(HsvToRgb({ h, s, 80.f }));
            CHECK(back.hue == doctest::Approx(h).epsilon(0.001));
            CHECK(back.saturation == doctest::Approx(s).epsilon(0.001));
        }
    const ColorHsv editing{ 210.f, 80.f, 90.f };
    const ColorHsv grey = RgbToHsv(HsvToRgb({ 210.f, 0.f, 90.f }), editing);
    CHECK(grey.hue == doctest::Approx(210.f));      // saturation dragged to 0: the hue stays
    CHECK(grey.saturation == doctest::Approx(0.f));
    const ColorHsv black = RgbToHsv(float3(0.f), editing);
    CHECK(black.hue == doctest::Approx(210.f));
    CHECK(black.saturation == doctest::Approx(80.f));
    CHECK(black.value == doctest::Approx(0.f));
}

TEST_CASE("Colour picker: hexadecimal, as Unity's field")
{
    CHECK(RgbToHex(float3(1.f, 0.5f, 0.f)) == "FF8000");
    CHECK(Near(*HexToRgb("#0080ff"), float3(0.f, 128.f / 255.f, 1.f)));
    CHECK(Near(*HexToRgb(" FF8000 "), float3(1.f, 128.f / 255.f, 0.f)));
    CHECK_FALSE(HexToRgb("FF80"));
    CHECK_FALSE(HexToRgb("GG8000"));
}
