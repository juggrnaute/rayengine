// RayEngine - a colour temperature as a colour (render/ColourTemperature.h).
// Copyright (c) 2026 RayEngine contributors.

#include "render/ColourTemperature.h"

#include <algorithm>

using namespace donut::math;

namespace ray
{
    namespace
    {
        // The colour of a glowing body at `kelvin`, unscaled: its place on the Planckian locus (Kim et al.'s
        // fit, 1,667 to 25,000 K) as CIE xy, at Y = 1, in linear sRGB.
        float3 Planckian(float kelvin)
        {
            const double t = std::clamp(double(kelvin), 1700.0, 25000.0);
            const double t2 = t * t, t3 = t2 * t;
            const double x = t <= 4000.0 ? -0.2661239e9 / t3 - 0.2343589e6 / t2 + 0.8776956e3 / t + 0.179910
                                         : -3.0258469e9 / t3 + 2.1070379e6 / t2 + 0.2226347e3 / t + 0.240390;
            const double x2 = x * x, x3 = x2 * x;
            const double y = t <= 2222.0 ? -1.1063814 * x3 - 1.34811020 * x2 + 2.18555832 * x - 0.20219683
                : t <= 4000.0            ? -0.9549476 * x3 - 1.37418593 * x2 + 2.09137015 * x - 0.16748867
                                         : 3.0817580 * x3 - 5.87338670 * x2 + 3.75112997 * x - 0.37001483;
            const double X = x / y, Y = 1.0, Z = (1.0 - x - y) / y;
            return float3(float(3.2406 * X - 1.5372 * Y - 0.4986 * Z), float(-0.9689 * X + 1.8758 * Y + 0.0415 * Z),
                float(0.0557 * X - 0.2040 * Y + 1.0570 * Z));
        }
    }

    float3 TemperatureColour(float kelvin)
    {
        // Against 6,500 K's (white), never below zero, brightness 1.
        float3 c = max(Planckian(kelvin) / Planckian(6500.f), float3(0.f));
        const float luminance = dot(c, float3(0.2126f, 0.7152f, 0.0722f));
        return luminance > 0.f ? c / luminance : float3(1.f);
    }
}
