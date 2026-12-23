// RayEngine - height fog (the fog spike, docs/plans/fog-spike.md): its constants and the math of
// its density, shared by the C++ side (and its tests) and the shaders.
//
// The fog: extinction `density` (1 / Fog Attenuation Distance, per metre) below Base Height, and
// above it density * exp(-(height - base) * falloff), with falloff = 4 / (Maximum Height - Base
// Height), so at Maximum Height about 2% is left. Transmittance along a ray = exp(-optical depth).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_FOG_PARAMETERS_H
#define RAY_FOG_PARAMETERS_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
#include <cmath>
namespace ray::shader
{
using namespace donut::math;
#define FOG_INLINE inline
inline float FogExp(float x) { return std::exp(x); }
inline float FogMin(float a, float b) { return a < b ? a : b; }
inline float FogMax(float a, float b) { return a > b ? a : b; }
inline float FogAbs(float a) { return a < 0.f ? -a : a; }
inline float FogFrac(float a) { return a - std::floor(a); }
inline float FogLog(float a) { return std::log(a); }
inline float FogPow(float a, float b) { return std::pow(a, b); }
inline float FogAtan(float a) { return std::atan(a); }
inline float FogTan(float a) { return std::tan(a); }
using std::sqrt;
#else
#define FOG_INLINE
#define FogExp exp
#define FogMin min
#define FogMax max
#define FogAbs abs
#define FogFrac frac
#define FogLog log
#define FogPow pow
#define FogAtan atan
#define FogTan tan
#endif

struct FogConstants
{
    float3 albedo;          // linear
    float  density;         // extinction below Base Height, per metre (0: no fog)
    float  baseHeight;
    float  falloff;         // per metre above Base Height
    float  anisotropy;      // Henyey-Greenstein g
    float  maxDistance;     // metres: the lit fog's reach
    uint   enabled;
    // The froxel grid's quality (Height Fog's Quality; SceneFog.h resolves the presets).
    uint   cellSize;        // screen pixels per cell, across
    uint   sliceCount;      // slices from the camera to Max Distance
    uint   raysPerCell;     // light samples per cell per frame
    float  glow;            // Sun Glow: a tight forward lobe (FOG_GLOW_ANISOTROPY) added for the sun only
    // No fog below this height when `hasFloor` (water W3: an Ocean's surface; under water is water,
    // and the fog there would only cost: every cell seen through the sea would be lit).
    float  floorHeight;
    uint   hasFloor;
    uint   shaded;          // 1: the Fog has a Shader of its own (a Volume shader, decision 0025: fog/FogShader.hlsli)
};

// The Glow lobe's Henyey-Greenstein g (2026-10-14: "the sun just needs that extra
// blowout"): looking straight at the light it scatters about 400 times what even scattering does,
// falling to a few percent of that two or three degrees away.
#define FOG_GLOW_ANISOTROPY 0.98

// Extinction at a height.
FOG_INLINE float FogDensityAt(FogConstants fog, float height)
{
    if (fog.enabled == 0 || (fog.hasFloor != 0 && height < fog.floorHeight))
        return 0.0;
    return height <= fog.baseHeight ? fog.density : fog.density * FogExp(-(height - fog.baseHeight) * fog.falloff);
}

// The integral of the extinction along a ray from `origin`, direction `dir` (unit length), over
// `distance` metres: constant below Base Height, exponential above, in closed form (no floor).
FOG_INLINE float FogOpticalDepthOpen(FogConstants fog, float3 origin, float3 dir, float distance)
{
    if (fog.enabled == 0 || distance <= 0.0)
        return 0.0;
    const float y0 = origin.y;
    const float dy = dir.y;
    const float y1 = y0 + dy * distance;
    // The part of the ray below Base Height, as a length along the ray.
    float below = 0.0;
    if (FogAbs(dy) < 1e-6)
        below = y0 <= fog.baseHeight ? distance : 0.0;
    else
    {
        const float tBase = (fog.baseHeight - y0) / dy;   // where the ray crosses Base Height
        if (dy > 0.0)
            below = FogMin(FogMax(tBase, 0.0), distance);
        else
            below = distance - FogMin(FogMax(tBase, 0.0), distance);
    }
    float depth = fog.density * below;
    // The part above: exponential in height, so in distance too (height is linear along the ray).
    const float above = distance - below;
    if (above > 0.0)
    {
        if (FogAbs(dy) < 1e-6 || fog.falloff <= 0.0)
            depth += fog.density * FogExp(-(y0 - fog.baseHeight) * fog.falloff) * above;
        else
        {
            // The ends of the part above Base Height, as heights.
            const float ha = dy > 0.0 ? FogMax(y0, fog.baseHeight) : y0;
            const float hb = dy > 0.0 ? y1 : FogMax(y1, fog.baseHeight);
            const float ea = FogExp(-(ha - fog.baseHeight) * fog.falloff);
            const float eb = FogExp(-(hb - fog.baseHeight) * fog.falloff);
            depth += fog.density * (ea - eb) / (dy * fog.falloff);
        }
    }
    return depth;
}

// The same, leaving out the part of the ray below the floor (an Ocean's surface), if there is one.
FOG_INLINE float FogOpticalDepth(FogConstants fog, float3 origin, float3 dir, float distance)
{
    if (fog.hasFloor == 0)
        return FogOpticalDepthOpen(fog, origin, dir, distance);
    if (fog.enabled == 0 || distance <= 0.0)
        return 0.0;
    // The part of [0, distance] above the floor (height is linear along the ray).
    float start = 0.0;
    float end = distance;
    if (FogAbs(dir.y) < 1e-6)
    {
        if (origin.y < fog.floorHeight)
            return 0.0;
    }
    else
    {
        const float tFloor = (fog.floorHeight - origin.y) / dir.y;
        if (dir.y > 0.0)
            start = FogMax(start, tFloor);
        else
            end = FogMin(end, tFloor);
    }
    if (end <= start)
        return 0.0;
    return FogOpticalDepthOpen(fog, origin + dir * start, dir, end - start);
}

FOG_INLINE float FogTransmittance(FogConstants fog, float3 origin, float3 dir, float distance)
{
    return FogExp(-FogOpticalDepth(fog, origin, dir, distance));
}

// Mirrors (primary surface replacement, GBufferInitial.hlsl): a pixel can show a surface seen in a
// mirror. The G-buffer keeps that surface's real position (`toHit`, from the camera) and how far
// the light came to it (`travelled`, its apparent distance along the pixel's ray `dir`). With one
// mirror the path turns at distance d along the ray, where |toHit - dir * d| = travelled - d:
// d = (travelled^2 - |toHit|^2) / (2 (travelled - dot(dir, toHit))). A surface on the ray itself
// (no mirror) makes the denominator vanish: `travelled` then. With several mirrors the answer is a
// point in between (the fog over them is approximate).
FOG_INLINE float FogMirrorDistance(float3 toHit, float3 dir, float travelled)
{
    const float denominator = 2.0 * (travelled - dot(dir, toHit));
    if (!(denominator > 1e-3 * FogMax(travelled, 1.0)))
        return travelled;
    return FogMin(FogMax((travelled * travelled - dot(toHit, toHit)) / denominator, 0.0), travelled);
}

// ---- The froxel grid (step F2) ----------------------------------------------------------------
// A camera-aligned grid over the screen: FogConstants.cellSize pixels per cell across (as near as
// the screen divides), FogConstants.sliceCount slices in depth out to Max Distance, spaced as the
// square of the slice number (thin near the camera, where detail shows, thick far away). Depth here
// is distance along the camera's axis, as the G-buffer's. (Before the quality settings: 8 pixels
// and 64 slices, Medium's.)
#define FOG_GROUP_XYZ 4
#define FOG_GROUP_XY 8

// Where slice boundary `s` (0 to `slices`, may be fractional) lies, in metres along the axis.
FOG_INLINE float FogSliceDepth(float s, float maxDistance, float slices)
{
    const float t = s / slices;
    return maxDistance * t * t;
}

// The slice coordinate (0 to `slices`) of a depth along the axis.
FOG_INLINE float FogDepthToSlice(float depth, float maxDistance, float slices)
{
    const float t = FogMax(depth, 0.0) / FogMax(maxDistance, 1e-3);
    return slices * FogMin(sqrt(t), 1.0);
}

// Henyey-Greenstein phase function: how much light arriving along one direction is scattered into
// another, `cosTheta` the cosine between the light's travel and the scattered direction.
//
// The cosine is clamped to -1..1 first. A direction that comes out as NaN (normalizing a zero
// vector) or a hair over 1 would otherwise push the denominator to its floor and the result to
// about 50,000 instead of at most a few: that was the fog's fireflies (2026-10-13; found
// with a CPU copy of the passes, sample points in the first slice landing on the camera itself).
// (With NaN, min and max return their other operand, in HLSL as in FogMin/FogMax: NaN becomes 1.)
FOG_INLINE float FogPhase(float cosTheta, float g)
{
    cosTheta = FogMax(FogMin(cosTheta, 1.0), -1.0);
    const float g2 = g * g;
    const float denom = FogMax(1.0 + g2 - 2.0 * g * cosTheta, 1e-4);
    return (1.0 - g2) / (4.0 * 3.14159265 * denom * sqrt(denom));
}

// ---- The fog far away (fog follow-ups: lit beyond Max Distance) --------------------------------
// Beyond Max Distance the grid ends; the fog there is lit by the sun and the sky with no shadows
// (at that distance the scene's shadows hardly show, and the reference has no Max Distance at
// all). What the fog between `tStart` and `tEnd` along `dir` from `origin` scatters towards
// `origin` of the sun's light, per unit of the sun's irradiance, the Albedo and the phase function:
// the integral of transmittance from the origin x extinction x transmittance towards the sun.
// In 24 steps spaced evenly in log distance (the fog is thick near and thins far away); each
// step's extinction x transmittance integrates exactly (it is the drop in transmittance), the
// light towards the sun taken at its middle.
FOG_INLINE float FogDistantSunWeight(FogConstants fog, float3 origin, float3 dir, float tStart, float tEnd, float3 towardsSun)
{
    if (fog.enabled == 0 || !(fog.density > 0.0) || !(tEnd > tStart))   // (no thickness: 0 without the steps)
        return 0.0;
    const float start = FogMax(tStart, 1e-3);
    const float ratio = tEnd / start;
    float previousT = start;
    float previousThrough = FogExp(-FogOpticalDepth(fog, origin, dir, start));
    float weight = 0.0;
    for (int i = 1; i <= 24; ++i)
    {
        const float t = start * FogPow(ratio, float(i) / 24.0);
        const float through = previousThrough * FogExp(-FogOpticalDepth(fog, origin + dir * previousT, dir, t - previousT));
        const float3 middle = origin + dir * float(0.5 * (previousT + t));
        weight += FogExp(-FogOpticalDepth(fog, middle, towardsSun, 1.0e4)) * (previousThrough - through);
        previousT = t;
        previousThrough = through;
    }
    return weight;
}

// The fog's phase function for the sun: Henyey-Greenstein at Anisotropy, plus Sun Glow times a
// tight forward lobe (2026-10-15: a bright core round the sun; Point and Spot lights and the
// sky keep Anisotropy alone). Added, not mixed: an artist's extra blowout, brighter than physical.
FOG_INLINE float FogSunPhase(FogConstants fog, float cosTheta)
{
    return FogPhase(cosTheta, fog.anisotropy) + fog.glow * FogPhase(cosTheta, FOG_GLOW_ANISOTROPY);
}

// ---- The reference path tracer's fog (step F3) -------------------------------------------------
// True volumetric fog, as ground truth for the froxel grid: a path through the fog scatters at a
// random distance, with probability density extinction x transmittance; it gets past `distance`
// (reaches the surface or the sky) with probability equal to the transmittance.

// Where a path scatters along a ray: the distance at which the optical depth reaches `tau` (drawn
// as -log(1 - u)), or a negative number when the fog over `distance` is thinner than that (the path
// goes through). Found by halving the interval: the optical depth only grows along the ray, and its
// closed form is exact, so this is exact to float precision, with no null collisions to step
// through as delta tracking would (thin fog above Maximum Height would cost hundreds).
FOG_INLINE float FogScatterDistance(FogConstants fog, float3 origin, float3 dir, float distance, float tau)
{
    if (fog.enabled == 0 || !(tau < FogOpticalDepth(fog, origin, dir, distance)))
        return -1.0;
    float lo = 0.0;
    float hi = distance;
    for (int i = 0; i < 32; ++i)
    {
        const float mid = 0.5 * (lo + hi);
        if (FogOpticalDepth(fog, origin, dir, mid) < tau)
            lo = mid;
        else
            hi = mid;
    }
    return 0.5 * (lo + hi);
}

// A direction's cosine with the path's direction after scattering, drawn from the phase function
// (Henyey-Greenstein, g): its density is FogPhase(cosine, g) x 2 pi, so the path's weight stays
// unchanged. u in [0, 1).
FOG_INLINE float FogSamplePhaseCosine(float g, float u)
{
    if (FogAbs(g) < 1e-3)
        return 1.0 - 2.0 * u;
    const float s = (1.0 - g * g) / (1.0 - g + 2.0 * g * u);
    return FogMax(FogMin((1.0 + g * g - s * s) / (2.0 * g), 1.0), -1.0);
}

// Where in its cell a sample is taken (0..1 on each axis): sample `n` of a low-discrepancy
// sequence (R3, after Roberts 2018), shifted by the cell's own fixed offset. Successive samples
// fill the cell evenly instead of clumping as random points do, and neighbouring cells, shifted
// differently, don't move in step (which would show as the whole grid shimmering).
FOG_INLINE float3 FogJitter(uint n, float3 cellOffset)
{
    const float3 alpha = float3(0.8191725134, 0.6710436067, 0.5497004779);   // 1 / phi3, 1 / phi3^2, 1 / phi3^3
    const float i = float(n % 4096u);   // repeats after 4096 samples, keeping the fractions precise in single precision
    return float3(FogFrac(cellOffset.x + i * alpha.x), FogFrac(cellOffset.y + i * alpha.y), FogFrac(cellOffset.z + i * alpha.z));
}

// The small blur over the grid's light before it is integrated: weights 1-2-1 on each axis
// (a 3 x 3 x 3 tent), for offset -1, 0 or 1. They sum to 1 over the 27 neighbours.
FOG_INLINE float FogBlurWeight(int dx, int dy, int dz)
{
    const float w[3] = { 0.25, 0.5, 0.25 };
    return w[dx + 1] * w[dy + 1] * w[dz + 1];
}

// ---- Light leaking at walls (step F4c) -------------------------------------------------------
// A cell can straddle a wall: some of it inside the room, some outside, where a light may shine on
// the fog. Its light is the average of both, so the fog in front of the wall glowed with light from
// behind it (the author's fog test room, the doorway's edges; measured against the reference with
// tools/fogsim). One measure is used, one was tried:

// 1. The composite stops this many slices short of a surface and covers the rest at the light of
// the last cells in front: it never reads the cells the surface cuts through.
#define FOG_SURFACE_BIAS 1.5

// 2. Tried, not used (fogsim's edge=): the softening (a 3 x 3 x 3 tent) taking less from a
// neighbour whose light differs much from this cell's, judged on last frame's settled result (this
// frame's alone is noisy and stopped the softening everywhere: grainier). It cut the leak further
// (beside the doorway +1.7 to +1.2 of 255) but made the rare flicker spikes beside small lights
// about twice as bad (FogTorches, three seeds), and one way only (less from brighter neighbours,
// all from darker) lost light. A steady faint glow was judged better than flicker (the author noticed
// shimmer at once). The depth-aware sampling planned in F4e should remove the rest of the leak.
// 1 for equal light, 1 / (1 + 256 x strength / 16) for one dark and one lit.
#define FOG_EDGE_STRENGTH 16.0
FOG_INLINE float FogEdgeWeight(float luminance, float neighbourLuminance, float strength)
{
    const float rel = FogAbs(neighbourLuminance - luminance) / FogMax(neighbourLuminance + luminance, 1e-6);
    return 1.0 / (1.0 + strength * 16.0 * rel * rel);
}

// ---- Cells nobody sees, and cells with no fog (step F4e) -------------------------------------
// Per screen tile (a column of the grid), the farthest surface its pixels show, and its
// neighbours' (the softening and the composite's lookups reach one column over): cells more than
// FOG_HIDDEN_MARGIN slices behind it are behind every surface there and aren't lit. Cells whose fog
// is under FOG_EMPTY_FRACTION of its thickest (above Maximum Height) aren't either. They're marked
// with FOG_SKIPPED in the light's alpha (rays through, otherwise 0 or more) so the softening leaves
// them out and a cell revealed later doesn't fade in from their black (no history: this frame's).
#define FOG_HIDDEN_MARGIN 2.0
#define FOG_EMPTY_FRACTION 0.001
#define FOG_SKIPPED -1000.0

// Whether a cell (slice `z`, its near side) is behind every surface of its column and those
// beside it: `farthest` is their farthest surface as a slice coordinate.
FOG_INLINE bool FogCellHidden(float z, float farthest)
{
    return z > farthest + FOG_HIDDEN_MARGIN;
}

// A sample point's slice coordinate within its cell (cell `z`, offset `t` 0..1), kept in front of the
// farthest surface of its own column (`ownFarthest`, a slice coordinate): in a cell the surface cuts
// through, the part behind it is hidden from this column, and outside a wall it can be brightly lit
// (the rest of F4c's leak).
FOG_INLINE float FogSampleSlice(float z, float t, float ownFarthest)
{
    const float reach = FogMin(FogMax(ownFarthest - z, 0.0), 1.0);
    return z + t * (reach > 0.0 ? reach : 1.0);
}

// ---- Moving lights (step F4d) ------------------------------------------------------------------
// The grid blends each frame into a running result (temporalAlpha, about 6%: the last 16 frames or
// so count), which smooths the noise but makes a moving light's shaft trail behind. How much of
// this frame to take instead: the usual share while last frame's light is within what this frame's
// noise could explain (`zscore`: how far it is from this frame's 3 x 3 x 3 mean, in units of that
// mean's own spread), rising to FOG_HISTORY_ALPHA_MAX when it's far outside (the light moved).
#define FOG_HISTORY_Z_START 3.0
#define FOG_HISTORY_Z_FULL 8.0
#define FOG_HISTORY_ALPHA_MAX 0.5
// The spread of the softened light from the 27 raw cells' luminance (their mean, and mean of
// squares): the cells' own spread times the 3 x 3 x 3 tent's sqrt(sum of squared weights) = 0.2296.
#define FOG_TENT_SPREAD 0.2296
FOG_INLINE float FogSoftenedSpread(float meanLuminance, float meanSquare)
{
    return sqrt(FogMax(meanSquare - meanLuminance * meanLuminance, 0.0)) * FOG_TENT_SPREAD;
}

FOG_INLINE float FogHistoryAlpha(float alpha, float zscore)
{
    const float t = FogMin(FogMax((zscore - FOG_HISTORY_Z_START) / (FOG_HISTORY_Z_FULL - FOG_HISTORY_Z_START), 0.0), 1.0);
    return alpha + (FogMax(FOG_HISTORY_ALPHA_MAX, alpha) - alpha) * t;
}

// The light arriving at a cell, as the fog grid keeps it (step F2, "fog quality"): S0, the total
// (rgb, light per steradian summed over all directions), and S1, the luminance-weighted sum of the
// directions it comes from (a vector: its length over S0's luminance says how one-sided the light
// is, 1 from one direction, 0 evenly from all around). Neither depends on where the camera is, so
// last frame's carries over exactly as the camera moves (light stored as already scattered towards
// last frame's camera lagged behind: ghosting, 2026-10-13). The light is as it arrives
// through the fog between the light and the cell (dimmed by it: without that the fog was about
// half again too bright, found against the reference path tracer, step F3), so the fog's
// thickness and heights are in it; Albedo and Anisotropy aren't, and take effect at once.
//
// The light scattered towards `toCamera`: the incoming light taken as a lobe about its mean
// direction shaped like the phase function with mean cosine r; through Henyey-Greenstein g that
// gives Henyey-Greenstein g * r about that direction (exact for one small light, r = 1, and for
// light from all around, r = 0; their Legendre terms multiply).
FOG_INLINE float3 FogInScattered(float3 s0, float3 s1, float3 toCamera, float g)
{
    const float l0 = dot(s0, float3(0.2126, 0.7152, 0.0722));
    if (!(l0 > 0.0))
        return float3(0.0, 0.0, 0.0);
    const float len = length(s1);
    const float r = FogMin(len / l0, 1.0);
    const float3 d = len > 0.0 ? s1 / len : float3(0.0, 1.0, 0.0);
    return s0 * FogPhase(-dot(d, toCamera), g * r);
}

// A point of a ray (from 0 to `length` along it) for adding up the light of a small light beside it
// (fog in reflections, Point and Spot lights; 2026-10-15): `u` (0 to 1) of the way across the
// angle under which the light, `h` metres from the ray and nearest to it at `tClosest`, sees it
// (equiangular, Kulla and Fajardo 2012). Even steps of angle crowd where the light's 1 / d^2 peaks,
// and the sum over them of 1 / d^2 is exact. Returns the distance along the ray (x) and how many
// metres of ray one unit of `u` covers there (y): a step's weight is y / steps.
FOG_INLINE float2 FogEquiangular(float tClosest, float h, float length, float u)
{
    const float a0 = FogAtan(-tClosest / h);
    const float a1 = FogAtan((length - tClosest) / h);
    // (Seen almost end on, from far away, the angles round to the same: even steps along the ray.)
    if (!(a1 - a0 > 1e-4))
        return float2(length * u, length);
    const float along = h * FogTan(a0 + (a1 - a0) * u);
    return float2(tClosest + along, (a1 - a0) * (h * h + along * along) / h);
}

#undef FOG_INLINE
#ifndef __cplusplus
#undef FogAtan
#undef FogTan
#undef FogExp
#undef FogMin
#undef FogMax
#undef FogAbs
#undef FogFrac
#undef FogLog
#endif

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_FOG_PARAMETERS_H
