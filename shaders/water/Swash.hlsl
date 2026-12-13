// RayEngine - the swash, every frame (water realism R4b; water/Swash.h): shallow water over the beach
// and shallows round the camera.
//   Bed: the bed under each cell (a ray straight down through the scene, passing the water itself),
//     and the water standing on it (kept from before where the grid overlaps; else still water).
//   Step, a few times a frame (the run-up solver, water/Swash.h's SwashCellStep): the water and its
//     momentum flow between neighbours by the shallow-water equations; out in deeper water, and at
//     the grid's edges, cells are held to the sea's surface and its water's motion (the shore's
//     waves, R4a), so the waves arriving run up the sand as bores.
//   Finish: the map the water shaders read (surface/Ocean.hlsli's OceanSwashAt): the water's surface
//     (from the sea's level), how deep it is, and how fast it flows (for the foam).
// Copyright (c) 2026 RayEngine contributors.

#pragma pack_matrix(row_major)

#include <donut/shaders/binding_helpers.hlsli>
#include "water/Swash.h"
#include "water/ShoreWaves.hlsli"
#include "water/WaterBed.hlsli"

struct SwashPassConstants
{
    float2 origin;          // the grid's corner (x, z), this frame
    float2 previousOrigin;  // the grid before's (when it moved: the water kept where they overlap)
    float2 shoreOrigin;     // the shore's swell (ShoreParameters), as the engine's block has it
    float2 shoreSwellWay;
    float waterLevel;       // the sea's level (metres)
    float dt;               // seconds a step
    float time;             // seconds (the shore's waves' moment)
    uint fresh;             // 1: nothing to keep from before
    float shoreOmega;
    float shoreAmplitude;
    uint shoreOn;           // 1: the shore map holds a map
    float breakingDepth;    // where the swell first breaks (ShoreBreakingDepth; 0 none): where the swash takes over (SwashHandover)
};

VK_PUSH_CONSTANT ConstantBuffer<SwashPassConstants> g_Swash : register(b0);

Texture2D<float4> t_State : register(t0);     // water, bed height, still water's depth
Texture2D<float4> t_Momentum : register(t1);  // the water's momentum (x, z: depth times velocity)
Texture2D<float4> t_Shore : register(t2);     // the shore map (ShorePass)
RaytracingAccelerationStructure t_SceneBVH : register(t3);
SamplerState s_Clamp : register(s0);
#ifdef SPIRV
#define SWASH_FORMAT(f) [[vk::image_format(f)]]
#else
#define SWASH_FORMAT(f)
#endif
SWASH_FORMAT("rgba32f") RWTexture2D<float4> u_State : register(u0);
SWASH_FORMAT("rgba32f") RWTexture2D<float4> u_Momentum : register(u1);
SWASH_FORMAT("rgba16f") RWTexture2D<float4> u_Shaders : register(u2);   // surface (from the sea's level), water, flow x, z
SWASH_FORMAT("r16f") RWTexture2D<float> u_Wet : register(u3);            // how wet the sand is (decision 0015: OceanWetness)

float2 CellPosition(uint2 cell)
{
    return g_Swash.origin + (float2(cell) + 0.5) * SWASH_CELL;
}

[numthreads(8, 8, 1)]
void Bed(uint2 cell : SV_DispatchThreadID)
{
    if (any(cell >= uint2(SWASH_N, SWASH_N)))
        return;
    const float2 p = CellPosition(cell);
    // (Passing what hangs over the water in the open air: WaterBedHeight.)
    // (The bed kept no deeper than SWASH_DEPTH_CAP under the sea: deeper water is held to the sea
    // anyway, and its fast waves would need shorter steps. `still` is the true depth.)
    const float ground = WaterBedHeight(t_SceneBVH, p, g_Swash.waterLevel);
    const float bed = max(ground, g_Swash.waterLevel - SWASH_DEPTH_CAP);
    const float still = g_Swash.waterLevel - ground;
    float4 momentum = 0.0;
    float4 old = 0.0;
    bool inOld = false;
    if (g_Swash.fresh == 0u)
    {
        // (The grid moves in whole cells: the cell that was here before.)
        const int2 before = int2(floor((p - g_Swash.previousOrigin) / SWASH_CELL));
        if (all(before >= 0) && all(before < SWASH_N))
        {
            old = t_State.Load(int3(before, 0));
            inOld = true;
            if (old.x > SWASH_DRY)
                momentum = t_Momentum.Load(int3(before, 0));   // (its motion kept with its water)
        }
    }
    const float depth = SwashKept(inOld, old.x, old.y, bed, g_Swash.waterLevel - bed);
    // (How wet the sand is kept with it, drying as before: SwashWetness.)
    u_State[cell] = float4(depth, bed, still, inOld ? old.w : 0.0);
    u_Momentum[cell] = momentum;
}

// The sea's surface over a cell held to it (SwashForcing above 0), and its water's motion (way: the
// crests' way to shore, its speed SwashWaveSpeed): the shore's waves there, or the still sea.
float SeaTarget(uint2 cell, float still, out float2 motion)
{
    float target = g_Swash.waterLevel;
    motion = 0.0;
    if (g_Swash.shoreOn != 0u)
    {
        ShoreParameters shore;
        shore.origin = g_Swash.shoreOrigin;
        shore.omega = g_Swash.shoreOmega;
        shore.amplitude = g_Swash.shoreAmplitude;
        shore.swellWay = g_Swash.shoreSwellWay;
        const float2 p = CellPosition(cell);
        const float2 uv = (p - shore.origin) / SHORE_AREA;
        const bool inside = all(uv >= 0.0) && all(uv <= 1.0);
        const ShoreHere s = ShoreFromSample(inside ? t_Shore.SampleLevel(s_Clamp, uv, 0) : 0.0, inside);
        float3 offset, fold;
        float2 slope;
        float breaking;
        ShoreWaves(s, shore, p, g_Swash.time, SWASH_CELL, offset, slope, fold, breaking);
        target += offset.y;
        if (s.shore)
            motion = s.way * SwashWaveSpeed(offset.y, still);
    }
    return target;
}

float CellEdge(uint2 cell)
{
    return float(min(min(cell.x, SWASH_N - 1 - cell.x), min(cell.y, SWASH_N - 1 - cell.y)));
}

SwashCell LoadCell(int2 c)
{
    const float4 state = t_State.Load(int3(c, 0));
    const float4 momentum = t_Momentum.Load(int3(c, 0));
    SwashCell k;
    k.h = state.x;
    k.hu = momentum.x;
    k.hv = momentum.y;
    k.bed = state.y;
    return k;
}

// The neighbour of the cell `c` (holding `here`) a step `way` over, or a wall beyond the grid's edge.
SwashCell Neighbour(SwashCell here, int2 c, int2 way)
{
    const int2 n = c + way;
    if (any(n < 0) || any(n >= SWASH_N))
        return SwashWall(here, way.x != 0);
    return LoadCell(n);
}

// The run-up solver's step (SwashCellStep), then the cells out in deeper water and at the edges held
// to the sea.
[numthreads(8, 8, 1)]
void Step(uint2 cell : SV_DispatchThreadID)
{
    if (any(cell >= uint2(SWASH_N, SWASH_N)))
        return;
    const int2 c = int2(cell);
    const float4 state = t_State.Load(int3(c, 0));
    const SwashCell here = LoadCell(c);
    const SwashCell left = Neighbour(here, c, int2(-1, 0));
    const SwashCell right = Neighbour(here, c, int2(1, 0));
    const SwashCell down = Neighbour(here, c, int2(0, -1));
    const SwashCell up = Neighbour(here, c, int2(0, 1));
    SwashCell next = SwashCellStep(here, left, right, down, up, g_Swash.dt, here.bed > g_Swash.waterLevel);
    const float forcing = SwashForcing(state.z, CellEdge(cell), g_Swash.breakingDepth);
    if (forcing > 0.0)
    {
        float2 motion;
        const float target = SeaTarget(cell, state.z, motion);
        const float h = max(target - here.bed, 0.0);
        next = SwashCellForced(next, target, h * motion.x, h * motion.y, forcing, g_Swash.dt);
    }
    u_State[cell] = float4(next.h, state.y, state.z, SwashWetness(state.w, next.h, g_Swash.dt));
    u_Momentum[cell] = float4(next.hu, next.hv, 0.0, 0.0);
}

[numthreads(8, 8, 1)]
void Finish(uint2 cell : SV_DispatchThreadID)
{
    if (any(cell >= uint2(SWASH_N, SWASH_N)))
        return;
    const float4 here = t_State.Load(int3(cell, 0));
    const float4 momentum = t_Momentum.Load(int3(cell, 0));
    // The flow: the water's velocity.
    const int2 c = int2(cell);
    const float2 flow = float2(SwashVelocity(here.x, momentum.x), SwashVelocity(here.x, momentum.y));
    // The surface drawn (SwashShownSurface): the water's own, sinking under the sand as it thins.
    const bool wet = here.x > SWASH_DRY;
    float lowestBed = here.y;
    float wetBeside = -1e30;
    [unroll]
    for (int y = -1; y <= 1; ++y)
        [unroll]
        for (int x = -1; x <= 1; ++x)
        {
            const float4 there = t_State.Load(int3(clamp(c + int2(x, y), 0, SWASH_N - 1), 0));
            lowestBed = SwashLowestDryBed(lowestBed, there.y, there.x);
            wetBeside = SwashHighestWetSurface(wetBeside, there.y, there.x);
        }
    const float surface = SwashShownSurfaceBeside(here.x, here.y, lowestBed, g_Swash.waterLevel, wetBeside);
    // The flow, for the foam: only where the swash decides the water (SwashShare: the shallows),
    // fading out over the grid's last 4 m as the shaders' blend does (surface/Ocean.hlsli).
    const float edgeCells = CellEdge(cell);
    const float decides = SwashShare(here.z, g_Swash.breakingDepth) * saturate((edgeCells + 0.5) / (4.0 / SWASH_CELL));
    u_Shaders[cell] = float4(surface - g_Swash.waterLevel, here.x, wet ? flow * decides : 0.0);
    // How wet the sand is, for the ground (decision 0015): bare or under a little water (SwashWetShown).
    u_Wet[cell] = SwashWetShown(here.w, here.x);
}
