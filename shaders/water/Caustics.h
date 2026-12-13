// RayEngine - caustics (water realism R6, docs/plans/water.md): the bright, wavering net of light on
// the bottom of shallow water, where the waves' surface, like a sheet of lenses, bends the sun's
// rays together in some places and apart in others. Each frame the engine follows the sun's light
// down through the water round the camera: rays ("photons") from a fine grid over the still water,
// each bent where it enters the moving surface (Snell's law), landing on the bottom, adding the
// light it carries to a map of the bottom (CAUSTIC_N x CAUSTIC_N texels over CAUSTIC_AREA metres):
// where the waves crowd them together the bottom is brighter, where they spread them, dimmer, and the
// light all of them bring is what flat water would let down, wherever it lands (so crossing paths
// past a focus add up, as real light does). The map is softened over a few frames. Light from the
// sun reaching anything under the sea then takes the map's gain (surface/Ocean.hlsli's
// OceanCaustics). Shared by the C++ side (CausticsPass, the tests) and the shaders
// (water/Caustics.hlsl makes the map; surface/Ocean.hlsli reads it).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_CAUSTICS_H
#define RAY_CAUSTICS_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
#include <cmath>
namespace ray::shader
{
using namespace donut::math;
#define CAUSTIC_INLINE inline
#define CAUSTIC_OUT(type) type&
inline float CausticMax(float a, float b) { return a > b ? a : b; }
inline float CausticMin(float a, float b) { return a < b ? a : b; }
inline float CausticSqrt(float x) { return std::sqrt(x); }
inline float CausticClamp(float x, float a, float b) { return x < a ? a : (x > b ? b : x); }
#else
#define CAUSTIC_INLINE
#define CAUSTIC_OUT(type) out type
#define CausticMax max
#define CausticMin min
#define CausticSqrt sqrt
#define CausticClamp clamp
#endif

#define CAUSTIC_N 512               // the map: CAUSTIC_N x CAUSTIC_N texels
#define CAUSTIC_AREA 32.0f          // metres across, round the camera (6.25 cm a texel)
#define CAUSTIC_SPACING 0.03515625f // metres between the rays (36 m over 1024: 16 rays to 9 texels)
#define CAUSTIC_SPACING_HALF 0.04971844f // half the rays, the one used (CAUSTIC_SPACING x sqrt 2; every ray: View > Debug > Measurements > Caustics With Every Ray)
#define CAUSTIC_MARGIN 2.0f         // metres beyond the map's sides the rays start too (light bent in from outside)
#define CAUSTIC_EDGE 4.0f           // metres over which the map's net fades out towards its sides
#define CAUSTIC_SHALLOW 10.0f       // metres deep: the net at its sharpest down to here, fading out by CAUSTIC_DEEP
#define CAUSTIC_DEEP 20.0f          // (deeper, the bottom takes even light: few rays sent there)
#define CAUSTIC_MOST 8.0f           // the brightest the bottom gets, times flat water's
#define CAUSTIC_BLEND 0.4f          // how much of each frame's map goes into the one shown (softening the rays' grain)
#define CAUSTIC_IOR 1.33f           // water's
#define CAUSTIC_FIXED 4096.0f       // the light a ray adds, in whole numbers (the map adds them up atomically)

// Where a ray of light coming down along `down` (unit length) goes after entering the water through a
// surface facing `normal` (unit length, up): how far across it moves per metre it goes down (x, z).
CAUSTIC_INLINE float2 CausticSpread(float3 down, float3 normal)
{
    // (Snell's law, from air into water: always gets through.)
    const float eta = 1.0f / CAUSTIC_IOR;
    const float cosIn = -(down.x * normal.x + down.y * normal.y + down.z * normal.z);
    const float k = 1.0f - eta * eta * (1.0f - cosIn * cosIn);
    const float a = eta * cosIn - CausticSqrt(CausticMax(k, 0.0f));
    const float3 t = float3(eta * down.x + a * normal.x, eta * down.y + a * normal.y, eta * down.z + a * normal.z);
    const float fall = CausticMax(-t.y, 0.05f);   // (never nearly level: refracted light goes down steeply)
    return float2(t.x / fall, t.z / fall);
}

// The light one ray carries, as a share of a texel's under flat water: the still water's area it
// stands for (the rays' spacing squared) as the waves stretch or squeeze it sideways (`fold`: 1
// flat, the surface's sideways movement's Jacobian; none where it folds over), over a texel's area.
// `spacing`: between the rays (CAUSTIC_SPACING; wider sends fewer, each carrying more).
CAUSTIC_INLINE float CausticRayLight(float fold, float spacing)
{
    const float texel = CAUSTIC_AREA / float(CAUSTIC_N);
    return CausticMax(fold, 0.0f) * spacing * spacing / (texel * texel);
}

// Where the rays start (`start`, the corner) and how many there are across (x, z), for the map at
// `origin` and the sun's light going `flatSpread` across per metre down through flat water
// (CausticSpread): over the map and CAUSTIC_MARGIN round it, and on the sun's side as far again as
// its light travels across on its way down to CAUSTIC_DEEP (light landing near that side comes in
// from beyond it; without, a dark strip along that side under a low sun).
// `spacing`: between the rays (CAUSTIC_SPACING).
CAUSTIC_INLINE void CausticLaunch(float2 origin, float2 flatSpread, float spacing, CAUSTIC_OUT(float2) start, CAUSTIC_OUT(uint2) count)
{
    const float2 before = float2(CausticMax(flatSpread.x, 0.0f), CausticMax(flatSpread.y, 0.0f)) * CAUSTIC_DEEP;
    const float2 after = float2(CausticMax(-flatSpread.x, 0.0f), CausticMax(-flatSpread.y, 0.0f)) * CAUSTIC_DEEP;
    start = float2(origin.x - CAUSTIC_MARGIN - before.x, origin.y - CAUSTIC_MARGIN - before.y);
    const float2 size = float2(CAUSTIC_AREA + 2.0f * CAUSTIC_MARGIN + before.x + after.x, CAUSTIC_AREA + 2.0f * CAUSTIC_MARGIN + before.y + after.y);
    count = uint2(uint(size.x / spacing) + 1u, uint(size.y / spacing) + 1u);
}

// How much of the sun's light flat water would put on a horizontal metre of a sloping bottom (its
// depth growing by `depthSlope` per metre across, x and z), its light going `flatSpread` across per
// metre down: the map counts light per horizontal metre, and the bottom's own slope is the
// shading's (its normal), so the map's gain is over this (else a slope's own light would be
// counted twice).
CAUSTIC_INLINE float CausticFlatDensity(float2 flatSpread, float2 depthSlope)
{
    return CausticMax(1.0f - (flatSpread.x * depthSlope.x + flatSpread.y * depthSlope.y), 0.2f);
}

// How much of the map's net shows on the bottom where it is `depth` metres under the still water:
// all of it down to CAUSTIC_SHALLOW, none by CAUSTIC_DEEP.
CAUSTIC_INLINE float CausticDepthShare(float depth)
{
    return CausticClamp((CAUSTIC_DEEP - depth) / (CAUSTIC_DEEP - CAUSTIC_SHALLOW), 0.0f, 1.0f);
}

// The gain at a point `depth` metres under the still water where light from the sun passes on its
// way to the bottom (`floorDepth` below there), from the map's `gain` where that light lands: none
// at the surface, growing to all of it at the bottom (the net forms as the light goes down; a rock's
// side or the water itself between take part of it).
CAUSTIC_INLINE float CausticGainAt(float gain, float depth, float floorDepth)
{
    const float share = CausticClamp(depth / CausticMax(floorDepth, 0.05f), 0.0f, 1.0f);
    return 1.0f + (CausticMin(gain, CAUSTIC_MOST) - 1.0f) * share;
}

#undef CAUSTIC_INLINE
#undef CAUSTIC_OUT
#ifdef __cplusplus
} // namespace ray::shader
#else
#undef CausticMax
#undef CausticMin
#undef CausticSqrt
#undef CausticClamp
#endif

#endif // RAY_CAUSTICS_H
