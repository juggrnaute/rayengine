// RayEngine - froxel fog, pass 3 of 3 (step F2): along each column of the grid, front to back,
// the light each cell scatters towards the camera (FogInScattered, with this frame's view, Albedo
// and Anisotropy: none of them is in the grids), gathered with the transmittance up to each slice's far
// side, so the composite needs one lookup per pixel. Each slice's light is integrated over its thickness with the fog thinning the
// light along the way (the energy-conserving form from Frostbite's volumetrics, Hillaire 2015).
// Copyright (c) 2026 RayEngine contributors.

#include "fog/FogCommon.hlsli"
#include "fog/FogSky.hlsli"

// The sky's average all round and which way it leans (FogSky.hlsli: the sky's light, worked out here).
Texture2D<float4> t_SkyAverage : register(t18);

// FOG_DEBUG_SPIKES: the column's cell that stands out most from its 26 neighbours' average (this
// frame's raw light), written for the whole column as a colour (brightness: how many times the
// average, 1x black to 1000x full; hue: its depth, near red through green to far blue; alone in the
// dark: magenta) and recorded for FogSpikeReduce, which keeps the one furthest over
// FOG_SPIKE_RATIO times the average in light (the one that would show most).
void ShowSpikes(uint2 column)
{
    FogSpike best = (FogSpike)0;
    for (uint slice = 0; slice < g_Fog.gridSize.z; ++slice)
    {
        const uint3 cell = uint3(column, slice);
        const float4 raw = t_Scatter[cell];
        const float lum = FogLuminance(raw.rgb);
        if (!(lum > 0.0))
            continue;
        float othersMax = 0.0;
        float othersSum = 0.0;
        for (uint i = 0; i < 27; ++i)
        {
            if (i == 13)
                continue;   // itself
            const int3 offset = int3(int(i % 3u) - 1, int((i / 3u) % 3u) - 1, int(i / 9u) - 1);
            const int3 at = clamp(int3(cell) + offset, int3(0, 0, 0), int3(g_Fog.gridSize) - 1);
            if (all(at == int3(cell)))
                continue;   // an edge cell standing in for a missing one
            const float other = FogLuminance(t_Scatter[uint3(at)].rgb);
            othersMax = max(othersMax, other);
            othersSum += other;
        }
        const float othersMean = othersSum / 26.0;
        const float ratio = othersMean > 0.0 ? lum / othersMean : 1e6;
        const float excess = lum - FOG_SPIKE_RATIO * othersMean;   // how far over a few times the average
        if (excess > best.excess)
        {
            best.excess = excess;
            best.ratio = ratio;
            best.luminance = lum;
            best.othersMax = othersMax;
            best.othersMean = othersMean;
            best.through = raw.a;
            best.cell = cell;
            best.position = GridToWorld(float3(cell) + 0.5);
            best.sigmaT = FogDensityAt(g_Fog.fog, best.position.y);
            best.distance = length(best.position - g_Fog.camera.position);
        }
    }
    u_Spikes[column.x + column.y * g_Fog.gridSize.x] = best;

    float3 colour = 0.0;
    if (best.ratio >= 1e6)
        colour = float3(1.0, 0.0, 1.0);
    else if (best.ratio > 1.0)
    {
        const float t = float(best.cell.z) / float(g_Fog.gridSize.z - 1);
        const float3 hue = saturate(float3(1.0 - 2.0 * t, 1.0 - abs(2.0 * t - 1.0), 2.0 * t - 1.0));
        colour = hue * saturate(log10(best.ratio) / 3.0);
    }
    for (uint slice = 0; slice < g_Fog.gridSize.z; ++slice)
        u_Integrated[uint3(column, slice)] = float4(colour, 1.0);
}

[numthreads(FOG_GROUP_XY, FOG_GROUP_XY, 1)]
void main(uint2 column : SV_DispatchThreadID)
{
    if (any(column >= g_Fog.gridSize.xy))
        return;
    if (g_Fog.debugMode == FOG_DEBUG_SPIKES)
    {
        ShowSpikes(column);
        return;
    }
    const CameraConstants cam = g_Fog.camera;
    const float3 dir = CameraDirection(cam, (float2(column) + 0.5) / float2(g_Fog.gridSize.xy));
    const float lengthPerDepth = 1.0 / max(dot(dir, cam.forward), 1e-3);   // metres along the ray per metre of depth

    // The sky's light along this column (FogSky.hlsli): the same for every cell in it but for the share
    // of the sky each sees (FogLight's rays) and what the fog over it absorbs. As past Max Distance.
    const bool skyHere = g_Fog.skyLight == 1u;
    const float3 skyLight = skyHere ? FogSkyRadiance(t_SkyAverage, dir, g_Fog.fog.anisotropy) : 0.0;

    float3 gathered = 0.0;
    float transmittance = 1.0;
    for (uint slice = 0; slice < g_Fog.gridSize.z; ++slice)
    {
        const float thickness = (FogSliceDepth(float(slice + 1), g_Fog.fog.maxDistance, float(g_Fog.gridSize.z)) - FogSliceDepth(float(slice), g_Fog.fog.maxDistance, float(g_Fog.gridSize.z)))
            * lengthPerDepth;
        // The fog's thickness here, and the light it scatters towards the camera: the light
        // arriving (S0, S1) through the phase function for this frame's view, times the
        // scattering (extinction x albedo).
        const float3 centre = GridToWorld(float3(column, slice) + 0.5);
        float fogSigma = FogDensityAt(g_Fog.fog, centre.y);
        float3 fogColor = g_Fog.fog.albedo;
        float3 fogGlow = 0.0;
        if (g_Fog.fog.shaded != 0u)
        {
            // (A Shader of the Fog's own: what it says of this cell, FogVolume.hlsl.)
            const float4 shaded = t_FogShader[uint3(column, slice)];
            fogSigma = shaded.a;
            fogColor = shaded.rgb;
            fogGlow = t_FogGlow[uint3(column, slice)].rgb;
        }
        const float3 s0 = t_Scatter[uint3(column, slice)].rgb;
        const float4 s1w = t_Scatter1[uint3(column, slice)];
        const float3 s1 = s1w.xyz;
        const float3 sky = skyHere && t_Scatter[uint3(column, slice)].a > 0.5 * FOG_SKIPPED ? skyLight * max(s1w.w, 0.0) * FogSkyKept(g_Fog.fog, centre) : 0.0;
        float3 scattered = (FogInScattered(s0, s1, -dir, g_Fog.fog.anisotropy) + sky) * fogSigma * fogColor + fogGlow;
        // Spray over the surf (R5): its own whiteness and forward glow (water drops), the same light.
        // (None where the light pass skipped the cell: unlit, it would only darken.)
        const float spray = t_Scatter[uint3(column, slice)].a > 0.5 * FOG_SKIPPED ? SprayAt(centre) : 0.0;
        if (spray > 0.0)
            scattered += (FogInScattered(s0, s1, -dir, SPRAY_ANISOTROPY) + sky) * spray * SPRAY_ALBEDO;
        // (Smoke, P3, isn't added here: the composite marches each pixel's ray through its finer volume,
        // FogOverPixel.hlsli, lit from this grid. The grid only lights the cells it's in.)
        const float sigmaT = fogSigma + spray;
        const float through = exp(-sigmaT * thickness);
        gathered += transmittance * (sigmaT > 1e-6 ? scattered * (1.0 - through) / sigmaT : scattered * thickness);
        transmittance *= through;
        u_Integrated[uint3(column, slice)] = float4(gathered, transmittance);
    }
}
