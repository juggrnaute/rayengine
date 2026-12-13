// RayEngine - the sky's light on the height fog (2026-11-13), shared by the fog's grid (FogIntegrate),
// the fog past Max Distance (lighting/FogOverPixel's FogDistantLight), the smoke and the sharp particles,
// so near and far take it the same way: the sky's light all round through the fog's phase function (its
// average and which way it leans: smooth, no clouds printed on the fog), dimmed only by what
// the fog absorbs on its way down (1 - Albedo: what it scatters off the way mostly arrives anyway, by more
// scattering). The grid's rays only say how much of the sky a place sees (trees, roofs, caves): that
// changes slowly, so it is smoothed over more frames than light is, and the sky's light itself, worked
// out here, has no noise at all (2026-11-13: "there's definitely a lot more flicker, crawling grain
// as camera moves around"). HLSL only.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_FOG_SKY_HLSLI
#define RAY_FOG_SKY_HLSLI

#include "FogParameters.h"
#include "SkyParameters.h"

// The lowest the sky is looked up at for the fog (the sine of about 1 degree): below the horizon the sky
// map holds the planet's ground seen through the whole atmosphere, not the light round the fog
// (FogLight's per-ray sky, View > Debug > Measurements > Fog Sky Light, Per Ray).
#define FOG_SKY_LOWEST 0.02

// How much of the sky's light reaches `position` through the fog over it, of what the fog absorbs
// (1 - Albedo): averaged over the upper sky's heights (the way to the sky at height y above the horizon
// is 1 / y times the way straight up), at four of them. 1 without fog.
float3 FogSkyKept(FogConstants fog, float3 position)
{
    if (fog.enabled == 0)
        return 1.0;
    const float3 rate = FogOpticalDepth(fog, position, float3(0.0, 1.0, 0.0), 1.0e4) * max(1.0 - fog.albedo, 0.0);
    return 0.25 * (exp(-rate * 8.0) + exp(-rate * 2.6666667) + exp(-rate * 1.6) + exp(-rate * 1.1428571));
}

// The sky's light the fog sends towards the camera looking along `dir`, per unit of its scattering (before
// Albedo and the place's share of the sky): the sky's light all round through the fog's phase function at
// `anisotropy`, from the sky's average and which way it leans (`skyAverage`'s texels 0 to 3: Sky.hlsl's
// Average): the average, plus 3 g times the lean towards `dir` (the sky behind what's looked at, where
// forward scattering takes its light from). Smooth over the sky: a look at the sky behind printed its
// clouds onto the fog in front (2026-11-13: "those blotches look like clouds"). Never below a tenth
// of the average (the first-order lean can overshoot with strong forward scattering).
float3 FogSkyRadiance(Texture2D<float4> skyAverage, float3 dir, float anisotropy)
{
    const float3 average = max(skyAverage.Load(int3(0, 0, 0)).rgb, 0.0);
    const float3 leanX = skyAverage.Load(int3(1, 0, 0)).rgb;
    const float3 leanY = skyAverage.Load(int3(2, 0, 0)).rgb;
    const float3 leanZ = skyAverage.Load(int3(3, 0, 0)).rgb;
    const float3 lean = leanX * dir.x + leanY * dir.y + leanZ * dir.z;
    return max(average + 3.0 * clamp(anisotropy, -0.95, 0.95) * lean, 0.1 * average);
}

#endif
