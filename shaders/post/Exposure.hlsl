// RayEngine - automatic exposure (shaders/post/AutoExposure.h): one group measures the light (before
// exposure) at 64 x 64 places across the image into a histogram of brightness in stops, averages it
// with the darkest and brightest few left out, and moves the exposure towards what makes that middle
// grey. The final step reads the result (Post.hlsl, Exposure()). About as cheap as a pass can be.
// Copyright (c) 2026 RayEngine contributors.

#include <donut/shaders/binding_helpers.hlsli>
#include "post/AutoExposure.h"

VK_PUSH_CONSTANT ConstantBuffer<ExposureConstants> g_Exposure : register(b0);
Texture2D<float4> t_Source         : register(t0);   // the renderer's light
RWStructuredBuffer<float> u_Result : register(u0);   // [0] the exposure (stops), [1] the average measured (log2), [2] 1 once measured

groupshared uint s_Bins[EXPOSURE_BINS];

[numthreads(EXPOSURE_GROUP, EXPOSURE_GROUP, 1)]
void main(uint2 thread : SV_GroupThreadID, uint index : SV_GroupIndex)
{
    if (index < EXPOSURE_BINS)
        s_Bins[index] = 0;
    GroupMemoryBarrierWithGroupSync();

    // Each thread's 4 x 4 places; the centre counts a little more (what's looked at), debug pixels not at all.
    const uint per = EXPOSURE_SAMPLES_SIDE / EXPOSURE_GROUP;
    for (uint y = 0; y < per; ++y)
        for (uint x = 0; x < per; ++x)
        {
            const float2 uv = (float2(thread * per + uint2(x, y)) + 0.5) / float(EXPOSURE_SAMPLES_SIDE);
            const float4 c = t_Source[uint2(uv * float2(g_Exposure.sourceSize))];
            if (c.a < 0.5 || any(isnan(c.rgb)) || any(isinf(c.rgb)))
                continue;
            const float l = max(dot(max(c.rgb, 0.0), float3(0.2126, 0.7152, 0.0722)), 1e-8);
            const float bin = (log2(l) - EXPOSURE_LOG2_MIN) / (EXPOSURE_LOG2_MAX - EXPOSURE_LOG2_MIN) * float(EXPOSURE_BINS);
            const float2 d = uv - 0.5;
            const uint weight = dot(d, d) < 0.04 ? 2u : 1u;
            InterlockedAdd(s_Bins[uint(clamp(bin, 0.0, float(EXPOSURE_BINS) - 1.0))], weight);
        }
    GroupMemoryBarrierWithGroupSync();

    if (index != 0)
        return;
    uint total = 0;
    for (uint b = 0; b < EXPOSURE_BINS; ++b)
        total += s_Bins[b];
    float current = u_Result[2] > 0.5 ? u_Result[0] : g_Exposure.fixedExposure;
    if (total == 0)
    {
        u_Result[0] = current;
        return;
    }
    // The average brightness between the low and high shares (the darkest and brightest left out).
    const float low = g_Exposure.lowPercent * float(total), high = g_Exposure.highPercent * float(total);
    float seen = 0.0, sum = 0.0, counted = 0.0;
    for (uint k = 0; k < EXPOSURE_BINS; ++k)
    {
        const float n = float(s_Bins[k]);
        const float from = max(seen, low), to = min(seen + n, high);
        if (to > from)
        {
            sum += ExposureBinLog2(float(k)) * (to - from);
            counted += to - from;
        }
        seen += n;
    }
    const float average = counted > 0.0 ? sum / counted : ExposureBinLog2(float(EXPOSURE_BINS) * 0.5);
    const float target = ExposureTarget(average, g_Exposure.compensation, g_Exposure.minimum, g_Exposure.maximum);
    const float next = g_Exposure.reset != 0 || u_Result[2] < 0.5 ? target
        : ExposureAdapt(current, target, g_Exposure.deltaTime, g_Exposure.adaptToLight, g_Exposure.adaptToDark);
    u_Result[0] = next;
    u_Result[1] = average;
    u_Result[2] = 1.0;
}
