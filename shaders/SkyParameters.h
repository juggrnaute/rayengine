// RayEngine - the sky (lights and sky K2): the sky pass's constants, and the environment map's
// layout, shared by the C++ side (and its tests) and the shaders. The sky, whatever makes it, is
// drawn into one environment map: an equirectangular (latitude-longitude) image of every
// direction, which the renderers look up where a ray leaves the scene.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_SKY_PARAMETERS_H
#define RAY_SKY_PARAMETERS_H

#include "Atmosphere.h"

#ifdef __cplusplus
#include <donut/core/math/math.h>
#include <cmath>
namespace ray::shader
{
using namespace donut::math;
#define SKY_INLINE inline
inline float SkyAtan2(float y, float x) { return std::atan2(y, x); }
inline float SkyAcos(float x) { return std::acos(x); }
inline float SkySin(float x) { return std::sin(x); }
inline float SkyCos(float x) { return std::cos(x); }
#else
#define SKY_INLINE
float SkyAtan2(float y, float x) { return atan2(y, x); }
float SkyAcos(float x) { return acos(x); }
float SkySin(float x) { return sin(x); }
float SkyCos(float x) { return cos(x); }
#endif

// A sky without a Sky shader (its material has none, or there is no material): the atmosphere.
#define SKY_SHADER_NONE 0xFFFFFFFFu

struct SkyPassConstants
{
    AtmosphereConstants atmosphere;
    float3 sunDirection;     // towards the sun, unit length (0: no sun)
    float  intensity;        // the Sky's Intensity: the whole sky times this (0: no sky, black)
    float3 sunIrradiance;    // the sun's light above the air (so that it is the Directional Light's
                             // Colour x Intensity on the ground with the sun overhead); 0: no sun
    uint   skyShader;        // the Sky shader to run (lights and sky K3; SKY_SHADER_NONE: the atmosphere)
    float3 sunColor;         // the sun on the ground, through the air (SkyInput.sunColor)
    float  time;             // seconds, for an `animated` Sky shader (0 otherwise: no redraws for it)
    uint2  environmentSize;  // the environment map's pixels
    uint   materialVersion;  // changes whenever the sky material's values do (the map is drawn again)
    uint   cloudShader;      // the clouds' shader (lights and sky K4a; CLOUD_SHADER_NONE: none)
    float  cloudTime;        // seconds, while the clouds move (an `animated` Clouds shader; 0 otherwise)
    uint   cloudVersion;     // changes whenever the clouds' settings do (the map is drawn again)
    float2 cloudPad;
};

// The environment map: 512 x 256 pixels (0.7 degrees each), half floats.
#define SKY_ENVIRONMENT_WIDTH 512
#define SKY_ENVIRONMENT_HEIGHT 256

// Where the sky is bright, for picking directions towards it (the direct light pass's environment light, K2):
// a square table over the map's u and v, each cell the sky's brightness there times the solid angle
// it covers, with every halving down to one cell (their averages).
#define SKY_PDF_SIZE 256
#define SKY_PDF_MIPS 9
#define SKY_GROUP_SIZE 8

// The light index the lighting uses for the sky (beside the sun's).
#define ENVIRONMENT_LIGHT_INDEX 0x7FFFFFF1u

// Where direction `d` (unit length) is in the environment map: u around (0.5 looking along -Z, the
// engine's forward), v from straight up (0) to straight down (1).
SKY_INLINE float2 SkyDirectionToUv(float3 d)
{
    const float y = d.y < -1.f ? -1.f : (d.y > 1.f ? 1.f : d.y);
    return float2(SkyAtan2(d.x, -d.z) * (0.5f / 3.14159265f) + 0.5f, SkyAcos(y) * (1.f / 3.14159265f));
}

SKY_INLINE float3 SkyUvToDirection(float2 uv)
{
    const float phi = (uv.x - 0.5f) * 6.28318531f;
    const float theta = uv.y * 3.14159265f;
    const float s = SkySin(theta);
    return float3(s * SkySin(phi), SkyCos(theta), -s * SkyCos(phi));
}

// A direction drawn evenly (in u and v) within one cell of the table at `uv`: its chance per
// steradian, given the cell. (A cell covers 1 / SKY_PDF_SIZE^2 of the map, which covers 2 pi x pi of
// longitude and latitude; a steradian there is sin(latitude from the pole) of it.)
SKY_INLINE float SkyCellSolidAnglePdf(float2 uv)
{
    const float s = SkySin(uv.y * 3.14159265f);
    return float(SKY_PDF_SIZE * SKY_PDF_SIZE) / (2.f * 3.14159265f * 3.14159265f * (s > 1e-4f ? s : 1e-4f));
}

#undef SKY_INLINE

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_SKY_PARAMETERS_H
