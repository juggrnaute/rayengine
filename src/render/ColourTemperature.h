// RayEngine - a colour temperature (Kelvin) as a colour (2026-11-18; "Color temperature setting
// for light components (and maybe for emissives too)"): the colour a glowing body of that temperature
// gives off, as white is to the eye at 6500 K (daylight): 1,900 K a candle, 2,700 K a household bulb,
// 4,000 K an office, 5,500 to 6,500 K daylight, 10,000 K and up a clear blue sky. The same as the surface
// shaders' TemperatureColour (shaders/surface/Surface.hlsli; kept in step by hand, and a test).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <donut/core/math/math.h>

namespace ray
{
    // The colour for `kelvin` (held within 1,700 to 25,000), times 1 in brightness (its luminance is 1),
    // white at 6,500: a light's Colour and Intensity multiplied by it change only its hue.
    donut::math::float3 TemperatureColour(float kelvin);
}
