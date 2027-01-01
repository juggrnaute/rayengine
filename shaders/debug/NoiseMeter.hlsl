// RayEngine - the noise meter (View > Debug > Noise Meter; src/render/NoiseMeter): how noisy a picture is while the view is still.
// Each frame is added up for every pixel, and its difference from the frame before: half of that squared is one frame's noise
// power, whatever the picture itself is.
// Copyright (c) 2026 RayEngine contributors.

#include <donut/shaders/binding_helpers.hlsli>
#include "NoiseMeterParameters.h"

VK_PUSH_CONSTANT ConstantBuffer<NoiseMeterConstants> g_Meter : register(b0);
Texture2D<float4>   t_Light : register(t0);   // the picture, linear
Texture2D<float>    t_Depth : register(t1);   // (at the rendered size; the picture's can be more)
RWTexture2D<float4> u_Light : register(u0);   // rgb: the light added up; a: 1 where every frame had a surface
RWTexture2D<float4> u_Noise : register(u1);   // x: the noise power added up, a difference at a time; y: the last frame's brightness
RWStructuredBuffer<float4> u_Tiles : register(u2);

[numthreads(8, 8, 1)]
void Add(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= g_Meter.size))
        return;
    float3 light = t_Light[pixel].rgb;
    light = any(isnan(light)) || any(isinf(light)) ? float3(0.0, 0.0, 0.0) : light;
    const float brightness = dot(light, float3(0.2126, 0.7152, 0.0722));
    uint2 depthSize;
    t_Depth.GetDimensions(depthSize.x, depthSize.y);
    const float surface = t_Depth[min(pixel * depthSize / g_Meter.size, depthSize - 1u)] < 1.0e4 ? 1.0 : 0.0;   // (the sky is far beyond)
    if (g_Meter.frame == 0u)
    {
        u_Light[pixel] = float4(light, surface);
        u_Noise[pixel] = float4(0.0, brightness, 0.0, 0.0);
        return;
    }
    const float4 sum = u_Light[pixel];
    const float4 noise = u_Noise[pixel];
    u_Light[pixel] = float4(sum.rgb + light, min(sum.a, surface));
    const float difference = brightness - noise.y;
    u_Noise[pixel] = float4(noise.x + 0.5 * difference * difference, brightness, 0.0, 0.0);
}

// Each tile's pixels added up, for the CPU. (`frame`: frames added so far, at least two.)
[numthreads(8, 8, 1)]
void Reduce(uint2 tile : SV_DispatchThreadID)
{
    const uint2 tiles = (g_Meter.size + NOISE_TILE - 1) / NOISE_TILE;
    if (any(tile >= tiles))
        return;
    float4 light = 0.0;
    float noise = 0.0;
    const float differences = float(g_Meter.frame - 1u);
    for (uint y = 0u; y < NOISE_TILE; ++y)
        for (uint x = 0u; x < NOISE_TILE; ++x)
        {
            const uint2 pixel = tile * NOISE_TILE + uint2(x, y);
            if (any(pixel >= g_Meter.size))
                continue;
            const float4 sum = u_Light[pixel];
            if (sum.a < 0.5)
                continue;
            light += float4(sum.rgb / float(g_Meter.frame), 1.0);
            noise += u_Noise[pixel].x / differences;
        }
    const uint at = (tile.y * tiles.x + tile.x) * 2u;
    u_Tiles[at] = light;
    u_Tiles[at + 1u] = float4(noise, 0.0, 0.0, 0.0);
}
