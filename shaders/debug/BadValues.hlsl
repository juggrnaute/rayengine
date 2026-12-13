// RayEngine - the bad pixel finder (View > Debug > Find Bad Pixels; src/render/BadValueCheck): looks
// through one texture for values a picture should never hold (not a number, infinite, or brighter
// than BAD_VALUE_BRIGHTEST) and sums them into a slot of a small buffer the CPU reads back a few
// frames later, so the Console can say which pass first made them and where. Made for the sky going
// white after sunset (2026-10-24): a few such pixels, spread by bloom and the lighting.
// Copyright (c) 2026 RayEngine contributors.

#include <donut/shaders/binding_helpers.hlsli>
#include "BadValueParameters.h"

VK_PUSH_CONSTANT ConstantBuffer<BadValueConstants> g_Check : register(b0);
Texture2D<float4> t_Input : register(t0);
RWStructuredBuffer<uint> u_Result : register(u0);

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= g_Check.size))
        return;
    const float4 v = t_Input[pixel];
    const uint base = g_Check.slot * BAD_VALUE_SLOT_WORDS;
    const uint index = pixel.y * g_Check.size.x + pixel.x;
    // (The largest finite value anywhere, and where: as uint its bits order the same as the floats.)
    const float4 finite = float4(isfinite(v.x) ? abs(v.x) : 0.0, isfinite(v.y) ? abs(v.y) : 0.0, isfinite(v.z) ? abs(v.z) : 0.0,
        isfinite(v.w) ? abs(v.w) : 0.0);
    const float most = max(max(finite.x, finite.y), max(finite.z, finite.w));
    uint before;
    InterlockedMax(u_Result[base + BAD_VALUE_MOST], asuint(most), before);
    if (asuint(most) > before)
        u_Result[base + BAD_VALUE_MOST_AT] = index;   // (a race only between equally bright pixels)
    uint kind = 0;
    if (any(isnan(v)))
        kind |= BAD_VALUE_NAN;
    else if (any(isinf(v)))
        kind |= BAD_VALUE_INFINITE;
    else if (most > BAD_VALUE_BRIGHTEST)
        kind |= BAD_VALUE_TOO_BRIGHT;
    if (kind == 0)
        return;
    InterlockedAdd(u_Result[base + BAD_VALUE_COUNT], 1u);
    InterlockedOr(u_Result[base + BAD_VALUE_KINDS], kind);
    InterlockedMin(u_Result[base + BAD_VALUE_FIRST_AT], index);
}
