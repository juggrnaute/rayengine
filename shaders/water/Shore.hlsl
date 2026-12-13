// RayEngine - the shore map (water realism R4a; water/Shore.h): how deep the water is round the
// camera and how long a wave crest takes from each point to the nearest shore.
//   Depth (with the crest speed there): rays straight down through the scene (anything solid: terrain, rocks; the water itself,
//     see-through, is passed through) give the depth below the water's level (negative: land, or a
//     rock standing out of the water); the travel times kept from the map before where it overlaps.
//   Relax: one step of the travel times (each the least of its neighbours' plus the time to cross to
//     them at the crest speed there); a few a frame, so they spread out from the shore over frames.
//   Finish: the map the water shaders read (surface/Ocean.hlsli): depth, travel time, and the way
//     crests travel (towards the shore, down the travel time's slope), filterable.
// Copyright (c) 2026 RayEngine contributors.

#pragma pack_matrix(row_major)

#include <donut/shaders/binding_helpers.hlsli>
#include "water/Shore.h"
#include "water/WaterBed.hlsli"

struct ShorePassConstants
{
    float2 origin;          // the still water's x, z at the map's corner, this frame
    float2 previousOrigin;  // the map before's (when the map moved: travel times kept where they overlap)
    float waterLevel;       // metres: the water's height
    float omega;            // the swell's turning rate (radians a second)
    uint fresh;             // 1: nothing to keep from before
    float pad;
};

VK_PUSH_CONSTANT ConstantBuffer<ShorePassConstants> g_Shore : register(b0);

Texture2D<float4> t_Map : register(t0);                       // the map before (Depth), the last step (Relax, Finish)
RaytracingAccelerationStructure t_SceneBVH : register(t1);
#ifdef SPIRV
#define SHORE_FORMAT(f) [[vk::image_format(f)]]
#else
#define SHORE_FORMAT(f)
#endif
SHORE_FORMAT("rgba32f") RWTexture2D<float4> u_Map : register(u0);       // depth, travel time (Depth, Relax)
SHORE_FORMAT("rgba16f") RWTexture2D<float4> u_Shaders : register(u1);   // depth, travel time, the way crests go (Finish)

static const float c_Cell = SHORE_AREA / float(SHORE_N);

[numthreads(8, 8, 1)]
void Depth(uint2 texel : SV_DispatchThreadID)
{
    if (any(texel >= uint2(SHORE_N, SHORE_N)))
        return;
    const float2 p = g_Shore.origin + (float2(texel) + 0.5) * c_Cell;
    // (Passing what hangs over the water in the open air: WaterBedHeight.)
    const float depth = g_Shore.waterLevel - WaterBedHeight(t_SceneBVH, p, g_Shore.waterLevel);
    float travel = SHORE_FAR;
    if (depth <= 0.0)
        travel = 0.0;
    else if (g_Shore.fresh == 0u)
    {
        // (Kept only where it was water before too: where something solid has moved away, the old
        // shore there mustn't stay.)
        const int2 before = int2(floor((p - g_Shore.previousOrigin) / c_Cell));
        if (all(before >= 0) && all(before < SHORE_N))
        {
            const float4 old = t_Map.Load(int3(before, 0));
            if (old.r > 0.0)
                travel = old.g;
        }
    }
    // The crest speed here, once (the relaxation's steps then only add up times).
    u_Map[texel] = float4(depth, travel, ShoreCrestSpeed(g_Shore.omega, depth), 0.0);
}

[numthreads(8, 8, 1)]
void Relax(uint2 texel : SV_DispatchThreadID)
{
    if (any(texel >= uint2(SHORE_N, SHORE_N)))
        return;
    const float4 here = t_Map.Load(int3(texel, 0));
    float travel = here.g;
    if (here.r > 0.0)
    {
        // The wave front's arrival from the four neighbours (ShoreArrival: round, smooth fronts).
        const int2 t = int2(texel);
        const float left = t.x > 0 ? t_Map.Load(int3(t - int2(1, 0), 0)).g : SHORE_FAR;
        const float right = t.x < SHORE_N - 1 ? t_Map.Load(int3(t + int2(1, 0), 0)).g : SHORE_FAR;
        const float down = t.y > 0 ? t_Map.Load(int3(t - int2(0, 1), 0)).g : SHORE_FAR;
        const float up = t.y < SHORE_N - 1 ? t_Map.Load(int3(t + int2(0, 1), 0)).g : SHORE_FAR;
        travel = min(travel, ShoreArrival(min(left, right), min(down, up), c_Cell / max(here.b, 0.05)));
    }
    else
        travel = 0.0;
    u_Map[texel] = float4(here.r, travel, here.b, 0.0);
}

[numthreads(8, 8, 1)]
void Finish(uint2 texel : SV_DispatchThreadID)
{
    if (any(texel >= uint2(SHORE_N, SHORE_N)))
        return;
    const float4 here = t_Map.Load(int3(texel, 0));
    // The way crests travel: down the travel time's slope (from its neighbours that have one).
    float2 slope = 0.0;
    if (here.g > 0.0 && here.g < SHORE_FAR)
    {
        const int2 t = int2(texel);
        const float left = t_Map.Load(int3(max(t - int2(1, 0), 0), 0)).g;
        const float right = t_Map.Load(int3(min(t + int2(1, 0), SHORE_N - 1), 0)).g;
        const float down = t_Map.Load(int3(max(t - int2(0, 1), 0), 0)).g;
        const float up = t_Map.Load(int3(min(t + int2(0, 1), SHORE_N - 1), 0)).g;
        const bool l = left < SHORE_FAR, r = right < SHORE_FAR, d = down < SHORE_FAR, u = up < SHORE_FAR;
        const float dx = l && r ? (right - left) * 0.5 : (l ? here.g - left : (r ? right - here.g : 0.0));
        const float dz = d && u ? (up - down) * 0.5 : (d ? here.g - down : (u ? up - here.g : 0.0));
        slope = float2(dx, dz);
    }
    // (No shore found from here yet: no way and no time, so the shaders, blending texels, fade the
    // shore's waves out towards it rather than reading a huge time: ShoreFromSample.)
    const bool found = here.g < SHORE_FAR && dot(slope, slope) > 1e-12;
    if (!found)
    {
        u_Shaders[texel] = float4(here.r, 0.0, 0.0, 0.0);
        return;
    }
    // Near where crests heading for two shores meet (a ridge in the travel time), the shore's waves
    // fade out (the open sea's come back), so the water either side doesn't move apart and fold:
    // the sharpest ridge along four lines through the texel (ShoreRidge).
    float ridge = 0.0;
    const int2 lines[4] = { int2(1, 0), int2(0, 1), int2(1, 1), int2(1, -1) };
    [unroll]
    for (int i = 0; i < 4; ++i)
    {
        const int2 step = lines[i] * SHORE_RIDGE_RADIUS;
        const int2 a = int2(texel) - step, b = int2(texel) + step;
        if (any(min(a, b) < 1) || any(max(a, b) >= SHORE_N - 1))
            continue;
        float time[2];
        float2 gradient[2];
        bool unknown = false;
        [unroll]
        for (int e = 0; e < 2; ++e)
        {
            const int2 c = e == 0 ? a : b;
            time[e] = t_Map.Load(int3(c, 0)).g;
            const float l = t_Map.Load(int3(c - int2(1, 0), 0)).g, r = t_Map.Load(int3(c + int2(1, 0), 0)).g;
            const float d = t_Map.Load(int3(c - int2(0, 1), 0)).g, u = t_Map.Load(int3(c + int2(0, 1), 0)).g;
            unknown = unknown || max(max(time[e], l), max(r, max(d, u))) >= SHORE_FAR;
            gradient[e] = 0.5 * float2(r - l, u - d);
        }
        if (unknown)
            continue;
        const float2 way = float2(lines[i]);
        const float2 along = way / length(way);
        const float shareA = dot(gradient[0], along) / max(length(gradient[0]), 1e-6);
        const float shareB = dot(gradient[1], along) / max(length(gradient[1]), 1e-6);
        ridge = max(ridge, ShoreRidge(time[0], time[1], dot(gradient[0], way), dot(gradient[1], way), shareA, shareB, SHORE_RIDGE_RADIUS));
    }
    // How sure: the way's length, from a half (none) to a whole (ShoreFromSample); the time scaled
    // with it, so blending texels and dividing by the way's length gives the time back.
    const float sure = 0.5 + 0.5 * ShoreConfidence(ridge);
    u_Shaders[texel] = float4(here.r, here.g * sure, -normalize(slope) * sure);
}
