// RayEngine - froxel fog, pass 2 of 3 (step F2): this frame's raw light per cell (FogLight),
// softened with its neighbours' (a 3 x 3 x 3 tent, FogBlurWeight), then blended with last frame's
// result for the same place in the world. Both grids (S0 and S1, FogInScattered) alike.
//
// The softening comes before the blend so the few shadow rays per cell average over 27 cells
// each frame, not over one cell for a dozen frames (which would show as blobs). Past the grid's
// edges there are no cells: those taps are left out and the rest weighted up.
//
// Last frame's result is read with a Catmull-Rom filter, not a plain trilinear one: as the camera
// moves, the cells never land exactly on last frame's, and a trilinear read blurs the fog a little
// every frame, which over a dozen frames shows as smearing (2026-10-13: ghosting; measured
// with tools/fogsim). The result is kept within the 8 nearest cells' range (no overshoot).
// Copyright (c) 2026 RayEngine contributors.

#include "fog/FogCommon.hlsli"

// Catmull-Rom on each axis, as 27 trilinear reads (the middle two of each axis's four taps
// merged into one read between them), kept within the 8 nearest cells' range.
void SampleHistory(float3 uvw, out float4 s0, out float4 s1)
{
    const float3 size = float3(g_Fog.gridSize);
    const float3 f = uvw * size - 0.5;
    const float3 base = floor(f);
    const float3 t = f - base;
    const float3 t2 = t * t;
    const float3 t3 = t2 * t;
    const float3 w0 = -0.5 * t3 + t2 - 0.5 * t;
    const float3 w1 = 1.5 * t3 - 2.5 * t2 + 1.0;
    const float3 w2 = -1.5 * t3 + 2.0 * t2 + 0.5 * t;
    const float3 w3 = 0.5 * t3 - 0.5 * t2;
    const float3 w12 = w1 + w2;
    // Read positions (texel centres, then normalized) and weights per axis.
    const float3 p0 = (base - 1.0 + 0.5) / size;
    const float3 p12 = (base + w2 / max(w12, 1e-6) + 0.5) / size;
    const float3 p3 = (base + 2.0 + 0.5) / size;
    float3 pos[3] = { p0, p12, p3 };
    float3 wt[3] = { w0, w12, w3 };
    s0 = 0.0;
    s1 = 0.0;
    for (uint k = 0; k < 3; ++k)
        for (uint j = 0; j < 3; ++j)
            for (uint i = 0; i < 3; ++i)
            {
                const float3 at = float3(pos[i].x, pos[j].y, pos[k].z);
                const float weight = wt[i].x * wt[j].y * wt[k].z;
                s0 += weight * t_History.SampleLevel(s_Linear, at, 0);
                s1 += weight * t_History1.SampleLevel(s_Linear, at, 0);
            }
    // Within the 8 nearest cells' range.
    float4 lo0 = 1e30, hi0 = -1e30, lo1 = 1e30, hi1 = -1e30;
    for (uint c = 0; c < 8; ++c)
    {
        const int3 at = clamp(int3(base) + int3(c & 1u, (c >> 1) & 1u, c >> 2), int3(0, 0, 0), int3(g_Fog.gridSize) - 1);
        const float4 a = t_History[uint3(at)];
        const float4 b = t_History1[uint3(at)];
        lo0 = min(lo0, a); hi0 = max(hi0, a);
        lo1 = min(lo1, b); hi1 = max(hi1, b);
    }
    s0 = clamp(s0, lo0, hi0);
    s1 = clamp(s1, lo1, hi1);
    if (lo0.a < 0.0)
        s0.a = FOG_SKIPPED;   // one of them wasn't lit (F4e): no history here
}

[numthreads(FOG_GROUP_XYZ, FOG_GROUP_XYZ, FOG_GROUP_XYZ)]
void main(uint3 cell : SV_DispatchThreadID)
{
    if (any(cell >= g_Fog.gridSize))
        return;
    if (g_Fog.debugMode != FOG_DEBUG_NONE)
    {
        // The debug views: this frame's light as it is (the spikes view keeps the rays through).
        u_Scatter[cell] = t_Scatter[cell];
        u_Scatter1[cell] = t_Scatter1[cell];
        return;
    }

    // A cell not lit this frame (hidden, or no fog: FogLight, F4e) stays marked.
    if (t_Scatter[cell].a < 0.0)
    {
        u_Scatter[cell] = float4(0.0, 0.0, 0.0, FOG_SKIPPED);
        u_Scatter1[cell] = 0.0;
        return;
    }

    float4 s0 = 0.0;
    float4 s1 = 0.0;
    float weights = 0.0;
    float sum = 0.0;          // the raw cells' luminance, and its square: how noisy this frame is here (F4d)
    float sumSquares = 0.0;
    float taps = 0.0;
    for (uint i = 0; i < 27; ++i)
    {
        const int3 offset = int3(int(i % 3u) - 1, int((i / 3u) % 3u) - 1, int(i / 9u) - 1);
        const int3 at = int3(cell) + offset;
        if (any(at < 0) || any(at >= int3(g_Fog.gridSize)))
            continue;
        const float4 raw = t_Scatter[uint3(at)];
        if (raw.a < 0.0)
            continue;   // not lit (F4e): left out, as past the grid's edges
        const float weight = FogBlurWeight(offset.x, offset.y, offset.z);
        const float luminance = FogLuminance(raw.rgb);
        sum += luminance;
        sumSquares += luminance * luminance;
        taps += 1.0;
        s0 += weight * raw;
        s1 += weight * t_Scatter1[uint3(at)];
        weights += weight;
    }
    s0 /= weights;
    s1 /= weights;

    // Blended with last frame's light for the same place in the world (when it was in the grid).
    if (g_Fog.historyValid != 0)
    {
        const float3 previous = WorldToPrevGrid(GridToWorld(float3(cell) + 0.5));
        if (all(previous >= 0.0) && all(previous <= 1.0))
        {
            float4 h0, h1;
            SampleHistory(previous, h0, h1);
            if (h0.a >= 0.0)   // (else read from cells that weren't lit: this frame's alone)
            {
                // A moving light (F4d): the further last frame's light is from this frame's, beyond what
                // this frame's noise explains, the more of this frame is taken (FogHistoryAlpha). Only
                // while something in the scene moves: a lucky sample looks like movement too, and in a
                // still scene that showed as flicker (2026-10-13: "the light flicker is a lot
                // more noticeable than the moving light trail").
                float alpha = g_Fog.temporalAlpha;
                if (g_Fog.sceneMoving != 0)
                {
                    const float mean = sum / taps;
                    const float spread = FogSoftenedSpread(mean, sumSquares / taps);
                    const float zscore = abs(FogLuminance(h0.rgb) - FogLuminance(s0.rgb)) / max(spread, 1e-6 * max(mean, 1e-6));
                    alpha = FogHistoryAlpha(g_Fog.temporalAlpha, zscore);
                }
                s0 = lerp(h0, s0, alpha);
                // (The share of the sky a cell sees, in w, over about three times as many frames: it
                // changes only with what's round it, trees, roofs, caves, and its one ray a sample was
                // the fog's grain under trees; 2026-11-13.)
                const float seen = lerp(h1.w, s1.w, alpha * 0.3);
                s1 = lerp(h1, s1, alpha);
                s1.w = seen;
            }
        }
    }
    u_Scatter[cell] = s0;
    u_Scatter1[cell] = s1;
}
