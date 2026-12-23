// RayEngine - froxel fog, pass 1 of 3 (step F2): for every cell of the grid, the light arriving
// there this frame, as S0 and S1 (FogInScattered: how much, and from which way). A few lights are drawn from the renderer's
// light list (every emissive triangle), one is kept in proportion to how much light it could bring
// (resampling, as the lighting does for pixels), and one shadow ray through the scene's TLAS says whether
// it gets through. Several such samples per cell per frame, each at its own point of the cell
// (spread evenly over frames), averaged: this frame's raw light, with how many rays got through.
// The light is dimmed by the fog between it and the cell (step F3: the reference path tracer showed
// the fog about half again too bright without it). Neither the camera's direction nor the fog's
// Albedo and Anisotropy enter: those are applied by FogIntegrate.
// FogAccumulate then softens it with its neighbours' and blends it with last frame's result.
// Copyright (c) 2026 RayEngine contributors.
// [Runs] surfaces

#include "fog/FogCommon.hlsli"
// The scene, for Cutout surfaces' holes (step S4a): this pass declares the BVH itself, and its own
// bindings use t1 to t8 and s0.
#define SCENE_ACCESS_OWN_BVH
#define SCENE_INSTANCES_REGISTER t9
#define SCENE_GEOMETRY_REGISTER t10
#define SCENE_SAMPLER_REGISTER s1
#include "SceneAccess.hlsli"
#include "Sun.hlsli"
#include "LocalLights.h"
#include "SkyParameters.h"
#include "fog/FogSky.hlsli"   // (FOG_SKY_LOWEST)

// The sky with its clouds (the environment map SkyPass makes), for SampleSky.
Texture2D<float4> t_SkyEnvironment : register(t12);

// One sample of the light arriving at `position`: candidates drawn mostly by power (a light in
// proportion to its brightness times its area, a quarter of them uniformly: PickLightMixed, F4b;
// then a point on it), one kept in proportion to the light it could bring here unshadowed, then a shadow ray.
// Unbiased: the kept light over its target, times the candidates' average weight. `direction`: the
// way it comes from. (No phase function here: which way the camera looks is applied later, by
// FogIntegrate, so the grid's light doesn't depend on it.)
float3 SampleLight(float3 position, inout uint rng, inout float through, out float3 direction)
{
    direction = 0.0;
    float weightSum = 0.0;
    float3 chosenPoint = 0.0;
    float3 chosenRadiance = 0.0;
    float chosenTarget = 0.0;
    for (uint i = 0; i < g_Fog.candidates; ++i)
    {
        const LightPick pick = PickLightMixed(t_LightCdf, g_Fog.lightCount, FogRandom(rng), LIGHT_PICK_UNIFORM_SHARE);
        const TriangleLight light = t_Lights[pick.index];
        float2 b = float2(FogRandom(rng), FogRandom(rng));
        float3 p;
        float3 radiance;
        float target;
        float weight;
        if (light.pad0 == LIGHT_TYPE_SPHERE)
        {
            // A Point or Spot light (lights and sky L2): to the fog, a point at its centre whose light
            // stops growing inside its Radius (SphereLightFogIrradiance). "radiance" here is what
            // arrives (irradiance); nothing to draw on it, so its weight is it over its pick's chance.
            p = light.base;
            radiance = SphereLightFogIrradiance(light, position);
            target = FogLuminance(radiance);
            weight = pick.probability > 0.0 ? target / pick.probability : 0.0;
        }
        else
        {
            if (b.x + b.y > 1.0)
                b = 1.0 - b;
            p = light.base + b.x * light.edge1 + b.y * light.edge2;
            const float3 n = cross(light.edge1, light.edge2);
            const float doubleArea = length(n);
            const float3 toLight = p - position;
            const float distance2 = max(dot(toLight, toLight), 1e-4);
            const float3 wi = toLight * rsqrt(distance2);
            const float cosLight = doubleArea > 0.0 ? abs(dot(n, wi)) / doubleArea : 0.0;   // emitters shine from both sides
            radiance = light.radiance;
            target = FogLuminance(radiance) * cosLight / distance2;
            // Divided by the chance of drawing it: the light's, over its area.
            weight = pick.probability > 0.0 ? target * 0.5 * doubleArea / pick.probability : 0.0;
        }
        if (!(weight > 0.0))
            continue;
        weightSum += weight;
        if (FogRandom(rng) * weightSum < weight)
        {
            chosenPoint = p;
            chosenRadiance = radiance;
            chosenTarget = target;
        }
    }
    if (!(chosenTarget > 0.0))
        return 0.0;
    // Does the light get through? (Back faces block too: the TLAS doesn't cull, so a point inside a
    // wall stays dark.)
    const float3 toLight = chosenPoint - position;
    const float distance = max(length(toLight), 1e-6);   // (right at a Point light's centre: no ray to speak of)
    const float3 towards = length(toLight) > 1e-6 ? toLight / distance : float3(0, 1, 0);
    // (Through Cutout surfaces' holes, and through smooth glass, tinted: shafts through windows.)
    const float3 glass = TraceTransmittance(position, towards, distance * 0.999, true);   // stop short of the light's own surface (leaf edges from the micromaps: soft light)
    if (!any(glass > 0.0))
        return 0.0;
    through += 1.0;
    direction = towards;
    const float dimmed = FogTransmittanceShaded(position, direction, distance)   // by the fog on the way
        * SmokeTransmittance(position, direction, distance);                         // and the smoke (P3)
    return chosenRadiance * glass / FogLuminance(chosenRadiance) * (weightSum / float(g_Fog.candidates)) * dimmed;
}

// The sun's light arriving at `position` (lights and sky L1): a direction to a point of its disc,
// a shadow ray (through glass, tinted), the fog's transmittance towards it (over 10 km, as the
// sky is taken). Unbiased: its light over the direction's pdf is its irradiance.
float3 SampleSun(float3 position, inout uint rng)
{
    const float3 dir = SampleSunDirection(g_Fog.sun, float2(FogRandom(rng), FogRandom(rng)));
    const float3 glass = TraceTransmittance(position, dir, SUN_DISTANCE, true);   // (leaf edges from the micromaps: fog light is soft)
    if (!any(glass > 0.0))
        return 0.0;
    return g_Fog.sun.irradiance * glass * FogTransmittanceShaded(position, dir, 1.0e4)   // (10 km: as the sky)
        * CloudSunTransmittance(position, dir)   // (the clouds' shadow: K4a)
        * SmokeTransmittance(position, dir, 1.0e4);   // (the smoke's: P3)
}

// The sky's light, the way it was before 2026-11-13 (View > Debug > Measurements > Fog Sky Light,
// Single Bounce: skyLight 2): a direction drawn evenly over the upper half of the sky, a shadow ray that
// way (through glass, tinted), the sky there, dimmed by all the fog on the way. Thick fog came out far
// darker than the reference and than past Max Distance (2026-11-13: "its almost like there's no
// fog before the line").
float3 SampleSky(float3 position, inout uint rng, out float3 direction)
{
    const float y = FogRandom(rng);
    const float phi = 6.28318531 * FogRandom(rng);
    const float across = sqrt(max(1.0 - y * y, 0.0));
    direction = float3(across * cos(phi), y, across * sin(phi));
    const float3 glass = TraceTransmittance(position, direction, 1.0e4, true);
    if (!any(glass > 0.0))
        return 0.0;
    const float3 sky = t_SkyEnvironment.SampleLevel(s_Linear, SkyDirectionToUv(direction), 0).rgb;
    return max(sky, 0.0) * 6.28318531 * glass * FogTransmittanceShaded(position, direction, 1.0e4)
        * SmokeTransmittance(position, direction, 1.0e4);
}

// The sky's light per ray, all round (#392, 2026-11-13; View > Debug > Measurements > Fog Sky Light, Per
// Ray: skyLight 3): a direction drawn evenly over the whole sphere (from below, the sky just above the
// horizon the same way round), a shadow ray up, dimmed by what the fog absorbs. Right in brightness, but
// its one ray a sample was grain, worst in spray (2026-11-13).
float3 SampleSkyAllRound(float3 position, inout uint rng, out float3 direction)
{
    const float y = 2.0 * FogRandom(rng) - 1.0;
    const float phi = 6.28318531 * FogRandom(rng);
    const float across = sqrt(max(1.0 - y * y, 0.0));
    direction = float3(across * cos(phi), y, across * sin(phi));
    const float3 up = float3(direction.x, abs(direction.y), direction.z);
    const float3 glass = TraceTransmittance(position, up, 1.0e4, true);
    if (!any(glass > 0.0))
        return 0.0;
    const float3 look = direction.y >= FOG_SKY_LOWEST ? direction
        : normalize(float3(across > 1e-4 ? direction.x / across : 1.0, FOG_SKY_LOWEST, across > 1e-4 ? direction.z / across : 0.0));
    const float3 sky = t_SkyEnvironment.SampleLevel(s_Linear, SkyDirectionToUv(look), 0).rgb;
    const float3 absorbed = exp(-FogOpticalDepth(g_Fog.fog, position, up, 1.0e4) * max(1.0 - g_Fog.fog.albedo, 0.0));
    return max(sky, 0.0) * 12.5663706 * glass * absorbed * SmokeTransmittance(position, up, 1.0e4);
}

// How much of the sky `position` sees (2026-11-13, skyLight 1): one shadow ray to a direction drawn evenly
// over the upper half of the sky, 1 if it gets there (glass lets its light through, smoke dims it), 0 if
// something's in the way. The sky's own light is worked out without rays (fog/FogSky.hlsli, in
// FogIntegrate), so only this is noisy, and it changes slowly (trees, roofs, caves): FogAccumulate keeps
// it over more frames than the light.
float SkySeen(float3 position, inout uint rng)
{
    const float y = FogRandom(rng);
    const float phi = 6.28318531 * FogRandom(rng);
    const float across = sqrt(max(1.0 - y * y, 0.0));
    const float3 direction = float3(across * cos(phi), y, across * sin(phi));
    const float3 glass = TraceTransmittance(position, direction, 1.0e4, true);
    if (!any(glass > 0.0))
        return 0.0;
    return dot(glass, 1.0 / 3.0) * SmokeTransmittance(position, direction, 1.0e4);
}

[numthreads(FOG_GROUP_XYZ, FOG_GROUP_XYZ, FOG_GROUP_XYZ)]
void main(uint3 cell : SV_DispatchThreadID)
{
    if (any(cell >= g_Fog.gridSize))
        return;

    // Not lit (F4e): cells behind every surface this column and those beside it show (nobody sees
    // them), and cells with almost no fog (above Maximum Height). Marked, so the next passes leave
    // them out.
    const float slices = float(g_Fog.gridSize.z);
    float ownFarthest = slices + 1.0;   // (a slice coordinate: beyond the grid, everything shows)
    bool skip = false;
    if (g_Fog.skipHidden != 0)
    {
        const float2 farthest = t_TileDepth[cell.xy];
        ownFarthest = FogDepthToSlice(farthest.x, g_Fog.fog.maxDistance, slices) + (farthest.x >= g_Fog.fog.maxDistance ? 1.0 : 0.0);
        const float nearFarthest = FogDepthToSlice(farthest.y, g_Fog.fog.maxDistance, slices) + (farthest.y >= g_Fog.fog.maxDistance ? slices : 0.0);
        skip = FogCellHidden(float(cell.z), nearFarthest);
    }
    if (!skip)
    {
        float most = 0.0, spray = 0.0;
        for (uint c = 0; c < 8; ++c)
        {
            const float3 corner = GridToWorld(float3(cell) + float3(float(c & 1u), float((c >> 1) & 1u), float(c >> 2)));
            most = max(most, FogDensityAt(g_Fog.fog, corner.y));
            if (g_Fog.sprayOn != 0u)
                spray = max(spray, SprayAt(corner));
        }
        // (A cell runs metres deep along the view, the spray's cells half a metre: down its middle too,
        // so a puff between its corners isn't missed.)
        if (g_Fog.sprayOn != 0u)
            for (uint m = 0; m <= 8u; ++m)
                spray = max(spray, SprayAt(GridToWorld(float3(cell) + float3(0.5, 0.5, float(m) / 8.0))));
        // (Spray over the surf, R5: lit where there's any, with the fog or without.)
        skip = most <= g_Fog.fog.density * FOG_EMPTY_FRACTION && spray < 1e-4;
        // (A Shader of the Fog's own: what it says of the cell, wherever the even fog is.)
        if (g_Fog.fog.shaded != 0u)
            skip = t_FogShader[cell].a <= 1e-6 && spray < 1e-4;
        // (Lit particles in it, P2a: lit, with the fog or without.)
        if (skip && g_Fog.particlesOn != 0u && t_ParticleCells[cell] != 0u)
            skip = false;
        // (Smoke in it, P3: lit, with the fog or without. Its volume's cells are much smaller than a
        // far cell: looked for at the corners, through the middle and across it.)
        // (A Volume in it: the same.)
        if (skip && (g_Fog.smokeOn | g_Fog.volumeCount) != 0u)
        {
            float3 low = 1e30, high = -1e30;
            for (uint c2 = 0; c2 < 8; ++c2)
            {
                const float3 corner = GridToWorld(float3(cell) + float3(float(c2 & 1u), float((c2 >> 1) & 1u), float(c2 >> 2)));
                low = min(low, corner);
                high = max(high, corner);
            }
            if (SmokeBoxMeets(low, high))
                for (uint m2 = 0; m2 < 27u && skip; ++m2)
                {
                    const float3 at = float3(float(m2 % 3u), float((m2 / 3u) % 3u), float(m2 / 9u)) * 0.5;
                    if (SmokeDensityAt(GridToWorld(float3(cell) + at)) > 1e-4)
                        skip = false;
                }
            if (skip)
                skip = !VolumesInCell(cell, low, high);
        }
    }
    if (skip)
    {
        u_Scatter[cell] = float4(0.0, 0.0, 0.0, FOG_SKIPPED);
        u_Scatter1[cell] = 0.0;
        return;
    }

    const uint cellIndex = cell.x + g_Fog.gridSize.x * (cell.y + g_Fog.gridSize.y * cell.z);
    uint rng = FogHash(cellIndex) ^ FogHash(g_Fog.frameIndex * 0x9e3779b9u + 1u);
    // The cell's fixed shift of the jitter sequence (the same every frame).
    uint cellRng = FogHash(cellIndex ^ 0x68bc21ebu);
    const float3 cellOffset = float3(FogRandom(cellRng), FogRandom(cellRng), FogRandom(cellRng));

    // The light arriving at points spread over the cell, different ones each frame.
    float3 s0 = 0.0;
    float3 s1 = 0.0;
    float through = 0.0;   // shadow rays that got through
    float seen = 0.0;      // the sky's share each sample saw (skyLight 1)
    const bool sun = SunEnabled(g_Fog.sun);
    const bool skyLight = g_Fog.skyLight != 0u;
    if (g_Fog.lightCount > 0 || sun || skyLight)
    {
        for (uint s = 0; s < g_Fog.samples; ++s)
        {
            const float3 jitter = FogJitter(g_Fog.frameIndex * g_Fog.samples + s, cellOffset);
            float3 at = float3(cell) + jitter;
            at.z = FogSampleSlice(float(cell.z), jitter.z, ownFarthest);   // in front of this column's farthest surface (F4e)
            const float3 position = GridToWorld(at);
            const float3 before = s0;
            float sky = 0.0;
            if (g_Fog.lightCount > 0)
            {
                float3 direction;
                const float3 light = SampleLight(position, rng, through, direction);
                s0 += light;
                s1 += FogLuminance(light) * direction;
            }
            if (sun)
            {
                // The sun too, each sample (its own shadow ray): light shafts from the sun.
                const float3 light = SampleSun(position, rng);
                s0 += light;
                s1 += FogLuminance(light) * g_Fog.sun.direction;
            }
            if (skyLight && g_Fog.skyLight >= 2u)
            {
                // The sky too, each sample (its own shadow ray): as before 2026-11-13 (2), or as #392 (3).
                float3 direction;
                const float3 light = g_Fog.skyLight == 3u ? SampleSkyAllRound(position, rng, direction) : SampleSky(position, rng, direction);
                s0 += light;
                s1 += FogLuminance(light) * direction;
            }
            else if (skyLight)
                sky = SkySeen(position, rng);   // (how much of the sky it sees: its own shadow ray)
            // (In a Volume, light scatters on and on: that much more arrives, from all round, so s1 stays. Its share of the sky
            // can pass 1 for it.)
            if (g_Fog.volumeCount != 0u)
            {
                const float3 again = VolumesScatteredAgain(g_Fog.volumeCount, position, float2(FogRandom(rng), FogRandom(rng)));
                s0 = before + (s0 - before) * again;
                sky *= FogLuminance(again);
            }
            seen += sky;
        }
        s0 /= float(max(g_Fog.samples, 1u));
        s1 /= float(max(g_Fog.samples, 1u));
        seen /= float(max(g_Fog.samples, 1u));
    }

    // Never more than half precision holds (it would turn into infinity), never NaN.
    s0 = any(isnan(s0)) ? 0.0 : min(s0, 30000.0);
    s1 = any(isnan(s1)) ? 0.0 : clamp(s1, -30000.0, 30000.0);
    u_Scatter[cell] = float4(s0, through);
    u_Scatter1[cell] = float4(s1, seen);   // (w: the share of the sky it sees, FogIntegrate's sky light)
}
