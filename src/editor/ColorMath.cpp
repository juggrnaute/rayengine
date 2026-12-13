// RayEngine - the colour picker's numbers.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/ColorMath.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

using namespace donut::math;

namespace ray
{
    ColorHsv RgbToHsv(const float3& rgb, const ColorHsv& previous)
    {
        const float r = std::clamp(rgb.x, 0.f, 1.f), g = std::clamp(rgb.y, 0.f, 1.f), b = std::clamp(rgb.z, 0.f, 1.f);
        const float high = std::max({ r, g, b });
        const float low = std::min({ r, g, b });
        const float range = high - low;
        ColorHsv hsv = previous;
        hsv.value = high * 100.f;
        if (high <= 0.f)
            return hsv;   // black: hue and saturation as they were
        hsv.saturation = range / high * 100.f;
        if (range <= 0.f)
            return hsv;   // grey: hue as it was
        float hue;
        if (high == r)
            hue = (g - b) / range;
        else if (high == g)
            hue = 2.f + (b - r) / range;
        else
            hue = 4.f + (r - g) / range;
        hue *= 60.f;
        if (hue < 0.f)
            hue += 360.f;
        hsv.hue = hue;
        return hsv;
    }

    float3 HsvToRgb(const ColorHsv& hsv)
    {
        const float h = std::fmod(std::fmod(hsv.hue, 360.f) + 360.f, 360.f) / 60.f;
        const float s = std::clamp(hsv.saturation, 0.f, 100.f) / 100.f;
        const float v = std::clamp(hsv.value, 0.f, 100.f) / 100.f;
        const float c = v * s;
        const float x = c * (1.f - std::fabs(std::fmod(h, 2.f) - 1.f));
        float3 rgb;
        switch (int(h) % 6)
        {
        case 0: rgb = float3(c, x, 0.f); break;
        case 1: rgb = float3(x, c, 0.f); break;
        case 2: rgb = float3(0.f, c, x); break;
        case 3: rgb = float3(0.f, x, c); break;
        case 4: rgb = float3(x, 0.f, c); break;
        default: rgb = float3(c, 0.f, x); break;
        }
        const float m = v - c;
        return rgb + float3(m);
    }

    std::string RgbToHex(const float3& rgb)
    {
        auto byte = [](float v) { return int(std::lround(std::clamp(v, 0.f, 1.f) * 255.f)); };
        char text[8];
        std::snprintf(text, sizeof(text), "%02X%02X%02X", byte(rgb.x), byte(rgb.y), byte(rgb.z));
        return text;
    }

    std::optional<float3> HexToRgb(const std::string& input)
    {
        std::string text;
        for (char c : input)
            if (!std::isspace(static_cast<unsigned char>(c)))
                text += c;
        if (!text.empty() && text[0] == '#')
            text.erase(0, 1);
        if (text.size() != 6)
            return std::nullopt;
        int bytes[3];
        for (int i = 0; i < 3; ++i)
        {
            int value = 0;
            for (int j = 0; j < 2; ++j)
            {
                const char c = char(std::tolower(static_cast<unsigned char>(text[size_t(i * 2 + j)])));
                int digit;
                if (c >= '0' && c <= '9')
                    digit = c - '0';
                else if (c >= 'a' && c <= 'f')
                    digit = 10 + c - 'a';
                else
                    return std::nullopt;
                value = value * 16 + digit;
            }
            bytes[i] = value;
        }
        return float3(bytes[0] / 255.f, bytes[1] / 255.f, bytes[2] / 255.f);
    }
}
