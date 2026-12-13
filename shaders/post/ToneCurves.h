// RayEngine - tone mapping (post effects; 2026-10-15): turning the scene's light (linear,
// any brightness) into what a screen can show (0 to 1), as the Tone Mapping component chooses
// (spec 03, "Tone mapping"):
//   AgX, the default: bright, saturated lights fade gracefully to white instead of clipping to a
//     flat hue (a sunset's sun, a neon tube), as Blender's default. After Troy Sobotka's AgX: an
//     "inset" towards white, a log encoding of 16.5 stops, a sigmoid (Benjamin Wrensch's
//     6th-order fit of the curve), the inset undone ("outset"), and the result back to linear.
//   Neutral: Khronos PBR Neutral, for judging materials: colours below 0.8 stay exactly as they
//     are, only highlights compress (towards white).
//   ACES: the familiar filmic look (Stephen Hill's fit of ACES's RRT and sRGB ODT).
//   None: clamped, nothing else.
//   Reinhard: each colour c / (1 + c), the engine's first, placeholder curve (before 2026-10-15);
//     soft, flat highlights (2026-10-25: "I liked the look").
// Each written here from the published method, in Rec.709 (the renderer's linear colours). The
// result is linear display light; the post pass encodes it as sRGB. Shared by the C++ side (its
// tests) and the post pass (shaders/post/Post.hlsl).
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_TONE_CURVES_H
#define RAY_TONE_CURVES_H

#ifdef __cplusplus
#include <cmath>
#include <donut/core/math/math.h>
namespace ray::shader
{
using namespace donut::math;
#define TONE_INLINE inline
#define TONE_LOG2(x) std::log2(x)
#define TONE_POW(x, y) std::pow(x, y)
#else
#define TONE_INLINE
#define TONE_LOG2(x) log2(x)
#define TONE_POW(x, y) pow(x, y)
#endif

#define TONE_MAPPER_AGX 0u
#define TONE_MAPPER_NEUTRAL 1u
#define TONE_MAPPER_ACES 2u
#define TONE_MAPPER_NONE 3u
#define TONE_MAPPER_REINHARD 4u

TONE_INLINE float ToneClamp01(float x)
{
    return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x);
}

// ---- AgX ---------------------------------------------------------------------------------------
// The log range the curve spans, in stops around middle grey (0.18): from about 12.5 below to 4 above.
#define AGX_MIN_EV -12.47393f
#define AGX_MAX_EV 4.026069f

// Wrensch's polynomial fit of AgX's sigmoid, on 0 to 1.
TONE_INLINE float AgxSigmoid(float x)
{
    const float x2 = x * x;
    const float x4 = x2 * x2;
    return 15.5f * x4 * x2 - 40.14f * x4 * x + 31.96f * x4 - 6.868f * x2 * x + 0.4298f * x2 + 0.1191f * x - 0.00232f;
}

TONE_INLINE float AgxEncode(float x)
{
    const float v = x > 1e-10f ? TONE_LOG2(x) : AGX_MIN_EV;
    return ToneClamp01((v - AGX_MIN_EV) / (AGX_MAX_EV - AGX_MIN_EV));
}

TONE_INLINE float3 AgX(float3 c)
{
    // The inset: each channel pulled a little towards the others (towards white), so bright
    // saturated colours desaturate as they brighten instead of clipping one channel.
    const float3 inset = float3(
        0.842479062253094f * c.x + 0.0784335999999992f * c.y + 0.0792237451477643f * c.z,
        0.0423282422610123f * c.x + 0.878468636469772f * c.y + 0.0791661274605434f * c.z,
        0.0423756549057051f * c.x + 0.0784336f * c.y + 0.879142973793104f * c.z);
    const float3 curved = float3(AgxSigmoid(AgxEncode(inset.x)), AgxSigmoid(AgxEncode(inset.y)), AgxSigmoid(AgxEncode(inset.z)));
    // The outset (the inset's inverse), then from the curve's display encoding (2.2) back to linear.
    const float3 outset = float3(
        1.19687900512017f * curved.x - 0.0980208811401368f * curved.y - 0.0990297440797205f * curved.z,
        -0.0528968517574562f * curved.x + 1.15190312990417f * curved.y - 0.0989611768448433f * curved.z,
        -0.0529716355144438f * curved.x - 0.0980434501171241f * curved.y + 1.15107367264116f * curved.z);
    return float3(TONE_POW(ToneClamp01(outset.x), 2.2f), TONE_POW(ToneClamp01(outset.y), 2.2f), TONE_POW(ToneClamp01(outset.z), 2.2f));
}

// ---- Khronos PBR Neutral -----------------------------------------------------------------------
TONE_INLINE float3 PbrNeutral(float3 c)
{
    const float startCompression = 0.8f - 0.04f;
    const float desaturation = 0.15f;
    const float lowest = c.x < c.y ? (c.x < c.z ? c.x : c.z) : (c.y < c.z ? c.y : c.z);
    const float offset = lowest < 0.08f ? lowest - 6.25f * lowest * lowest : 0.04f;
    c = c - float3(offset, offset, offset);
    const float peak = c.x > c.y ? (c.x > c.z ? c.x : c.z) : (c.y > c.z ? c.y : c.z);
    if (peak < startCompression)
        return c;
    const float d = 1.0f - startCompression;
    const float newPeak = 1.0f - d * d / (peak + d - startCompression);
    c = c * (newPeak / peak);
    const float g = 1.0f - 1.0f / (desaturation * (peak - newPeak) + 1.0f);
    return c * (1.0f - g) + float3(newPeak, newPeak, newPeak) * g;
}

// ---- ACES (Hill's fit) -------------------------------------------------------------------------
TONE_INLINE float AcesCurve(float v)
{
    const float a = v * (v + 0.0245786f) - 0.000090537f;
    const float b = v * (0.983729f * v + 0.4329510f) + 0.238081f;
    return a / b;
}

TONE_INLINE float3 Aces(float3 c)
{
    // sRGB to ACES's working space (with its RRT saturation), the curve, back to sRGB.
    const float3 i = float3(
        0.59719f * c.x + 0.35458f * c.y + 0.04823f * c.z,
        0.07600f * c.x + 0.90834f * c.y + 0.01566f * c.z,
        0.02840f * c.x + 0.13383f * c.y + 0.83777f * c.z);
    const float3 r = float3(AcesCurve(i.x), AcesCurve(i.y), AcesCurve(i.z));
    const float3 o = float3(
        1.60475f * r.x - 0.53108f * r.y - 0.07367f * r.z,
        -0.10208f * r.x + 1.10813f * r.y - 0.00605f * r.z,
        -0.00327f * r.x - 0.07276f * r.y + 1.07602f * r.z);
    return float3(ToneClamp01(o.x), ToneClamp01(o.y), ToneClamp01(o.z));
}

// The chosen one, on light already multiplied by the exposure. Linear display light, 0 to 1.
TONE_INLINE float3 ToneMapWith(uint mapper, float3 c)
{
    c = float3(c.x > 0.0f ? c.x : 0.0f, c.y > 0.0f ? c.y : 0.0f, c.z > 0.0f ? c.z : 0.0f);
    if (mapper == TONE_MAPPER_AGX)
        return AgX(c);
    if (mapper == TONE_MAPPER_NEUTRAL)
    {
        const float3 n = PbrNeutral(c);
        return float3(ToneClamp01(n.x), ToneClamp01(n.y), ToneClamp01(n.z));
    }
    if (mapper == TONE_MAPPER_ACES)
        return Aces(c);
    if (mapper == TONE_MAPPER_REINHARD)
        return float3(c.x / (1.0f + c.x), c.y / (1.0f + c.y), c.z / (1.0f + c.z));
    return float3(ToneClamp01(c.x), ToneClamp01(c.y), ToneClamp01(c.z));
}

#undef TONE_INLINE
#undef TONE_LOG2
#undef TONE_POW

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_TONE_CURVES_H
