// RayEngine - wakes and rings, a step (water/Ripples.h): each cell of the height kept round the
// camera takes last frame's (read at whole cells where the area has moved), is pushed by the things
// in the water, and moves as its neighbours pull it.
// Copyright (c) 2026 RayEngine contributors.

#pragma pack_matrix(row_major)

#include <donut/shaders/binding_helpers.hlsli>
#include "water/Ripples.h"

struct RipplePassConstants
{
    int2 moved;     // cells the area's corner moved since the map read here was written
    float dt;       // seconds, RIPPLE_STEP at most
    uint bodies;    // how many of t_Bodies count
    uint fresh;     // 1: nothing kept (just started): flat water
    uint pad;
    float2 origin;  // the area's corner now (x, z)
};

VK_PUSH_CONSTANT ConstantBuffer<RipplePassConstants> g_Ripples : register(b0);

Texture2D<float2> t_Previous : register(t0);
StructuredBuffer<RippleBody> t_Bodies : register(t1);
#ifdef SPIRV
[[vk::image_format("rg16f")]]
#endif
RWTexture2D<float2> u_Next : register(u0);

float2 Before(int2 cell)
{
    const int2 at = cell + g_Ripples.moved;
    if (g_Ripples.fresh != 0u || any(at < 0) || any(at >= RIPPLE_N) || (at.y == 0 && at.x < 2))   // (the corner's two texels hold where the area is)
        return 0.0;
    return t_Previous[at];
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const int2 cell = int2(id.xy);
    if (any(cell >= RIPPLE_N))
        return;
    if (cell.y == 0 && cell.x < 2)
    {
        const float steps = round((cell.x == 0 ? g_Ripples.origin.x : g_Ripples.origin.y) / RIPPLE_ORIGIN_UNIT);
        u_Next[cell] = float2(RippleOriginHigh(steps), RippleOriginLow(steps));
        return;
    }
    float2 here = Before(cell);
    const float around = Before(cell + int2(1, 0)).x + Before(cell - int2(1, 0)).x + Before(cell + int2(0, 1)).x + Before(cell - int2(0, 1)).x;
    const float2 uv = (float2(cell) + 0.5) / float(RIPPLE_N);
    here = RippleStepCell(here.x, here.y, around, RippleAlive(uv.x, uv.y), g_Ripples.dt);
    const float2 at = g_Ripples.origin + uv * RIPPLE_AREA;
    for (uint b = 0; b < g_Ripples.bodies; ++b)
        here.x = RipplePushed(here.x, RipplePush(at.x, at.y, t_Bodies[b], g_Ripples.dt));
    u_Next[cell] = float2(clamp(here.x, -RIPPLE_MOST, RIPPLE_MOST), here.y);
}
