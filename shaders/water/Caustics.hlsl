// RayEngine - caustics, every frame (water realism R6; water/Caustics.h):
//   Photons: rays of the sun's light from a grid over the still water round the camera (a little
//     jittered each frame), each through the moving surface where it is now (bent there, Snell's
//     law), down to the bottom (the shore map's depths), adding the light it carries to the texels
//     round where it lands (in whole numbers, atomically).
//   Resolve: each texel's light as a gain over flat water's, blended into last frame's map (moved
//     with the map: whole texels), fading out where the water is deep; the light added cleared for
//     next frame. The map also keeps the bottom's depth there (for OceanCaustics).
// The sea's surface is read as the water shaders read it (surface/Ocean.hlsli), through the engine's
// block and the bindless textures.
// Copyright (c) 2026 RayEngine contributors.

#pragma pack_matrix(row_major)

#include <donut/shaders/binding_helpers.hlsli>
#include "surface/Surface.hlsli"
#include "surface/SurfaceProperties.hlsli"

VK_BINDING(1, 1) Texture2D t_BindlessTextures[] : register(t0, space2);
SamplerState s_MaterialSampler : register(s0);

#include "surface/Ocean.hlsli"

struct CausticsPassConstants
{
    float2 origin;          // the map's corner (x, z), this frame
    float2 previousOrigin;  // last frame's (whole texels from this one)
    float2 jitter;          // this frame's shift of the rays' grid, 0 to 1 of their spacing
    uint fresh;             // 1: no map last frame
    float spacing;          // metres between the rays (CAUSTIC_SPACING; wider: fewer)
    float2 start;           // where the rays start (CausticLaunch), and how many across
    uint2 count;
    float3 sun;             // the way to the sun (unit length)
    float pad1;
};

VK_PUSH_CONSTANT ConstantBuffer<CausticsPassConstants> g_Caustics : register(b0);

Texture2D<float2> t_Previous : register(t1);   // last frame's map (gain, the bottom's depth)
#ifdef SPIRV
[[vk::image_format("r32ui")]]
#endif
RWTexture2D<uint> u_Light : register(u0);      // the light the rays bring (CAUSTIC_FIXED a flat water's texel)
#ifdef SPIRV
[[vk::image_format("rg16f")]]
#endif
RWTexture2D<float2> u_Map : register(u1);      // this frame's map

static const float c_Texel = CAUSTIC_AREA / float(CAUSTIC_N);

// The bottom's height under the still water's point `position` (the shore map's depth); far down
// where the map knows none.
float FloorHeight(float2 position, ShoreParameters shore, float waterLevel)
{
    const ShoreHere here = OceanShoreAt(position, shore);
    return waterLevel - (here.known ? here.depth : 1000.0);
}

void AddLight(int2 texel, float light)
{
    if (all(texel >= 0) && all(texel < CAUSTIC_N) && light > 0.0)
        InterlockedAdd(u_Light[texel], uint(light * CAUSTIC_FIXED + 0.5));
}

[numthreads(8, 8, 1)]
void Photons(uint2 ray : SV_DispatchThreadID)
{
    if (any(ray >= g_Caustics.count))
        return;
    const float spacing = g_Caustics.spacing;
    const float2 start = g_Caustics.start + (float2(ray) + g_Caustics.jitter) * spacing;
    const ShoreParameters shore = OceanShoreParameters();
    const float waterLevel = asfloat(t_SurfaceProperties.Load(164));
    const ShoreHere here = OceanShoreAt(start, shore);
    if (!here.known || !(here.depth > 0.0) || here.depth > 2.0 * CAUSTIC_DEEP)
        return;   // (land, or far too deep for its light to reach shallow enough water to show)
    // The surface where this point of still water is now, and which way it faces.
    const float3 moved = OceanOffset(start, SurfaceTime(), spacing);
    float3 normal;
    float fold;
    OceanSurface(start, spacing, normal, fold);
    const float2 spread = CausticSpread(-g_Caustics.sun, normal);
    // Down to the bottom (where it lands, the bottom's depth there: twice, as it slopes).
    const float surface = waterLevel + moved.y;
    const float2 entry = start + moved.xz;
    float2 lands = entry + spread * max(surface - FloorHeight(entry, shore, waterLevel), 0.0);
    const float floorHeight = FloorHeight(lands, shore, waterLevel);
    if (waterLevel - floorHeight > CAUSTIC_DEEP)
        return;   // (lands too deep to show)
    lands = entry + spread * max(surface - floorHeight, 0.0);
    // Its light, shared among the four texels round where it lands.
    const float2 at = (lands - g_Caustics.origin) / c_Texel - 0.5;
    const int2 corner = int2(floor(at));
    const float2 f = at - float2(corner);
    const float light = CausticRayLight(fold, spacing);
    AddLight(corner, light * (1.0 - f.x) * (1.0 - f.y));
    AddLight(corner + int2(1, 0), light * f.x * (1.0 - f.y));
    AddLight(corner + int2(0, 1), light * (1.0 - f.x) * f.y);
    AddLight(corner + int2(1, 1), light * f.x * f.y);
}

[numthreads(8, 8, 1)]
void Resolve(uint2 texel : SV_DispatchThreadID)
{
    if (any(texel >= uint2(CAUSTIC_N, CAUSTIC_N)))
        return;
    float gain = float(u_Light[texel]) / CAUSTIC_FIXED;
    u_Light[texel] = 0u;   // (cleared for next frame's rays)
    const float2 p = g_Caustics.origin + (float2(texel) + 0.5) * c_Texel;
    const ShoreParameters shore = OceanShoreParameters();
    const ShoreHere here = OceanShoreAt(p, shore);
    const float depth = here.known ? here.depth : 1000.0;
    // Over what flat water would put on this horizontal patch of a sloping bottom (the bottom's own
    // slope is the shading's).
    const float step = 0.5;
    const float2 slope = float2(OceanShoreAt(p + float2(step, 0.0), shore).depth - OceanShoreAt(p - float2(step, 0.0), shore).depth,
        OceanShoreAt(p + float2(0.0, step), shore).depth - OceanShoreAt(p - float2(0.0, step), shore).depth) / (2.0 * step);
    gain /= CausticFlatDensity(CausticSpread(-g_Caustics.sun, float3(0.0, 1.0, 0.0)), clamp(slope, -2.0, 2.0));
    // Too deep to show, or no water: as flat water's.
    gain = depth > 0.0 ? lerp(1.0, gain, CausticDepthShare(depth)) : 1.0;
    // Softened over a few frames (last frame's map at the same place: whole texels from this one).
    if (g_Caustics.fresh == 0u)
    {
        const int2 before = int2(texel) + int2(round((g_Caustics.origin - g_Caustics.previousOrigin) / c_Texel));
        if (all(before >= 0) && all(before < CAUSTIC_N))
            gain = lerp(t_Previous.Load(int3(before, 0)).r, gain, CAUSTIC_BLEND);
    }
    u_Map[texel] = float2(min(gain, CAUSTIC_MOST), depth);
}
