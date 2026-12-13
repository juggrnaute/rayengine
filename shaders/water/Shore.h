// RayEngine - waves feeling the bottom (water realism R4a, docs/plans/water.md): near a shore the
// simulated sea's long waves (its swell) slow down, bunch up, grow, turn to roll in square to the
// beach, and break where they get too high for the depth. Shared by the C++ side (ShorePass, the
// tests) and the shaders (water/Shore.hlsl builds the map; surface/Ocean.hlsli reads it).
//
// The engine keeps a map of the water round the camera (SHORE_N x SHORE_N texels over SHORE_AREA
// metres): how deep it is (rays straight down through the scene: terrain, rocks, anything solid),
// and how long a wave crest takes from each point to the nearest shore (a travel-time field,
// relaxed a few steps each frame: crests are where that time is the same, so they wrap round rocks
// and headlands and line up with the beach, as real waves do). A swell crest then sits where
// omega x (time + travel time) is a whole turn, its height grown by the shoaling and capped by the
// depth.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_SHORE_H
#define RAY_SHORE_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
#include <cmath>
namespace ray::shader
{
using namespace donut::math;
#define SHORE_INLINE inline
#define SHORE_OUT(type) type&
#define SHORE_INOUT(type) type&
inline float ShoreSqrt(float x) { return std::sqrt(x); }
inline float ShoreTanh(float x) { return std::tanh(x); }
inline float ShoreSinh(float x) { return std::sinh(x); }
inline float ShoreMax(float a, float b) { return a > b ? a : b; }
inline float ShoreMin(float a, float b) { return a < b ? a : b; }
inline float ShoreExp(float x) { return std::exp(x); }
inline float ShoreCos(float x) { return std::cos(x); }
inline float ShoreSin(float x) { return std::sin(x); }
inline float ShoreLog(float x) { return std::log(x); }
inline float ShoreSmoothstep(float a, float b, float x) { const float t = ShoreMin(ShoreMax((x - a) / (b - a), 0.0f), 1.0f); return t * t * (3.0f - 2.0f * t); }
#else
#define SHORE_INLINE
#define SHORE_OUT(type) out type
#define SHORE_INOUT(type) inout type
#define ShoreSqrt sqrt
#define ShoreTanh tanh
#define ShoreSinh sinh
#define ShoreMax max
#define ShoreMin min
#define ShoreExp exp
#define ShoreCos cos
#define ShoreSin sin
#define ShoreLog log
#define ShoreSmoothstep smoothstep
#endif

#define SHORE_N 512                 // the map: SHORE_N x SHORE_N
#define SHORE_AREA 256.0f           // metres across, round the camera (50 cm a texel)
#define SHORE_EDGE 16.0f            // metres at the map's edges over which the shore's waves fade out
#define SHORE_FAR 1.0e6f            // travel time (s) where no shore has been found yet
#define SHORE_GRAVITY 9.81f
// A bit of the engine block's shoreTexture (a bindless index, far below it): the shore's waves read
// the map blended in straight lines between its texels, as before 2026-11-26, instead of smoothly
// (surface/Ocean.hlsli's OceanShoreWavesAt). A measurement: Tests > Shore Map Blended Plainly.
#define SHORE_TEXTURE_PLAIN 0x40000000
#define SHORE_BREAKING 0.78f        // a wave breaks when it's this much of the depth high (crest to trough)

// Reading the map smoothly along one axis (2026-11-26): a cubic B-spline over four texels in a row, as
// two reads that the sampler blends in a straight line. `f` (0 to 1): how far past texel i's centre the
// point is. The four texels' weights are w0 to w3 (texels i - 1 to i + 2; they add up to 1); the first
// read stands for texels i - 1 and i with weight `g0`, taken `t0` of the way from i - 1 to i, the
// second for i + 1 and i + 2 with weight `g1`, `t1` of the way from i + 1 to i + 2. Unlike blending in
// a straight line between two texels, the result has no kink at a texel's centre: its slope carries on
// across. (It also smooths a little: a lone texel unlike its neighbours counts for two thirds.)
SHORE_INLINE void ShoreSmoothBlend(float f, SHORE_OUT(float) g0, SHORE_OUT(float) t0, SHORE_OUT(float) g1, SHORE_OUT(float) t1)
{
    const float f2 = f * f, f3 = f2 * f;
    const float w0 = (1.0f - 3.0f * f + 3.0f * f2 - f3) / 6.0f;
    const float w1 = (4.0f - 6.0f * f2 + 3.0f * f3) / 6.0f;
    const float w2 = (1.0f + 3.0f * f + 3.0f * f2 - 3.0f * f3) / 6.0f;
    const float w3 = f3 / 6.0f;
    g0 = w0 + w1;
    g1 = w2 + w3;
    t0 = w1 / g0;
    t1 = w3 / g1;
}

// The wavenumber (radians a metre) of a wave turning at `omega` (radians a second) in water `depth`
// metres deep (the dispersion relation omega^2 = g k tanh(k h), solved closely: Eckart's estimate
// and one Newton step): the deep-water value far out, sqrt(g h)'s shallow-water speed near shore.
SHORE_INLINE float ShoreWaveNumber(float omega, float depth)
{
    const float k0 = omega * omega / SHORE_GRAVITY;
    const float h = ShoreMax(depth, 0.01f);
    float k = k0 / ShoreSqrt(ShoreTanh(k0 * h));
    const float t = ShoreTanh(k * h);
    const float f = SHORE_GRAVITY * k * t - omega * omega;
    const float df = SHORE_GRAVITY * (t + k * h * (1.0f - t * t));
    k -= f / df;
    return k;
}

// How much a wave's height has grown coming in from deep water to `depth` (shoaling: its energy
// carried at the group speed, which slows near shore, so the same energy piles up; 1 in deep water).
SHORE_INLINE float ShoreShoaling(float omega, float depth)
{
    const float k = ShoreWaveNumber(omega, depth);
    const float kh = ShoreMin(k * ShoreMax(depth, 0.01f), 20.0f);
    const float n = 0.5f * (1.0f + 2.0f * kh / ShoreMax(ShoreSinh(2.0f * kh), 1e-6f));
    const float groupSpeed = n * omega / k;
    const float deepGroupSpeed = 0.5f * SHORE_GRAVITY / omega;
    return ShoreSqrt(deepGroupSpeed / ShoreMax(groupSpeed, 1e-4f));
}

// The amplitude (half the height) of a swell of deep-water amplitude `amplitude` at `depth`:
// grown by the shoaling, no higher than breaking allows; and how close it is to breaking (1: at the
// limit, where its crest spills into white water).
SHORE_INLINE float ShoreAmplitude(float amplitude, float omega, float depth, SHORE_OUT(float) breaking)
{
    const float grown = amplitude * ShoreShoaling(omega, depth);
    const float most = 0.5f * SHORE_BREAKING * ShoreMax(depth, 0.0f);
    breaking = most > 1e-4f ? grown / most : (grown > 0.0f ? 1.0f : 0.0f);
    return ShoreMin(grown, most);
}

// How much of the swell is the shore's waves rather than the open sea's (1 where the water is
// shallower than about a quarter of its wavelength, 0 deeper than half of it).
SHORE_INLINE float ShoreBlend(float omega, float depth)
{
    const float k0 = omega * omega / SHORE_GRAVITY;
    const float x = k0 * ShoreMax(depth, 0.0f);   // (pi: half a deep-water wavelength deep)
    return ShoreMax(ShoreMin((3.14159265f - x) / (0.5f * 3.14159265f), 1.0f), 0.0f);
}

// A crest's speed (metres a second) in water `depth` deep: omega / k (at least as in 5 cm of water).
SHORE_INLINE float ShoreCrestSpeed(float omega, float depth)
{
    return omega / ShoreWaveNumber(omega, ShoreMax(depth, 0.05f));
}

// One relaxation step of a texel's travel time to shore takes the least over its eight neighbours of
// theirs plus the time to cross to them: the distance over the two texels' crest speeds' mean. A
// texel on land (depth <= 0) is the shore itself, 0.
SHORE_INLINE float ShoreCrossTime(float omega, float depthHere, float depthThere, float distance)
{
    const float speed = 0.5f * (ShoreCrestSpeed(omega, depthHere) + ShoreCrestSpeed(omega, depthThere));
    return distance / ShoreMax(speed, 0.05f);
}

// One step of a texel's travel time to shore from its four neighbours' (the wave front's arrival:
// the eikonal equation, solved upwind): `a` the earlier of its two neighbours along x, `b` along z
// (SHORE_FAR where none is known), `f` the time to cross one texel at the crest speed here. Where
// the front comes in along a grid line (one neighbour much earlier) it's that one's time plus `f`;
// at an angle, the time the front, a straight line through both, reaches the texel. Fronts come out
// round and smooth at every angle; the earlier relaxation over the eight neighbours (each plus the
// distance to it) made them octagons, its times up to 8% late between the grid's directions and
// kinked where one direction took over from another, which broke breaking crests into blocks with
// seams down their faces (2026-10-23).
SHORE_INLINE float ShoreArrival(float a, float b, float f)
{
    const float lo = ShoreMin(a, b), hi = ShoreMax(a, b);
    if (!(lo < SHORE_FAR))
        return SHORE_FAR;
    if (!(hi - lo < f))
        return lo + f;
    const float d = hi - lo;
    return 0.5f * (lo + hi + ShoreSqrt(2.0f * f * f - d * d));
}

// How sharply crests heading for two different shores meet near a texel (0: not at all, 1: head on),
// from two texels `radius` steps either side of it on one line (a before it, b after): their travel
// times, the travel time's slope along the line there (seconds a step), and that slope's share of
// the whole slope (-1 to 1: how much the line runs with the way away from shore). Where two shores'
// crests meet the travel time has a peak, a ridge: either side of it, the way to shore points away
// from it (a's slope along the line up, b's down), unlike a straight or bending front (both alike),
// or crests wrapping round a rock (both pointing at it). Measured by how opposite they are, fading
// with how far from the texel the two slopes' lines meet (the ridge's place). The shore's waves fade
// out over a ridge (2026-10-21: "fracture-like artifacts": the water either side moved apart
// and folded over).
SHORE_INLINE float ShoreRidge(float timeA, float timeB, float slopeA, float slopeB, float shareA, float shareB, float radius)
{
    const float opposite = 0.5f * (shareA - shareB);
    if (!(slopeA > 0.0f && slopeB < 0.0f && opposite > 0.0f))
        return 0.0f;
    // timeA + slopeA (s + radius) = timeB + slopeB (s - radius): the ridge at s steps from the texel.
    const float s = (timeB - timeA - (slopeA + slopeB) * radius) / (slopeA - slopeB);
    const float closeness = ShoreMax(1.0f - (s < 0.0f ? -s : s) / radius, 0.0f);
    return ShoreMin(opposite, 1.0f) * closeness;
}

// How surely a texel's crests are one shore's (1) rather than near where two shores' meet (0), from
// the sharpest ridge (ShoreRidge) found round it.
SHORE_INLINE float ShoreConfidence(float ridge)
{
    return 1.0f - ShoreMin(2.0f * ridge, 1.0f);
}

#define SHORE_RIDGE_RADIUS 12       // texels either side looked at for a ridge (6 m: the fade's width)

// What's under the water at a point (the shore map's depths and the swash's beds): rays straight
// down through the scene from high above, passing whatever is in the open air above the water's
// level (a rock hanging over the water, a boulder floating above it, an arch: 2026-10-22,
// "if a rock is placed above but not touching the ocean, it causes artifacts"). A ray going down
// into a closed mesh crosses its surface twice (in at its top, out at its underside), so counting
// the surfaces it crosses above the water's level says whether the water's level there is inside
// something (an odd count: land there, as high as the first) or in the open (even: the water, over
// the first surface below its level). Counted rather than told by which way each triangle faces,
// which files don't agree on (the engine goes by the meshes' normals: SceneAccess.hlsli). Meshes
// open underneath (terrain, a single-face pier deck) are crossed once, so count as solid down to the
// water, as before; and where the ray finds nothing below the water's level after an even count
// (a rock with no underside on dry ground), it's land at the lowest surface crossed.
#define SHORE_BED_HITS 6            // surfaces a ray goes through at most before it decides
#define SHORE_BED_NONE 1000.0f      // metres under the water's level: no bottom found (deep water)

// One surface crossed by the ray going down, at `height`: with `above` (how many it has crossed
// above the water's level so far), `top` (the first's height) and `lowest` (the last's), whether that
// decides the bed and, if so, `bed` (its height: under the water, or the land's top).
SHORE_INLINE bool ShoreBedHit(float height, float waterLevel, SHORE_INOUT(int) above, SHORE_INOUT(float) top,
    SHORE_INOUT(float) lowest, SHORE_OUT(float) bed)
{
    bed = 0.0f;
    if (height <= waterLevel)
    {
        bed = (above & 1) != 0 ? top : height;
        return true;
    }
    if (above == 0)
        top = height;
    lowest = height;
    ++above;
    return false;
}

// The bed when the ray crossed nothing more (or SHORE_BED_HITS surfaces) before the water's level.
SHORE_INLINE float ShoreBedMissed(int above, float top, float lowest, float waterLevel)
{
    if (above == 0)
        return waterLevel - SHORE_BED_NONE;
    return (above & 1) != 0 ? top : lowest;
}

// The breaking curl (water realism R4c, docs/plans/water.md). Where the shore's waves break their
// crest doesn't only stop growing: its top runs ahead of the water below and is thrown forward over
// the face, a lip that curls over and falls (a plunging breaker), then collapses into white water
// running for the beach (the swash's, R4b). Drawn by moving the water near each crest further
// along the way the crests go (and the lip's tip down), so the surface folds over itself.

// ---- The breaking crest (water R8b; docs/research/shore-waves.md) ---------------------------------
// A wave near breaking isn't a cosine: its crest narrows and peaks and its trough goes broad and flat
// (a cnoidal wave), and as it breaks the crest pitches forward, the front face steepens to a wall, and
// the top throws a lip ahead that curls down and lands in front of the face, a tube behind it. The
// cross-section is designed (as Horizon Forbidden West's artists animated theirs; ours is a formula,
// in units of the amplitude), by material (the still water's point, metres along the way, shoreward
// +, 0 the crest's) from SHORE_LIP_BACK behind the crest to the toe ahead: the back face pitched
// forward (SHORE_LIP_SHIFT at the crest), the lip a ribbon of material SHORE_LIP_SHEET long on each
// side rolled by SHORE_LIP_ANGLE round a circle, SHORE_LIP_THICK thick, thinning to its tip, leaving
// the crest a little upward at first and diving as it develops; the wall from under the lip's root
// (tucked back SHORE_LIP_TUCK under the overhang) down SHORE_LIP_DROP; the toe out to the trough.
// Every part is the undisturbed shape at stage 0 (the ribbon a point, the wall and toe the face
// itself) and grows with the stage, so the surface never crosses itself (a test checks it at every
// stage and steepness).
#define SHORE_LIP_BACK 4.0f
#define SHORE_LIP_SHEET 1.6f
#define SHORE_LIP_WALL 1.4f
#define SHORE_LIP_TOE 1.6f
#define SHORE_LIP_ANGLE 2.3562f     // 135 degrees: how far round the lip rolls at the fullest
#define SHORE_LIP_THICK 0.32f
#define SHORE_LIP_SHIFT 2.4f
#define SHORE_LIP_DROP 1.3f
#define SHORE_LIP_LEAN 0.15f
#define SHORE_LIP_TUCK 0.25f

// How far through breaking a wave is (0 to 1 and back), from `limit`, its height over what the depth
// allows (1: just breaking; shoreward it grows as the water shallows, about as the depth to the -5/4):
// the lip growing from where it starts to break to about four fifths of that depth, then collapsing
// by about three fifths into the white water.
SHORE_INLINE float ShoreCurlStage(float limit)
{
    return ShoreSmoothstep(1.0f, 1.35f, limit) * (1.0f - ShoreSmoothstep(1.6f, 2.2f, limit));
}

// How peaked a wave's crest is (ShoreCrestHeight's `q`) at `limit`, its height over what the depth
// allows: a cosine far out (1), narrowing as it nears breaking, narrowest as it breaks (8).
SHORE_INLINE float ShoreCrestPeak(float limit)
{
    return 1.0f + 4.0f * ShoreMin(ShoreMax(limit, 0.0f), 1.0f) + 3.0f * ShoreMin(ShoreMax(limit - 1.0f, 0.0f), 1.0f);
}

// The most peaked crest (ShoreCrestHeight's `q`) that vertices `footprint` metres apart can draw for
// a wave of wavenumber `k`: the crest's width (about pi / (k sqrt q) at half height) must be at
// least four times their footprint (eight of their spacings: fewer across a bump show as facets),
// or they sample it at odd phases and tear the surface into facets (seen as sharp ridges, the author,
// 2026-10-23). 0: no limit.
SHORE_INLINE float ShoreCrestDrawable(float k, float footprint)
{
    if (!(footprint > 0.0f) || !(k > 0.0f))
        return 1e9f;
    const float r = 3.14159265f / (4.0f * k * footprint);
    return ShoreMax(r * r, 1.0f);
}

// The mean of ((1 + cos theta) / 2)^q round a turn (within a third of a percent of the exact value).
SHORE_INLINE float ShoreCrestMean(float q)
{
    return 1.0f / ShoreSqrt(3.14159265f * (q + 0.25f + 0.03f / q));
}

// The height of the water at turning `theta` (radians, 0 the crest), in units of the amplitude, for a
// crest peaked by `q` (1: cos theta): crest to trough 2, the mean 0, the crest higher above the still
// water than the trough is below it as `q` grows (the trough broad and flat).
SHORE_INLINE float ShoreCrestPower(float e, float q)   // e^q for e in 0 to 1, q 1 to 8
{
    float ep = 1.0f;
    for (int i = 0; i < 8; ++i)   // (by whole powers and a last fractional one)
        ep *= i < int(q) ? e : 1.0f;
    const float fraction = q - float(int(q));
    if (fraction > 0.0f && e > 0.0f)
        ep *= ShoreExp(fraction * ShoreLog(e));
    return ep;
}
SHORE_INLINE float ShoreCrestHeight(float theta, float q)
{
    const float e = ShoreMax(0.5f * (1.0f + ShoreCos(theta)), 0.0f);
    return 2.0f * (ShoreCrestPower(e, q) - ShoreCrestMean(q));
}

// ShoreCrestHeight's change per radian of turning (the surface's slope where nothing curls).
SHORE_INLINE float ShoreCrestSlope(float theta, float q)
{
    const float e = ShoreMax(0.5f * (1.0f + ShoreCos(theta)), 0.0f);
    return -q * ShoreCrestPower(e, q - 1.0f) * ShoreSin(theta);
}

// The breaking crest's cross-section at `stage` through breaking (ShoreCurlStage, 0 to 1): where the
// water whose still point is `m` (metres along the way, in units of the amplitude, shoreward +, 0
// the crest's) ends up, `x` along the way and `y` up, in units of the amplitude; `ka`: the wave's
// wavenumber times its amplitude (its steepness), `q`: the crest's peaking (ShoreCrestPeak). Outside
// the window, and at stage 0, the undisturbed wave (ShoreCrestHeight). `inWindow` (0 to 1): how much
// of the designed shape this is (for the shaders' sideways movement).
SHORE_INLINE void ShoreBreakerProfile(float m, float stage, float ka, float q, SHORE_OUT(float) x, SHORE_OUT(float) y, SHORE_OUT(float) inWindow)
{
    const float lipEnd = 2.0f * SHORE_LIP_SHEET + SHORE_LIP_WALL + SHORE_LIP_TOE;
    x = m;
    y = ShoreCrestHeight(-m * ka, q);
    inWindow = 0.0f;
    if (!(stage > 0.0f) || m < -SHORE_LIP_BACK || m > lipEnd)
        return;
    inWindow = stage;
    const float yr = ShoreCrestHeight(0.0f, q);
    const float xr = SHORE_LIP_SHIFT * stage;
    if (m <= 0.0f)
    {
        // The back face and the crest, pitched forward (fading in from the window's back edge).
        const float w = ShoreSmoothstep(-SHORE_LIP_BACK, -SHORE_LIP_BACK + 1.5f, m);
        x = m + w * xr * (1.0f - (-m) / SHORE_LIP_BACK);
        inWindow = stage * w;
        return;
    }
    const float tau = SHORE_LIP_THICK * stage;
    const float dive = -0.2094f + 0.5934f * stage;   // (-12 degrees at first, 22 at the fullest)
    const float sinDive = ShoreSin(dive), cosDive = ShoreCos(dive);
    const float half0 = 0.5f * tau;
    // The wall's top: where the lip's underside comes back to, tucked under the overhang.
    const float topX = xr - SHORE_LIP_TUCK * stage - 2.0f * sinDive * half0;
    const float topY = yr - 2.0f * cosDive * half0;
    if (m <= 2.0f * SHORE_LIP_SHEET)
    {
        // The lip: a ribbon rolled round a circle (its length grows with the stage, its radius fixed),
        // its upper side out to the tip, its underside back to the wall's top.
        const bool upper = m <= SHORE_LIP_SHEET;
        const float t = upper ? m / SHORE_LIP_SHEET : (2.0f * SHORE_LIP_SHEET - m) / SHORE_LIP_SHEET;
        const float side = upper ? 1.0f : -1.0f;
        const float rho = SHORE_LIP_SHEET / SHORE_LIP_ANGLE;
        const float ang = dive + SHORE_LIP_ANGLE * stage * t;
        const float tuck = upper ? 0.0f : SHORE_LIP_TUCK * stage * (1.0f - t);
        const float cx = xr - sinDive * half0 - tuck + rho * (ShoreSin(ang) - sinDive);
        const float cy = yr - cosDive * half0 - rho * (cosDive - ShoreCos(ang));
        const float t2 = t * t;
        const float half = half0 * (1.0f - t2 * t2);   // (thinning to the tip)
        x = cx + side * ShoreSin(ang) * half;
        y = cy + side * ShoreCos(ang) * half;
        return;
    }
    const float faceX0 = 0.0f, faceY0 = yr;   // (the undisturbed crest: the face's top at stage 0)
    if (m <= 2.0f * SHORE_LIP_SHEET + SHORE_LIP_WALL)
    {
        // The wall: the face itself (moved to start under the lip) steepening into a drop.
        const float t = (m - 2.0f * SHORE_LIP_SHEET) / SHORE_LIP_WALL;
        const float bm = t * SHORE_LIP_WALL;
        const float w0x = bm + topX - faceX0, w0y = ShoreCrestHeight(-bm * ka, q) + topY - faceY0;
        const float w1x = topX + SHORE_LIP_LEAN * t, w1y = topY - SHORE_LIP_DROP * t;
        x = w0x + (w1x - w0x) * stage;
        y = w0y + (w1y - w0y) * stage;
        return;
    }
    // The toe: from the wall's foot out to the undisturbed trough.
    const float t = (m - 2.0f * SHORE_LIP_SHEET - SHORE_LIP_WALL) / SHORE_LIP_TOE;
    const float u = ShoreSmoothstep(0.0f, 1.0f, t);
    const float bm = SHORE_LIP_WALL + t * (lipEnd - SHORE_LIP_WALL);
    const float e0x = bm + (1.0f - u) * (topX - faceX0), e0y = ShoreCrestHeight(-bm * ka, q) + (1.0f - u) * (topY - faceY0);
    const float endX = lipEnd, endY = ShoreCrestHeight(-lipEnd * ka, q);
    const float b1x = topX + SHORE_LIP_LEAN, b1y = topY - SHORE_LIP_DROP;
    const float e1x = b1x + (endX - b1x) * u, e1y = b1y + (endY - b1y) * u;
    x = e0x + (e1x - e0x) * stage;
    y = e0y + (e1y - e0y) * stage;
    inWindow = stage * (1.0f - u);
}

// The size of the breaking crest's lip (metres along the way): the tube it rolls round, for deciding
// whether the vertices drawing the water are close enough together to show it.
SHORE_INLINE float ShoreLipSize(float amplitude)
{
    return 2.0f * SHORE_LIP_SHEET / SHORE_LIP_ANGLE * amplitude;
}

// The shore's swell comes in as three trains at slightly different turning rates (water R8a: sets).
// Their sum rises and falls as they drift in and out of step: groups of bigger waves every few waves
// (the first two beat every 11 waves or so), the third at an odd rate so no two groups are alike.
#define SHORE_TRAINS 3
#define SHORE_TRAIN_SHARE_0 0.75f   // each train's share of the swell's amplitude
#define SHORE_TRAIN_SHARE_1 0.45f
#define SHORE_TRAIN_SHARE_2 0.28f
#define SHORE_TRAIN_RATE_0 1.0f     // each train's turning rate, of the swell's
#define SHORE_TRAIN_RATE_1 0.91f
#define SHORE_TRAIN_RATE_2 0.845f

SHORE_INLINE float ShoreTrainShare(int train)
{
    return train == 0 ? SHORE_TRAIN_SHARE_0 : (train == 1 ? SHORE_TRAIN_SHARE_1 : SHORE_TRAIN_SHARE_2);
}
SHORE_INLINE float ShoreTrainRate(int train)
{
    return train == 0 ? SHORE_TRAIN_RATE_0 : (train == 1 ? SHORE_TRAIN_RATE_1 : SHORE_TRAIN_RATE_2);
}

// The trains' amplitudes added up, all in step (the biggest wave of a set), grown by the shoaling at
// `depth` from a swell of deep-water amplitude `amplitude` turning at `omega`.
SHORE_INLINE float ShoreTrainsGrown(float amplitude, float omega, float depth)
{
    float sum = 0.0f;
    for (int train = 0; train < SHORE_TRAINS; ++train)
        sum += amplitude * ShoreTrainShare(train) * ShoreShoaling(omega * ShoreTrainRate(train), depth);
    return sum;
}

// Peeling (R8a): a set's peak isn't at the same point of every crest, since real swell is spread a
// little in direction and the trains of a set come from slightly different ways: the second and
// third trains SHORE_TRAIN_SPREAD either side of the swell's. Along the crest (across `swellWay`,
// unit length; `position` the still water's x, z) their turnings then differ by their along-crest
// wavenumbers (deep-water, kept through the shoaling as the along-shore part is), so the peak, and
// the break with it, slides along the beach as the set comes in (short-crested sets); on a beach
// square to the swell as on any other. Only the swell's own way is used, never the shore map's
// `way`: that is the slope of a travel time relaxed on a grid and wobbles a few degrees from texel
// to texel, which, times the distance from the map's origin, made bands of phase along the way
// (ridges across the wind, 2026-10-23). The offset to a train's turning (radians).
#define SHORE_TRAIN_SPREAD 0.1745f   // radians (10 degrees) the second and third trains' ways differ from the swell's
SHORE_INLINE float ShoreGroupOffset(float omega, int train, float2 position, float2 swellWay)
{
    if (train == 0)
        return 0.0f;
    const float rate = ShoreTrainRate(train);
    const float kDeep = omega * rate * omega * rate / SHORE_GRAVITY;
    const float spread = train == 1 ? SHORE_TRAIN_SPREAD : -SHORE_TRAIN_SPREAD;
    const float across = position.y * swellWay.x - position.x * swellWay.y;
    return kDeep * ShoreSin(spread) * across;
}

// One wave of the shore's (ShoreWaves.hlsli's ShoreSurf: the trains' sum, turned to the way crests
// go): at its turning `theta` (radians, 0 to 2 pi; 0 its crest), its amplitude `a`, wavenumber `k`,
// in `depth` metres of water, at `limit` (its height over what the depth allows: the crest peaks as it
// nears breaking, ShoreCrestPeak, no narrower than vertices `footprint` metres apart can draw:
// ShoreCrestDrawable, 0 for no limit) and `curl` through the curl (ShoreCurlStage, faded where it
// can't be drawn): how far the water there moves along the way (`along`, shoreward +) and up, and how fast
// each changes per metre of still water along the way (for the surface's slope and fold); `lip`: how
// much of the breaking crest's lip the point is (0 to 1).
SHORE_INLINE void ShoreTrain(float theta, float a, float k, float depth, float limit, float curl, float footprint,
    SHORE_OUT(float) along, SHORE_OUT(float) up, SHORE_OUT(float) alongSlope, SHORE_OUT(float) upSlope, SHORE_OUT(float) lip)
{
    const float q = ShoreMin(ShoreCrestPeak(limit), ShoreCrestDrawable(k, footprint));
    const float ka = ShoreMax(k * a, 1e-4f);
    // The still point's place along the way from the crest's, in units of the amplitude (the turning
    // falls by k a metre shoreward).
    const float wrapped = theta > 3.14159265f ? theta - 6.28318531f : theta;
    const float m = -wrapped / ka;
    // The water bunched towards the crests (sideways, as the open sea's choppiness), more near
    // breaking; the breaking crest's own shape takes over within its window. The shape at this
    // point and a small step either side along the way (the slopes by the difference: the shape is
    // a design, and so are its edges).
    const float choppy = ShoreMin(ShoreMax(0.5f + 0.5f * limit, 0.0f), 1.0f);
    if (!(curl > 0.0f))
    {
        // No curl (most of the water: the lips fade a few tens of metres out): the plain peaked wave,
        // its slopes exact (a third of the cost of the shape below, measured a millisecond on the
        // camera's rays at 1114 by 532, 2026-10-23).
        along = choppy * a * ShoreSin(wrapped);
        up = a * ShoreCrestHeight(wrapped, q);
        alongSlope = -choppy * ka * ShoreCos(wrapped);
        upSlope = -ka * ShoreCrestSlope(wrapped, q);
        lip = 0.0f;
        return;
    }
    const float step = 0.02f;
    float alongs[3], ups[3];
    for (int i = 0; i < 3; ++i)
    {
        const float mi = m + float(i - 1) * step;
        float x, y, inWindow;
        ShoreBreakerProfile(mi, curl, ka, q, x, y, inWindow);
        alongs[i] = a * (x - mi) + (1.0f - inWindow) * choppy * a * ShoreSin(-mi * ka);
        ups[i] = a * y;
    }
    along = alongs[1];
    up = ups[1];
    alongSlope = (alongs[2] - alongs[0]) / (2.0f * step * a);
    upSlope = (ups[2] - ups[0]) / (2.0f * step * a);
    const float sheet = 2.0f * SHORE_LIP_SHEET;
    lip = curl > 0.0f && m >= 0.0f && m <= sheet ? curl * (1.0f - ShoreSmoothstep(sheet - 0.4f, sheet, m)) : 0.0f;
}

// The still water's depth where the shore's waves (a swell of deep-water amplitude `amplitude`
// turning at `omega`, both trains in step, square to the shore) first break as they come in: where
// their height grown by the shoaling reaches what the depth allows. 0 with no swell.
SHORE_INLINE float ShoreBreakingDepth(float omega, float amplitude)
{
    if (!(amplitude > 0.0f) || !(omega > 0.0f))
        return 0.0f;
    float shallow = 0.01f, deep = 500.0f;
    for (int i = 0; i < 40; ++i)
    {
        const float h = 0.5f * (shallow + deep);
        if (ShoreTrainsGrown(amplitude, omega, h) > 0.5f * SHORE_BREAKING * h)
            shallow = h;
        else
            deep = h;
    }
    return 0.5f * (shallow + deep);
}

#undef SHORE_INLINE
#undef SHORE_OUT
#undef SHORE_INOUT
#ifdef __cplusplus
} // namespace ray::shader
#else
#undef ShoreSqrt
#undef ShoreTanh
#undef ShoreSinh
#undef ShoreMax
#undef ShoreMin
#undef ShoreExp
#undef ShoreCos
#undef ShoreSin
#undef ShoreLog
#undef ShoreSmoothstep
#endif

#endif // RAY_SHORE_H
