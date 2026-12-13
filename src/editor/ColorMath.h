// RayEngine - the colour picker's numbers, on Unity's scales: red, green and blue 0 to 255, hue
// in degrees (0 to 360: red 0, green 120, blue 240) and saturation and value 0 to 100. Dear ImGui's
// own picker shows hue 0 to 255, so a hue typed as in Unity came out another colour (210, a sky
// blue in Unity, was magenta: 2026-10-14). The colours here are as shown on screen (sRGB),
// what the picker edits; materials store them linear (LinearToDisplay). No GPU, so tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <donut/core/math/math.h>

#include <optional>
#include <string>

namespace ray
{
    struct ColorHsv
    {
        float hue = 0.f;          // degrees, 0 to 360
        float saturation = 0.f;   // 0 to 100
        float value = 0.f;        // 0 to 100
    };

    // From red, green and blue (0 to 1). Grey has no hue of its own, and black no saturation either:
    // `previous` keeps them, so dragging saturation or value to zero and back doesn't lose the hue.
    ColorHsv RgbToHsv(const donut::math::float3& rgb, const ColorHsv& previous = {});
    donut::math::float3 HsvToRgb(const ColorHsv& hsv);

    // "RRGGBB" (as Unity's Hexadecimal field), and back: with or without '#', 6 hex digits.
    std::string RgbToHex(const donut::math::float3& rgb);
    std::optional<donut::math::float3> HexToRgb(const std::string& text);
}
