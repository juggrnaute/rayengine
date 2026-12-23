// RayEngine - light meeting one strand of hair (the Hair shading model, decision 0029): a glass-like fibre with a
// coloured inside and scales on its outside that lean towards the tip. Light leaves it four ways: off the outside, the
// white highlight; through it, the glow of hair with the light behind; in, off the far wall and out again, a second
// highlight, coloured and lower down the strand; and after more turns inside than that, all of those together.
// The four ways are Marschner and others' ("Light Scattering from Human Hair Fibers", 2003), the fourth and how each
// is spread along the strand d'Eon and others' ("An Energy-Conserving Hair Reflectance Model", 2011), and the spread
// round it, the roughnesses an artist can use and the colour turned into what the inside soaks up, Chiang and others'
// ("A Practical and Controllable Hair and Fur Model for Production Path Tracing", 2016).
// Directions here are in the strand's own frame: x along it towards the tip, y and z across. `h` is where across its width the
// light met it, -1 to 1. Shared by the C++ side (its tests) and the shaders.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_HAIR_SCATTER_H
#define RAY_HAIR_SCATTER_H

#ifdef __cplusplus
#include <donut/core/math/math.h>
#include <cmath>
namespace ray::shader
{
using namespace donut::math;
#define HAIR_INLINE inline
#define HAIR_OUT(type) type&
using std::asin; using std::atan2; using std::cos; using std::exp; using std::log; using std::sin; using std::sqrt;
#else
#define HAIR_INLINE
#define HAIR_OUT(type) out type
#endif

#define HAIR_PI 3.14159265f
#define HAIR_IOR 1.55f
#define HAIR_WAYS 4          // off it, through it, off the far wall, all the rest

struct HairStrand
{
    float3 absorption;       // what the inside soaks up, per strand's radius
    float  along[HAIR_WAYS]; // how widely each way spreads along the strand (a variance)
    float  around;           // and round it (a logistic's scale)
    float  tilt;             // how far the scales lean, radians
};

HAIR_INLINE float HairSquare(float x) { return x * x; }
HAIR_INLINE float HairRoot(float x) { return sqrt(x > 0.f ? x : 0.f); }
HAIR_INLINE float HairArcSine(float x) { return asin(x < -1.f ? -1.f : (x > 1.f ? 1.f : x)); }
HAIR_INLINE float HairPower(float x, float p) { return x > 0.f ? exp(p * log(x)) : 0.f; }

// One colour's absorption, for hair that looks that colour in a mass of it (Chiang 2016, the fit in section 4.2).
HAIR_INLINE float HairAbsorption(float colour, float around)
{
    const float c = colour < 0.001f ? 0.001f : (colour > 0.995f ? 0.995f : colour);
    const float r = around;
    const float fit = 5.969f - 0.215f * r + 2.532f * r * r - 10.73f * r * r * r + 5.574f * r * r * r * r + 0.245f * r * r * r * r * r;
    return HairSquare(log(c) / fit);
}

// `along` and `around`: roughnesses, 0 to 1. `tilt`: the scales' lean in radians (about 0.035 on a person's hair).
HAIR_INLINE HairStrand MakeHairStrand(float3 colour, float along, float around, float tilt)
{
    const float m = along < 0.05f ? 0.05f : (along > 1.f ? 1.f : along);
    const float n = around < 0.05f ? 0.05f : (around > 1.f ? 1.f : around);
    HairStrand s;
    s.absorption = float3(HairAbsorption(colour.x, n), HairAbsorption(colour.y, n), HairAbsorption(colour.z, n));
    s.along[0] = HairSquare(0.726f * m + 0.812f * m * m + 3.7f * HairPower(m, 20.f));
    s.along[1] = 0.25f * s.along[0];
    s.along[2] = 4.f * s.along[0];
    s.along[3] = s.along[2];
    s.around = 0.626657069f * (0.265f * n + 1.194f * n * n + 5.372f * HairPower(n, 22.f));
    s.tilt = tilt;
    return s;
}

// The log of the modified Bessel function of the first kind, order 0.
HAIR_INLINE float HairLogBessel(float x)
{
    if (x > 12.f)
        return x + 0.5f * (-log(2.f * HAIR_PI) + log(1.f / x) + 1.f / (8.f * x));
    float term = 1.f, sum = 1.f;
    for (int i = 1; i < 14; ++i)
    {
        term *= x * x / (4.f * float(i) * float(i));
        sum += term;
    }
    return log(sum);
}

// How much goes to a height along the strand (d'Eon 2011): between the sines and cosines of the two ways' heights.
HAIR_INLINE float HairAlong(float cosIn, float cosOut, float sinIn, float sinOut, float v)
{
    const float a = cosIn * cosOut / v, b = sinIn * sinOut / v;
    // (sinh(1 / v) with its e^(1 / v) taken out: a smooth strand's would be past what a float holds.)
    return exp(HairLogBessel(a) - b - 1.f / v) / (v * (1.f - exp(-2.f / v)));
}

HAIR_INLINE float HairLogistic(float x, float s)
{
    const float e = exp(-(x < 0.f ? -x : x) / s);
    return e / (s * (1.f + e) * (1.f + e));
}
HAIR_INLINE float HairLogisticSum(float x, float s) { return 1.f / (1.f + exp(-x / s)); }

HAIR_INLINE float HairWrapped(float angle)
{
    while (angle > HAIR_PI) angle -= 2.f * HAIR_PI;
    while (angle < -HAIR_PI) angle += 2.f * HAIR_PI;
    return angle;
}

// How far round the strand way `p` turns light met at `h`, with no roughness.
HAIR_INLINE float HairTurn(int p, float gammaOut, float gammaIn)
{
    return 2.f * float(p) * gammaIn - 2.f * gammaOut + float(p) * HAIR_PI;
}

HAIR_INLINE float HairAround(float phi, int p, float s, float gammaOut, float gammaIn)
{
    const float off = HairWrapped(phi - HairTurn(p, gammaOut, gammaIn));
    return HairLogistic(off, s) / (HairLogisticSum(HAIR_PI, s) - HairLogisticSum(-HAIR_PI, s));
}

HAIR_INLINE float HairFresnel(float cosIn, float ior)
{
    const float sinT = HairRoot(1.f - cosIn * cosIn) / ior, cosT = HairRoot(1.f - sinT * sinT);
    const float s = (cosIn - ior * cosT) / (cosIn + ior * cosT), p = (ior * cosIn - cosT) / (ior * cosIn + cosT);
    return 0.5f * (s * s + p * p);
}

// What the strand does with light leaving towards `out`, worked out once for all the ways light can have come.
struct HairMeeting
{
    float3 share[HAIR_WAYS];   // each way's share of the light, per colour
    float  chance[HAIR_WAYS];  // how often each is drawn
    float  sinOut[HAIR_WAYS];  // the way out's height along the strand, turned by the scales' lean, for each
    float  cosOut[HAIR_WAYS];
    float  phiOut, gammaOut, gammaIn;
};

HAIR_INLINE HairMeeting MeetHair(HairStrand strand, float3 outward, float h)
{
    HairMeeting m;
    const float sinOut = outward.x < -1.f ? -1.f : (outward.x > 1.f ? 1.f : outward.x);
    const float cosOut = HairRoot(1.f - sinOut * sinOut);
    m.phiOut = atan2(outward.z, outward.y);
    m.gammaOut = HairArcSine(h);
    // Inside: bent towards the axis.
    const float cosUp = cosOut > 1e-4f ? cosOut : 1e-4f;
    const float sinUnder = sinOut / HAIR_IOR, cosUnder = HairRoot(1.f - sinUnder * sinUnder);
    const float bent = HairRoot(HAIR_IOR * HAIR_IOR - sinOut * sinOut) / cosUp;
    const float sinGamma = h / bent, cosGamma = HairRoot(1.f - sinGamma * sinGamma);
    m.gammaIn = HairArcSine(sinGamma);
    const float path = 2.f * cosGamma / cosUnder;
    const float3 through = float3(exp(-strand.absorption.x * path), exp(-strand.absorption.y * path), exp(-strand.absorption.z * path));
    const float f = HairFresnel(cosOut * HairRoot(1.f - h * h), HAIR_IOR);
    m.share[0] = float3(f, f, f);
    m.share[1] = through * ((1.f - f) * (1.f - f));
    m.share[2] = m.share[1] * through * f;
    m.share[3] = float3(m.share[2].x * f * through.x / (1.f - through.x * f), m.share[2].y * f * through.y / (1.f - through.y * f),
        m.share[2].z * f * through.z / (1.f - through.z * f));
    float sum = 0.f;
    int p;
    for (p = 0; p < HAIR_WAYS; ++p)
    {
        m.chance[p] = 0.2126f * m.share[p].x + 0.7152f * m.share[p].y + 0.0722f * m.share[p].z;
        sum += m.chance[p];
    }
    for (p = 0; p < HAIR_WAYS; ++p)
    {
        m.chance[p] /= sum;
        // (The lean moves the first highlight towards the root, the light through and the second towards the tip:
        // by two leans, one back and four back, as Marschner measured.)
        const float turn = p == 0 ? 2.f * strand.tilt : (p == 1 ? -strand.tilt : (p == 2 ? -4.f * strand.tilt : 0.f));
        m.sinOut[p] = sinOut * cos(turn) - cosOut * sin(turn);
        const float c = cosOut * cos(turn) + sinOut * sin(turn);
        m.cosOut[p] = c < 0.f ? -c : c;
    }
    return m;
}

// Light arriving from `inward`: what share of it leaves towards the way the meeting was made for (times the cosine, as the
// surfaces' BRDFs give theirs), and the chance HairDraw has of drawing that direction.
HAIR_INLINE float3 HairScattered(HairStrand strand, HairMeeting m, float3 inward, HAIR_OUT(float) chance)
{
    const float sinIn = inward.x, cosIn = HairRoot(1.f - sinIn * sinIn);
    const float phi = atan2(inward.z, inward.y) - m.phiOut;
    float3 light = float3(0.f, 0.f, 0.f);
    chance = 0.f;
    for (int p = 0; p < HAIR_WAYS; ++p)
    {
        const float spread = p < 3 ? HairAround(phi, p, strand.around, m.gammaOut, m.gammaIn) : 1.f / (2.f * HAIR_PI);
        const float to = HairAlong(cosIn, m.cosOut[p], sinIn, m.sinOut[p], strand.along[p]) * spread;
        light += m.share[p] * to;
        chance += m.chance[p] * to;
    }
    return light;
}

// Of that, what glanced off the strand's outside: the white highlight.
HAIR_INLINE float3 HairGlance(HairStrand strand, HairMeeting m, float3 inward)
{
    const float sinIn = inward.x, cosIn = HairRoot(1.f - sinIn * sinIn);
    return m.share[0] * (HairAlong(cosIn, m.cosOut[0], sinIn, m.sinOut[0], strand.along[0])
        * HairAround(atan2(inward.z, inward.y) - m.phiOut, 0, strand.around, m.gammaOut, m.gammaIn));
}

// A direction light could have come from, drawn by how much each sends, from four random numbers.
HAIR_INLINE float3 HairDraw(HairStrand strand, HairMeeting m, float4 u)
{
    int p = 0;
    float left = u.x;
    while (p < HAIR_WAYS - 1 && left >= m.chance[p])
    {
        left -= m.chance[p];
        ++p;
    }
    const float v = strand.along[p];
    const float floorU = u.y < 1e-5f ? 1e-5f : u.y;
    const float cosT = 1.f + v * log(floorU + (1.f - floorU) * exp(-2.f / v));
    const float sinT = HairRoot(1.f - cosT * cosT);
    float sinIn = -cosT * m.sinOut[p] + sinT * cos(2.f * HAIR_PI * u.z) * m.cosOut[p];
    sinIn = sinIn < -1.f ? -1.f : (sinIn > 1.f ? 1.f : sinIn);
    const float cosIn = HairRoot(1.f - sinIn * sinIn);
    float phi;
    if (p < 3)
    {
        const float low = HairLogisticSum(-HAIR_PI, strand.around), high = HairLogisticSum(HAIR_PI, strand.around);
        const float at = low + (high - low) * u.w;
        const float x = -strand.around * log(1.f / at - 1.f);
        phi = m.phiOut + HairTurn(p, m.gammaOut, m.gammaIn) + (x < -HAIR_PI ? -HAIR_PI : (x > HAIR_PI ? HAIR_PI : x));
    }
    else
        phi = m.phiOut + 2.f * HAIR_PI * u.w;
    return float3(sinIn, cosIn * cos(phi), cosIn * sin(phi));
}

#undef HAIR_INLINE
#undef HAIR_OUT

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_HAIR_SCATTER_H
