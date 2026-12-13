// RayEngine - volumetric clouds (lights and sky K4b, decision 0016; docs/research/volumetric-clouds.md):
// the slab of sky they fill, how light scatters off their droplets, and the numbers that make a
// shader's density into how much light the cloud stops. Shared by the shaders (sky/Clouds.hlsli, the
// reference path tracer's walk through them) and the C++ side, which tests it (tests/CloudTests.cpp).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_CLOUD_VOLUME_H
#define RAY_CLOUD_VOLUME_H

#include "sky/CloudGeometry.h"

#ifdef __cplusplus
#include <donut/core/math/math.h>
#include <cmath>
namespace ray::shader
{
using namespace donut::math;
#define CLOUDV_INLINE inline
#define CLOUDV_OUT(type) type&
inline float CloudVExp(float x) { return std::exp(x); }
inline float CloudVSqrt(float x) { return std::sqrt(x); }
inline float CloudVMax(float a, float b) { return a > b ? a : b; }
inline float CloudVMin(float a, float b) { return a < b ? a : b; }
inline float CloudVAtan2(float y, float x) { return std::atan2(y, x); }
inline float CloudVAsin(float x) { return std::asin(x); }
inline float CloudVSin(float x) { return std::sin(x); }
inline float CloudVCos(float x) { return std::cos(x); }
#else
#define CLOUDV_INLINE
#define CLOUDV_OUT(type) out type
#define CloudVExp exp
#define CloudVSqrt sqrt
#define CloudVMax max
#define CloudVMin min
#define CloudVAtan2 atan2
#define CloudVAsin asin
#define CloudVSin sin
#define CloudVCos cos
#endif

// A density of 1 from a volumetric Clouds shader stops this much light a metre: a cumulus's inside
// (water half a gram a cubic metre in droplets about 20 micrometres across: light goes about 20 m
// between droplets). A kilometre of it is opaque; its brightness comes from the light scattering
// hundreds of times inside before it leaves.
#define CLOUD_EXTINCTION 0.05f
#define CLOUD_ALBEDO 0.999f        // the share scattered rather than absorbed (water droplets: nearly all)
#define CLOUD_DROPLET 20.0f        // micrometres across: the droplets the phase function is for
#define CLOUD_DENSITY_MOST 4.0f    // no density counts for more than this (a bound for the tracking)
#define CLOUD_REACH 60000.0f       // metres along a ray the clouds are followed: further off, the sky's haze
#define CLOUD_SEGMENT 250.0f       // metres of a ray each bound on the clouds' density covers (the column query)
#define CLOUD_ROULETTE_BELOW 0.1f  // the sun's tracking plays Russian roulette once less than this gets through

// Russian roulette for the share of light `kept` so far by ratio tracking, `u` a random number 0 to 1:
// once it's below CLOUD_ROULETTE_BELOW, the tracking goes on only by chance (kept / that of the
// time) and then as if that much got through, else stops with none. On average the same share,
// but deep in a cloud, where little light gets through, it stops after a few steps instead of
// tracking on through the whole cloud. Returns the share to go on with (0: stop).
CLOUDV_INLINE float CloudKeptRoulette(float kept, float u)
{
    if (kept >= CLOUD_ROULETTE_BELOW)
        return kept;
    return u * CLOUD_ROULETTE_BELOW < kept ? CLOUD_ROULETTE_BELOW : 0.0f;
}

// How much of the clouds is left `distance` metres away across the ground from the camera: all near
// by, none at CLOUD_REACH, fading as the square (as the flat layer fades into the haze). The
// reference and the real-time passes both thin the clouds so, so far-off clouds end the same way.
CLOUDV_INLINE float CloudDistanceFade(float distance)
{
    const float left = CloudVMax(1.0f - distance / CLOUD_REACH, 0.0f);
    return left * left;
}

// ---- The cloud panorama (lights and sky K4b-2): the volumetric clouds as seen from the camera, one
// texel per direction over the sky above the horizon, for every real-time pass to read. Across, the
// way round (as the sky map's); up, the square root of the elevation's share of a right angle, so the
// texels crowd towards the horizon, where clouds are far off and small. ----
// ---- The cover map (2026-10-24; sky/CloudCover.hlsl): where a volumetric Clouds shader's layers
// have cloud, seen from above (each layer's 2D cover, 0 to 1, a channel each: four layers), made
// from the shader itself (CloudInput.height -4) over a square round the camera, so that marching
// through empty sky reads a texture instead of working the pattern out from noise at every step
// (four fifths of the panorama's work went there). Remade when the clouds' settings change, the
// camera has gone CLOUD_COVER_MOVE from its middle, or the wind has carried the clouds that far.
#define CLOUD_COVER_SIZE 2048          // texels across
#define CLOUD_COVER_SPAN 140000.0f     // metres across: twice CLOUD_REACH and a margin (about 68 m a texel)
#define CLOUD_COVER_MOVE 10000.0f      // metres the camera or the clouds may move before it's remade
#define CLOUD_COVER_ROWS 64u           // rows made a frame (the whole of it in 32 frames)

// Where a world position (x, z) is in the cover map centred on `centre`: 0 to 1 across it.
CLOUDV_INLINE float2 CloudCoverUv(float2 position, float2 centre)
{
    return (position - centre) / CLOUD_COVER_SPAN + 0.5f;
}

// The world position (x, z) of a texel's middle.
CLOUDV_INLINE float2 CloudCoverPosition(float2 texel, float2 centre)
{
    return centre + ((texel + 0.5f) / float(CLOUD_COVER_SIZE) - 0.5f) * CLOUD_COVER_SPAN;
}

// The panorama's pass's flags (sky/CloudPanorama.hlsl, PanoramaConstants::flags): half the rate (half
// the blocks a frame, the odd rows' or the even rows'), and measurements (View > Debug >
// Measurements): their light worked out at every step (what keeping it saves).
#define CLOUD_PANORAMA_HALF 1u
#define CLOUD_PANORAMA_ODD 2u
#define CLOUD_PANORAMA_LIGHT_EVERY_STEP 16u   // (a measurement: the light worked out at every step, as before)
#define CLOUD_PANORAMA_COARSE_NEAR 32u   // (a measurement: the steps near by as far off, as before: CLOUD_NEAR_STEP, _LONG)
#define CLOUD_PANORAMA_FILL_SHAPE 64u   // (Fill) the clouds changed, not just their light: their shape filled in too
#define CLOUD_LIGHT_KEEP 0.3f   // the panorama keeps the clouds' light once less of the sky than this shows through
#define CLOUD_NEAR_STEP 0.003f  // inside cloud, the panorama's steps at most this share of the distance (6 m at 2 km)
#define CLOUD_NEAR_LONG 0.02f
#define CLOUD_THIN_STEP_DEPTH 0.15f   // in thin cloud the panorama's steps lengthen until each dims the light by about this
#define CLOUD_THIN_STEP_MOST 8.0f     // ... to at most this many times as long
// The real-time light where the cloud is thin (in the crevices between its lumps, at its edges),
// cut towards how thin: by CLOUD_THIN_DARKENING where it's clear, none from a density of
// CLOUD_THIN_FULL on. Light scattered again and again inside a cloud leaks out of its thin parts, so
// they're darker than its dense lumps; without it the lumps showed no light and shade between them
// and the clouds looked flat (2026-10-25: "these clouds look comparatively flat, with much
// less outline variation, value contrast"). Not in the reference, which scatters the light for real.
#define CLOUD_THIN_DARKENING 0.6f
// The real-time light's look at the far part of the sun's way through the slab (sky/Clouds.hlsli,
// CloudSunDepth): this many samples along it, and at most this much optical depth from it.
#define CLOUD_SUN_FAR_SAMPLES 3
#define CLOUD_SUN_FAR_DEPTH 6.0f
#define CLOUD_THIN_FULL 1.5f   // (1 / CLOUD_THIN_FULL: the density a cloud's thin parts are lit fully from)   // through clear sky, its long steps at most this share (40 m at 2 km; 200 m from 10 km)

#define CLOUD_PANORAMA_WIDTH 2048
#define CLOUD_PANORAMA_HEIGHT 1024
#define CLOUD_PANORAMA_STEP 8u   // one texel in 8 x 8 drawn a frame: the whole of it every 64 frames (about a second)

CLOUDV_INLINE float2 CloudPanoramaUv(float3 dir)
{
    const float elevation = CloudVAsin(CloudVMax(CloudVMin(dir.y, 1.0f), 0.0f));
    return float2(CloudVAtan2(dir.z, dir.x) * (0.5f / 3.14159265f) + 0.5f, CloudVSqrt(elevation * (2.0f / 3.14159265f)));
}

CLOUDV_INLINE float3 CloudPanoramaDirection(float2 uv)
{
    const float azimuth = (uv.x - 0.5f) * (2.0f * 3.14159265f);
    const float elevation = uv.y * uv.y * (0.5f * 3.14159265f);
    const float level = CloudVCos(elevation);
    return float3(level * CloudVCos(azimuth), CloudVSin(elevation), level * CloudVSin(azimuth));
}

// The span of a ray from `origin` along `dir` (unit length) inside the slab between `base` and `top`
// metres up (shells over the planet, as the layer: CloudGeometry.h), the first stretch only, cut at
// CLOUD_REACH: `enter` and `leave` metres along it. False if it doesn't cross the slab ahead.
CLOUDV_INLINE bool CloudSlabSpan(float3 origin, float3 dir, float base, float top, CLOUDV_OUT(float) enter, CLOUDV_OUT(float) leave)
{
    enter = 0.0f;
    leave = -1.0f;
    const float r0 = CLOUD_PLANET_RADIUS + origin.y;
    const float b = r0 * dir.y;
    // Each shell's crossings, t = -b -+ sqrt(b^2 - c), c = r0^2 - r^2 written to keep its precision.
    const float cTop = (origin.y - top) * (2.0f * CLOUD_PLANET_RADIUS + origin.y + top);
    const float discTop = b * b - cTop;
    if (discTop < 0.0f)
        return false;
    const float rootTop = CloudVSqrt(discTop);
    // (The two roots by the stable form: q = -(b + sign(b) root), then q and c / q.)
    const float qTop = b > 0.0f ? -(b + rootTop) : -(b - rootTop);
    float topNear = qTop, topFar = qTop != 0.0f ? cTop / qTop : 0.0f;
    if (topNear > topFar) { const float s = topNear; topNear = topFar; topFar = s; }
    if (topFar <= 0.0f)
        return false;   // (above it, looking away)
    float from = CloudVMax(topNear, 0.0f);
    float to = topFar;
    const float cBase = (origin.y - base) * (2.0f * CLOUD_PLANET_RADIUS + origin.y + base);
    const float discBase = b * b - cBase;
    if (discBase > 0.0f)
    {
        const float rootBase = CloudVSqrt(discBase);
        const float qBase = b > 0.0f ? -(b + rootBase) : -(b - rootBase);
        float baseNear = qBase, baseFar = qBase != 0.0f ? cBase / qBase : 0.0f;
        if (baseNear > baseFar) { const float s = baseNear; baseNear = baseFar; baseFar = s; }
        if (baseNear > from)
            to = CloudVMin(to, baseNear);      // (down out through the base first)
        else if (baseFar > from)
            from = CloudVMax(from, baseFar);   // (starting under the base: in through it)
    }
    from = CloudVMin(from, CLOUD_REACH);
    to = CloudVMin(to, CLOUD_REACH);
    if (!(to > from))
        return false;
    enter = from;
    leave = to;
    return true;
}

// ---- How a droplet scatters light (Jendersie and d'Eon, "An Approximate Mie Scattering Function for
// Fog and Cloud Rendering", 2023): a Henyey-Greenstein lobe blended with Draine's, fitted to the
// droplets' size; within about 5% of the true (Mie) curve: the narrow bright peak round the sun and
// the silver lining, and the light scattered back (the glory's side). ----

// Draine's phase function of `cosTheta` (between the light's way on and the scattered way), with
// asymmetry `g` and `alpha` (0: Henyey-Greenstein's), per steradian.
CLOUDV_INLINE float CloudDraine(float cosTheta, float g, float alpha)
{
    const float g2 = g * g;
    const float d = CloudVMax(1.0f + g2 - 2.0f * g * cosTheta, 1e-6f);
    return (1.0f - g2) / (4.0f * 3.14159265f * d * CloudVSqrt(d)) * (1.0f + alpha * cosTheta * cosTheta)
        / (1.0f + alpha * (1.0f + 2.0f * g2) / 3.0f);
}

// The fit's four numbers for droplets `diameter` micrometres across (5 to 50).
struct CloudMie
{
    float gHg;
    float gDraine;
    float alpha;
    float wDraine;
};

CLOUDV_INLINE CloudMie CloudMieFor(float diameter)
{
    CloudMie m;
    m.gHg = CloudVExp(-0.0990567f / (diameter - 1.67154f));
    m.gDraine = CloudVExp(-2.20679f / (diameter + 3.91029f) - 0.428934f);
    m.alpha = CloudVExp(3.62489f - 8.29288f / (diameter + 5.52825f));
    m.wDraine = CloudVExp(-0.599085f / (diameter - 0.641583f) - 0.665888f);
    return m;
}

// The clouds' phase function (CLOUD_DROPLET), per steradian: how much of the light arriving along
// a way is scattered at angle `cosTheta` from it.
CLOUDV_INLINE float CloudPhaseMie(float cosTheta)
{
    const CloudMie m = CloudMieFor(CLOUD_DROPLET);
    return (1.0f - m.wDraine) * CloudDraine(cosTheta, m.gHg, 0.0f) + m.wDraine * CloudDraine(cosTheta, m.gDraine, m.alpha);
}

// A cosine drawn from Henyey-Greenstein's function of asymmetry `g`, `u` a random number 0 to 1.
CLOUDV_INLINE float CloudHgCosine(float g, float u)
{
    if (g < 1e-4f && g > -1e-4f)
        return 1.0f - 2.0f * u;
    const float s = (1.0f - g * g) / (1.0f - g + 2.0f * g * u);
    const float c = (1.0f + g * g - s * s) / (2.0f * g);
    return CloudVMax(CloudVMin(c, 1.0f), -1.0f);
}

// Whether a cosine drawn from the Henyey-Greenstein lobe of Draine's asymmetry is kept (`u` a random
// number 0 to 1): drawing again until one is, the cosines kept follow Draine's function exactly
// (rejection by its (1 + alpha cos^2) factor; about 6 draws in 10 are kept). Then a scattering's
// direction follows CloudPhaseMie exactly and the walk's paths keep their weight: weighing each by
// the two functions' ratio instead, as many as a thick cloud's hundreds of scatterings multiply
// spreads the paths' weights wildly (a grainy, too dark reference).
CLOUDV_INLINE bool CloudDraineKeeps(float cosTheta, float u)
{
    const CloudMie m = CloudMieFor(CLOUD_DROPLET);
    return u * (1.0f + m.alpha) < 1.0f + m.alpha * cosTheta * cosTheta;
}

// Whether a scattering takes Draine's lobe (`u` a random number 0 to 1), else Henyey-Greenstein's.
CLOUDV_INLINE bool CloudPhaseTakesDraine(float u)
{
    return u < CloudMieFor(CLOUD_DROPLET).wDraine;
}

// ---- The real-time light's stand-in for scattering again and again (sky/Clouds.hlsli,
// CloudVolumeLight; Wrenninge's octaves): the sun's light reaching a point through `depth` of cloud
// (optical depth) and scattered at `cosTheta` towards the viewer, as CLOUD_ORDERS copies, each
// CLOUD_ORDER_STRENGTH as strong as the one before, its depth CLOUD_ORDER_DIMMING as deep, and its
// phase CLOUD_ORDER_FORWARD as much the droplets' (the rest even), per steradian. The numbers were
// fitted to light traced from the sun, scattering as the reference does, through two kinds of cloud
// at once: single heaps about a kilometre across lit from the side (where light escapes out of
// their sides, so their shaded sides are dark), and endless uniform slabs 300 m to 2.5 km deep seen
// from below (where it can't, so their bellies are brighter), at Density 1 and 4. First fitted to the
// slabs alone, the light glowed evenly through a heap at three times the truth: flat, too bright
// clouds. The second fit (dimming 0.35, strength 0.7, forward 0.6) still left the last copies hardly
// dimmed at all, a glow everywhere inside: at Density 4 a heap's sunlit side only 11 times its shaded
// side where the truth is over a thousand, which drew evenly white clouds (2026-10-24: "the
// clouds not looking super realistic"). Now (a search over the numbers, weighted to the heaps) a
// heap's sunlit side is about 1.1 to 2.3 times the truth and its light against its shade about the
// truth's (12 against 19 to 28 at Density 1, the traced truth being noisy there; 1000 against 1160 at 4); slabs 0.25 to 0.5 times, a
// 2.5 km deck 2.6 (was 23) (tests/CloudTests.cpp). The octaves can't tell a heap from a deck
// (nothing here knows a cloud's size): decks come out darker than they should. ----
#define CLOUD_ORDERS 6
#define CLOUD_ORDER_STRENGTH 0.9f
#define CLOUD_ORDER_DIMMING 0.5f
#define CLOUD_ORDER_FORWARD 0.7f
// The most the droplets' phase counts for in the real-time light: its value 1.5 degrees from the sun.
// Within that the droplets' forward peak climbs to thousands (a third of their scattering lies within
// a degree of straight on), far narrower than a texel of the sky maps this light is drawn into: a
// low sun behind cloud edges drew a patch of texels each as bright as the peak's very top, which
// lit the whole scene a hundred times over through the sky's light and bloomed it white (the author,
// 2026-10-24: "it turns sort of red right as sun angle goes below 0 and then goes completely
// white"; View > Debug > Find Bad Pixels found the cloud panorama at its limit beside the sun).
// The peak is the sun seen through thin cloud, which the sun's own light (dimmed by the clouds)
// already draws.
#define CLOUD_PHASE_MOST_SEEN 23.0f

// The sky's light inside the cloud, per unit of its radiance and of scattering: how much reaches a
// point under `depthUp` of cloud (the optical depth straight up to the slab's top). Fitted the same
// way, to sky light walked down through uniform slabs (100 m to 2.5 km: within about 10%): under
// 2.5 km of cumulus a twentieth of it, so a thick cloud's belly is dark.
#define CLOUD_SKY_SHARE 0.76f
#define CLOUD_SKY_DIMMING 0.03f
#define CLOUD_SKY_FLOOR 0.02f

CLOUDV_INLINE float CloudSkyShare(float depthUp)
{
    return CLOUD_SKY_SHARE * CloudVExp(-CLOUD_SKY_DIMMING * depthUp) + CLOUD_SKY_FLOOR;
}

// The light the ground sends up into the clouds' bases, per steradian: the sun's and the sky's light
// on it (`skyLight`: the sky's radiance), CLOUD_GROUND_ALBEDO of it reflected, evenly. A thick cloud's
// base is lit by little else (the sun's way through is long, the sky above is hidden), and without it
// the bases of Density 4 clouds came out black beside their lit parts (2026-10-25: "the dark
// undersides of clouds are a problem"). Seen through cloud below the point as the sky's light is seen
// through cloud above it (CloudSkyShare). The real ground under the clouds isn't known here: a tenth,
// land under forest and fields (0.2, open grass or sand, lit the bases as brightly as the sky and
// flattened their shading away in tools/cloudsim).
#define CLOUD_GROUND_ALBEDO 0.1f

CLOUDV_INLINE float3 CloudGroundLight(float3 sunIrradiance, float3 sunDir, float3 skyLight)
{
    return CLOUD_GROUND_ALBEDO * (sunIrradiance * (CloudVMax(sunDir.y, 0.0f) / 3.14159265f) + skyLight);
}

CLOUDV_INLINE float CloudOctaves(float depth, float cosTheta)
{
    const float mie = CloudVMin(CloudPhaseMie(cosTheta), CLOUD_PHASE_MOST_SEEN);
    float orders = 0.0f;
    float strength = 1.0f;
    float dimming = 1.0f;
    float forward = 1.0f;
    for (int k = 0; k < CLOUD_ORDERS; ++k)
    {
        orders += strength * CloudVExp(-depth * dimming) * ((1.0f - forward) * (1.0f / (4.0f * 3.14159265f)) + forward * mie);
        strength *= CLOUD_ORDER_STRENGTH;
        dimming *= CLOUD_ORDER_DIMMING;
        forward *= CLOUD_ORDER_FORWARD;
    }
    return orders;
}

#undef CLOUDV_INLINE
#undef CLOUDV_OUT
#ifdef __cplusplus
} // namespace ray::shader
#else
#undef CloudVExp
#undef CloudVSqrt
#undef CloudVMax
#undef CloudVMin
#undef CloudVAtan2
#undef CloudVAsin
#undef CloudVSin
#undef CloudVCos
#endif

#endif // RAY_CLOUD_VOLUME_H
