// RayEngine - the sun's glitter on the sea (water R7; Cox and Munk, "Measurement of the roughness
// of the sea surface from photographs of the sun's glitter", 1954): far off, a pixel covers many
// waves too small to draw, each a facet tilted a little; the sun's reflection reaches the eye from
// those tilted just so (half way between the eye and the sun). Their share, from the slopes'
// covariance, spreads the sun's light into the long glitter path on the sea. Shared by the camera's
// pass (lighting/GBufferInitial.hlsl's SunGlitter) and the tests (all of the sun's light reflected
// goes somewhere: the share over every way to the eye adds up to 1).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_GLITTER_H
#define RAY_GLITTER_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
#include <cmath>
#include <cstdint>
#include <cstring>
namespace ray::shader
{
using namespace donut::math;
#define GLITTER_INLINE inline
#define GLITTER_OUT(type) type&
inline float GlitterExp(float x) { return std::exp(x); }
inline float GlitterSqrt(float x) { return std::sqrt(x); }
inline float GlitterLog(float x) { return std::log(x); }
inline float GlitterCos(float x) { return std::cos(x); }
inline float GlitterFloor(float x) { return std::floor(x); }
inline float GlitterLog2(float x) { return std::log2(x); }
inline float GlitterExp2(float x) { return std::exp2(x); }
inline float GlitterFrac(float x) { return x - std::floor(x); }
inline uint32_t GlitterAsUint(float x) { uint32_t u; std::memcpy(&u, &x, 4); return u; }
#else
#define GLITTER_INLINE
#define GLITTER_OUT(type) out type
#define GlitterExp exp
#define GlitterSqrt sqrt
#define GlitterLog log
#define GlitterCos cos
#define GlitterFloor floor
#define GlitterLog2 log2
#define GlitterExp2 exp2
#define GlitterFrac frac
#define GlitterAsUint asuint
#endif

// How much of the sun's light (irradiance, times the facets' reflectance) leaves the surface towards
// `toEye`, per steradian: the share of facets tilted to the half way `h` between `toEye` and `toSun`
// (all unit length), their slopes (about the resolved surface's `normal`) a Gaussian of covariance
// `spread` (x x, z z, x z), over the foreshortening. `reach`: how many spreads out that facet is,
// squared (0 at the middle; large: nothing to see).
GLITTER_INLINE float GlitterShare(float3 toEye, float3 toSun, float3 normal, float3 spread, GLITTER_OUT(float) reach)
{
    reach = 1.0e30f;
    float3 h = toEye + toSun;
    const float length = GlitterSqrt(h.x * h.x + h.y * h.y + h.z * h.z);
    if (!(length > 1e-6f) || normal.y < 0.05f)
        return 0.0f;
    h = h * (1.0f / length);
    const float cosView = toEye.x * normal.x + toEye.y * normal.y + toEye.z * normal.z;
    const float cosTilt = h.x * normal.x + h.y * normal.y + h.z * normal.z;
    const float det = spread.x * spread.y - spread.z * spread.z;
    if (h.y < 0.02f || cosView <= 0.0f || cosTilt <= 0.0f || !(det > 1e-12f))
        return 0.0f;
    // (The facet's slope, from the resolved surface's.)
    const float dx = -h.x / h.y + normal.x / normal.y;
    const float dz = -h.z / h.y + normal.z / normal.y;
    reach = (spread.y * dx * dx - 2.0f * spread.z * dx * dz + spread.x * dz * dz) / det;
    const float share = GlitterExp(-0.5f * reach) / (6.28318531f * GlitterSqrt(det));
    return share / (4.0f * (cosView > 0.05f ? cosView : 0.05f) * cosTilt * cosTilt * cosTilt * cosTilt);
}

// The sky's reflection off those facets, averaged without noise: nine fixed facets (a 3 x 3
// Gauss-Hermite rule: at 0 and +-sqrt(3) spreads, weights 2/3 and 1/6 an axis), tap `i` (0 to 8). Its
// slope's offset from the resolved surface's for slopes of covariance `spread` (x x, z z, x z), and its
// weight (the nine add up to 1, and their offsets' covariance is `spread`).
GLITTER_INLINE float2 GlitterSkyTap(uint i, float3 spread, GLITTER_OUT(float) weight)
{
    const float node[3] = { -1.7320508f, 0.0f, 1.7320508f };
    const float share[3] = { 1.0f / 6.0f, 2.0f / 3.0f, 1.0f / 6.0f };
    const uint a = i % 3u, b = i / 3u;
    weight = share[a] * share[b];
    // (Shaped to the covariance by its Cholesky factor.)
    const float l11 = GlitterSqrt(spread.x > 0.0f ? spread.x : 0.0f);
    const float l21 = l11 > 0.0f ? spread.z / l11 : 0.0f;
    const float rest = spread.y - l21 * l21;
    const float l22 = GlitterSqrt(rest > 0.0f ? rest : 0.0f);
    return float2(l11 * node[a], l21 * node[a] + l22 * node[b]);
}

// ---- Glints (water R8e): the glitter as separate sparks of the sun ----
// The glitter above is the average over every facet a pixel covers: right far off, where a pixel
// covers thousands, but near the camera the sun's path on real water is made of separate sparks, a
// facet at a time catching the sun and letting it go. A random facet each frame was noise (R7); the
// sparks here are counted (after Deliot and Belcour's glinty microfacets, 2023): the water is cut
// into cells fixed to it (in the world), each holding a number of facets that catch the sun drawn from
// how many it should hold on average (a Poisson count, from its hash), new every 1 / GLINT_CHANGES of
// a second, each cell at its own moment, fading from one count to the next. The pixel's glitter is
// the average times the count over the number expected: 1 on average, so far off (many facets) it
// is the average itself and the path keeps its shape, while near the camera most cells hold none and a
// few hold one, as bright as the sun mirrored in a facet can make the pixel.
#define GLINT_DENSITY 10000.0f  // facets a square metre (capillary ripples about a centimetre apart)
#define GLINT_FACET 0.01f       // metres: a facet's size (1 / sqrt(GLINT_DENSITY)): no cell is smaller, so
                                // near the camera a spark covers the pixels its ripple does, and looks
                                // bigger the nearer it is (with cells only a pixel across, every spark was
                                // a pixel at every distance: 2026-10-23, "the glints are as big in
                                // the distance as they are nearby which feels off")
#define GLINT_CHANGES 8.0f      // times a second a cell's facets turn (a capillary ripple's period, about a tenth of a second)

// The share of facets tilted to catch the sun's disc (angular radius `discRadius`) towards `toEye`,
// from the glitter's `share` (GlitterShare, which spread the disc into the facets' slopes): the
// facets' slope density there times the area of slopes whose half way falls in the disc.
GLITTER_INLINE float GlintCatching(float share, float3 toEye, float3 toSun, float3 normal, float discRadius)
{
    float3 h = toEye + toSun;
    const float length = GlitterSqrt(h.x * h.x + h.y * h.y + h.z * h.z);
    if (!(length > 1e-6f) || !(share > 0.0f))
        return 0.0f;
    h = h * (1.0f / length);
    const float cosView = toEye.x * normal.x + toEye.y * normal.y + toEye.z * normal.z;
    const float cosTilt = h.x * normal.x + h.y * normal.y + h.z * normal.z;
    // (share = density / (4 cosView cosTilt^4); the disc's half ways span pi R^2 / 4 steradians,
    // pi R^2 / (4 cosTilt^3) of slopes.)
    const float caught = share * (cosView > 0.05f ? cosView : 0.05f) * cosTilt * 3.14159265f * discRadius * discRadius;
    return caught < 1.0f ? caught : 1.0f;
}

// A hash of three whole numbers to a number from 0 to 1 (PCG's).
GLITTER_INLINE float GlintHash(uint32_t a, uint32_t b, uint32_t c)
{
    uint32_t v = a * 747796405u + 2891336453u;
    v ^= b * 2654435769u;
    v = v * 747796405u + 2891336453u;
    v ^= c * 3266489917u;
    v = ((v >> ((v >> 28u) + 4u)) ^ v) * 277803737u;
    v = (v >> 22u) ^ v;
    return float(v >> 8u) * (1.0f / 16777216.0f);
}

// A count drawn from a Poisson law of mean `mean`, over the mean (1 on average), from two numbers
// from 0 to 1. Small means counted out exactly; large ones near enough by a normal law.
GLITTER_INLINE float GlintCountRatio(float mean, float u1, float u2)
{
    if (!(mean > 0.0f))
        return 0.0f;
    if (mean > 32.0f)
    {
        const float z = GlitterSqrt(-2.0f * GlitterLog(u1 > 1e-7f ? u1 : 1e-7f)) * GlitterCos(6.28318531f * u2);
        const float r = 1.0f + z / GlitterSqrt(mean);
        return r > 0.0f ? r : 0.0f;
    }
    float term = GlitterExp(-mean), sum = term;
    float k = 0.0f;
    for (int i = 0; i < 80 && u1 > sum; ++i)
    {
        k += 1.0f;
        term *= mean / k;
        sum += term;
    }
    return k / mean;
}

// A spark's shape in its cell (2026-11-16: "glints are a bit blocky and square"; a cell lit
// evenly showed as the square it is wherever it covered several pixels): a soft round dot, 0.35 to 0.5
// of the cell in radius, somewhere it fits whole, both from the cell's hash for this turn (`seed`), so
// sparks differ in size and don't sit on the grid's lines. `inCell`: where in the cell (0 to 1 each
// way). Over the cell it averages 1 (the dot brighter than the even cell by what it leaves dark).
GLITTER_INLINE float GlintDot(float2 inCell, uint32_t ix, uint32_t iz, uint32_t seed)
{
    const float radius = 0.35f + 0.15f * GlintHash(ix, iz, seed + 2u);
    const float room = 1.0f - 2.0f * radius;
    const float dx = inCell.x - (radius + room * GlintHash(ix, iz, seed + 3u));
    const float dz = inCell.y - (radius + room * GlintHash(iz, ix, seed + 4u));
    float edge = (GlitterSqrt(dx * dx + dz * dz) / radius - 0.7f) * (1.0f / 0.3f);   // (soft over its outer third)
    edge = edge < 0.0f ? 0.0f : (edge > 1.0f ? 1.0f : edge);
    // (0.727: the share of the dot's disc its soft edge leaves, so the cell's average stays 1.)
    return (1.0f - edge * edge * (3.0f - 2.0f * edge)) / (0.727f * 3.14159265f * radius * radius);
}

// One cell size's count over the number expected at the still water's point `position` (x, z), cells
// `cell` metres across (`level`: which size, for the hash), `perArea` catching facets a square
// metre, at `time` seconds: the cell's count fading from one turn of its facets to the next.
// `round` (0 to 1): how much each count shows as a round dot in its cell (GlintDot) rather than
// evenly over it.
GLITTER_INLINE float GlintLevel(float2 position, float cell, int level, float perArea, float time, float round)
{
    const float cx = GlitterFloor(position.x / cell), cz = GlitterFloor(position.y / cell);
    const uint32_t ix = uint32_t(int(cx)), iz = uint32_t(int(cz)), il = uint32_t(level + 64);
    const float mean = perArea * cell * cell;
    // (Each cell turns at its own moment, so the water doesn't flash all at once.)
    const float turns = time * GLINT_CHANGES + GlintHash(ix, iz, il ^ 0x9e3779b9u);
    const float whole = GlitterFloor(turns);
    float fade = turns - whole;
    fade = fade * fade * (3.0f - 2.0f * fade);
    const uint32_t t0 = uint32_t(int(whole)), t1 = t0 + 1u;
    float a = GlintCountRatio(mean, GlintHash(ix, iz, il * 131u + t0 * 7919u), GlintHash(iz, ix, il * 137u + t0 * 7919u + 1u));
    float b = GlintCountRatio(mean, GlintHash(ix, iz, il * 131u + t1 * 7919u), GlintHash(iz, ix, il * 137u + t1 * 7919u + 1u));
    if (round > 0.0f)
    {
        // (Each turn's spark its own dot: one fades out where it was as the next fades in elsewhere.)
        const float2 inCell = float2(position.x / cell - cx, position.y / cell - cz);
        if (a > 0.0f)
            a *= 1.0f + round * (GlintDot(inCell, ix, iz, il * 139u + t0 * 7919u) - 1.0f);
        if (b > 0.0f)
            b *= 1.0f + round * (GlintDot(inCell, ix, iz, il * 139u + t1 * 7919u) - 1.0f);
    }
    return a + (b - a) * fade;
}

// How round a cell's sparks are drawn for a pixel `footprint` metres across: not at all while the
// cell is under two pixels across (a dot inside a pixel or two would only be noise from frame to
// frame, and far off, where no cell is bigger, the path stays smooth), fully from three.
GLITTER_INLINE float GlintRound(float cell, float footprint)
{
    const float r = cell / footprint - 2.0f;
    return r < 0.0f ? 0.0f : (r > 1.0f ? 1.0f : r);
}

// What the glitter's average is multiplied by at the still water's point `position` (x, z), for a
// pixel `footprint` metres across, where a share `catching` of the facets catch the sun (GlintCatching)
// at `time` seconds: the counts of cells about a pixel across, but never smaller than a facet
// (GLINT_FACET: near the camera the pixels a ripple covers share its spark, a round dot: GlintDot), two sizes a power of
// two apart blended, so nothing jumps as the camera moves, over the numbers expected; no more than
// `most` (the sun mirrored by a facet filling the pixel: brighter is impossible).
GLITTER_INLINE float GlintRatio(float2 position, float footprint, float catching, float time, float most)
{
    const float perArea = GLINT_DENSITY * catching;
    if (!(perArea > 0.0f) || !(footprint > 0.0f))
        return 1.0f;
    const float size = GlitterLog2(footprint > GLINT_FACET ? footprint : GLINT_FACET);
    const float lower = GlitterFloor(size);
    const float blend = size - lower;
    const int level = int(lower);
    const float cellA = GlitterExp2(lower), cellB = GlitterExp2(lower + 1.0f);
    const float a = GlintLevel(position, cellA, level, perArea, time, GlintRound(cellA, footprint));
    const float b = GlintLevel(position, cellB, level + 1, perArea, time, GlintRound(cellB, footprint));
    const float r = a + (b - a) * blend;
    return r < most ? r : most;
}

#undef GLITTER_INLINE
#undef GLITTER_OUT
#ifdef __cplusplus
} // namespace ray::shader
#else
#undef GlitterExp
#undef GlitterSqrt
#undef GlitterLog
#undef GlitterCos
#undef GlitterFloor
#undef GlitterLog2
#undef GlitterExp2
#undef GlitterFrac
#undef GlitterAsUint
#endif

#endif // RAY_GLITTER_H
