// RayEngine - living foam, every frame (water realism R3; water/Foam.h): each texel of the foam
// texture (FOAM_AREA metres round the camera) takes last frame's foam, fades it, and adds what the
// waves' fold there makes now (the fold summed over the cascades, as surface/Ocean.hlsli's
// OceanSurface). The texture lies in the drifted frame (the still water's position less how far the
// water has drifted), so foam drifting with the water stays in its texel: read again each frame at
// whole texels, it never blurs.
// Copyright (c) 2026 RayEngine contributors.

#pragma pack_matrix(row_major)

#include <donut/shaders/binding_helpers.hlsli>
#include "water/OceanSpectrum.h"
#include "water/Foam.h"
#include "water/ShoreWaves.hlsli"
#include "water/Swash.h"
#include "water/Ripples.h"

struct FoamPassConstants
{
    float2 origin;          // the texture's corner, this frame: in the drifted frame (the still water's x, z less `drift`)
    float2 previousOrigin;  // last frame's (whole texels from this one: last frame's foam read exactly)
    float2 drift;           // metres the water has drifted so far (x, z): the drifted frame's offset
    float dt;               // seconds since last frame (0: time stands still)
    float threshold;        // FoamThreshold
    float lifetime;         // seconds
    uint fresh;             // 1: no foam last frame (just started)
    float time;             // seconds (the shore's waves' moment, as the shaders' SurfaceTime)
    uint shoreOn;           // 1: the shore map holds a map (R4a: foam where the shore's waves break)
    float2 shoreOrigin;     // ShoreParameters, as the engine's block has them
    float shoreOmega;
    float shoreAmplitude;
    float2 shoreSwellWay;
    float2 swashOrigin;     // the swash's grid's corner (R4b: foam carried by its flow, and made at its front)
    uint swashOn;           // 1: the swash map holds a map
    float breakingDepth;    // where the swell first breaks (ShoreBreakingDepth; 0: breaking's foam kept everywhere)
    uint wakeOn;            // 1: the wakes' map holds a map (water/Ripples.h: foam where a wake churns the water)
    float wakeFoam;         // how much of that foam (the Water's Wake Foam: 0 none, 1 all of RippleFoam's)
};

VK_PUSH_CONSTANT ConstantBuffer<FoamPassConstants> g_Foam : register(b0);

Texture2D<float> t_Previous : register(t0);
Texture2D<float4> t_Displacement0 : register(t1);
Texture2D<float4> t_Displacement1 : register(t2);
Texture2D<float4> t_Displacement2 : register(t3);
Texture2D<float4> t_Slopes0 : register(t4);
Texture2D<float4> t_Slopes1 : register(t5);
Texture2D<float4> t_Slopes2 : register(t6);
Texture2D<float4> t_Shore : register(t7);   // the shore map (ShorePass: depth, travel time, the way crests go)
Texture2D<float4> t_Swash : register(t8);   // the swash map (SwashPass: surface, depth, flow)
Texture2D<float2> t_Wake : register(t9);    // the wakes' map (RipplePass: height, rise; its corner in its first two texels)
SamplerState s_Wrap : register(s0);    // the waves (they repeat)
SamplerState s_Clamp : register(s1);   // last frame's foam
#ifdef SPIRV
[[vk::image_format("r16f")]]
#endif
RWTexture2D<float> u_Foam : register(u0);

float4 Sample(Texture2D<float4> t, float2 p, uint c, float cell)
{
    const float size = OceanCascadeSize(int(c));
    const float level = log2(max(cell / (size / float(OCEAN_N)), 1.0));
    return t.SampleLevel(s_Wrap, p / size + 0.5 / float(OCEAN_N), level);
}

[numthreads(8, 8, 1)]
void main(uint2 texel : SV_DispatchThreadID)
{
    if (any(texel >= uint2(FOAM_N, FOAM_N)))
        return;
    const float cell = FOAM_AREA / float(FOAM_N);
    const float2 q = g_Foam.origin + (float2(texel) + 0.5) * cell;   // (in the drifted frame)
    const float2 p = q + g_Foam.drift;                                 // (the still water's position)

    // The swash here (R4b): its water's depth and flow, which carries the foam on it.
    float swashDepth = -1.0;   // (-1: no swash here)
    float2 swashFlow = 0.0;
    float swashWeight = 0.0;   // (fading out over its grid's last 4 m, as surface/Ocean.hlsli's OceanSwashAt)
    if (g_Foam.swashOn != 0u)
    {
        const float2 uv = (p - g_Foam.swashOrigin) / SWASH_AREA;
        if (all(uv >= 0.0) && all(uv <= 1.0))
        {
            const float2 edge = 0.5 / float(SWASH_N);
            const float4 swash = t_Swash.SampleLevel(s_Clamp, clamp(uv, edge, 1.0 - edge), 0);
            const float2 inward = min(uv, 1.0 - uv) * (SWASH_AREA / 4.0);
            swashWeight = saturate(min(inward.x, inward.y));
            swashDepth = swash.g;
            swashFlow = swash.ba;
        }
    }

    // Last frame's foam here (nothing from outside its area): where it came from, if the swash
    // carried it.
    float previous = 0.0;
    if (g_Foam.fresh == 0u)
    {
        const float2 uv = (q - swashFlow * g_Foam.dt - g_Foam.previousOrigin) / FOAM_AREA;
        if (all(uv >= 0.0) && all(uv <= 1.0))
            previous = t_Previous.SampleLevel(s_Clamp, uv, 0);
    }

    // The fold here (1 flat, below where the surface bunches together).
    const float4 s0 = Sample(t_Slopes0, p, 0u, cell), s1 = Sample(t_Slopes1, p, 1u, cell), s2 = Sample(t_Slopes2, p, 2u, cell);
    const float jxz = Sample(t_Displacement0, p, 0u, cell).w + Sample(t_Displacement1, p, 1u, cell).w + Sample(t_Displacement2, p, 2u, cell).w;
    const float jxx = 1.0 + s0.z + s1.z + s2.z;
    const float jzz = 1.0 + s0.w + s1.w + s2.w;
    const float fold = jxx * jzz - jxz * jxz;

    float foam = FoamStep(previous, fold, g_Foam.threshold, g_Foam.dt, g_Foam.lifetime);

    // Where the shore's waves break (R4a): white water along their crests, the more the nearer the
    // limit (whatever Whitecaps says: breaking surf is always white).
    if (g_Foam.shoreOn != 0u)
    {
        ShoreParameters shore;
        shore.origin = g_Foam.shoreOrigin;
        shore.omega = g_Foam.shoreOmega;
        shore.amplitude = g_Foam.shoreAmplitude;
        shore.swellWay = g_Foam.shoreSwellWay;
        const float2 uv = (p - shore.origin) / SHORE_AREA;
        const bool inside = all(uv >= 0.0) && all(uv <= 1.0);
        const ShoreHere here = ShoreFromSample(inside ? t_Shore.SampleLevel(s_Clamp, uv, 0) : 0.0, inside);
        float3 offset, shoreFold;
        float2 slope;
        float breaking;
        ShoreWaves(here, shore, p, g_Foam.time, cell, offset, slope, shoreFold, breaking);
        // (Not where the swash decides the water: those crests aren't drawn there. FoamBreakingKept.)
        const float kept = FoamBreakingKept(here.depth, g_Foam.breakingDepth, swashWeight);
        foam = min(foam + kept * saturate((breaking - 0.8) / 0.2) * 4.0 * g_Foam.dt, FOAM_MOST);
    }
    // The swash's front (R4b): thin water rushing up or down the sand churns white, the faster the
    // more, and white from its first moment (FoamAtFront).
    foam = FoamAtFront(foam, SwashRush(swashDepth, length(swashFlow)), g_Foam.dt);
    // Wakes (water/Ripples.h): where something moving through the water churns it (its bow, the water
    // closing in behind it). Only ever more foam: nothing of the sea's or the shore's is taken or changed.
    if (g_Foam.wakeOn != 0u && g_Foam.wakeFoam > 0.0)
    {
        const float2 high = t_Wake[int2(0, 0)], low = t_Wake[int2(1, 0)];
        const float2 uv = (p - float2(RippleOriginFrom(high.x, high.y), RippleOriginFrom(low.x, low.y))) / RIPPLE_AREA;
        const float alive = all(uv > 0.0) && all(uv < 1.0) ? RippleAlive(uv.x, uv.y) : 0.0;
        if (alive > 0.0)
        {
            // (Over the foam's own cell, 25 cm: the wake's steepest and fastest within it would be missed by one read.)
            const float h = 1.5 / float(RIPPLE_N);
            const float2 here = t_Wake.SampleLevel(s_Clamp, uv, 0);
            const float2 slope = float2(t_Wake.SampleLevel(s_Clamp, uv + float2(h, 0.0), 0).x - t_Wake.SampleLevel(s_Clamp, uv - float2(h, 0.0), 0).x,
                t_Wake.SampleLevel(s_Clamp, uv + float2(0.0, h), 0).x - t_Wake.SampleLevel(s_Clamp, uv - float2(0.0, h), 0).x) / (2.0 * h * RIPPLE_AREA);
            foam = max(foam, min(RippleFoam(length(slope), abs(here.y)) * g_Foam.wakeFoam, 1.0) * alive);
        }
    }
    u_Foam[texel] = foam;
}
