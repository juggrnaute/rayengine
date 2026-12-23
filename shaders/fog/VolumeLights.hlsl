// RayEngine - a glowing Volume as lights (decision 0025, step 3): its box is split into chunks, and each chunk's glow is added up into one
// sphere light at the glow's middle, as wide as the glow is spread, in the light list with the scene's own lights: so the
// renderer picks it, shadows it and dims it by the smoke in the way, as any other. Every frame, after the box is
// filled; the power table is made again after. A thread group a chunk.
// (Glow as many small lights is an old idea: Keller's Instant Radiosity, 1997, does it for bounce light; the engine's glowing
// particles are lights the same way, particles/Lights.hlsl.)
// Copyright (c) 2026 RayEngine contributors.

#include <donut/shaders/binding_helpers.hlsli>
#include "VolumeBoxes.h"
#include "LocalLights.h"

VK_PUSH_CONSTANT ConstantBuffer<VolumeLightConstants> g_Lights : register(b0);
Texture3D<float4> t_VolumeGlow : register(t0);
SamplerState s_Linear : register(s0);
RWStructuredBuffer<TriangleLight> u_Lights : register(u0);

groupshared float4 s_Light[64];    // rgb: light (intensity); a: its luminance
groupshared float4 s_Where[64];    // xyz: position in the chunk's own metres x luminance; w: its length squared x luminance

float3 ToWorld(float3 local)
{
    const float4 at = float4(local, 1.0);
    return float3(dot(g_Lights.toWorldX, at), dot(g_Lights.toWorldY, at), dot(g_Lights.toWorldZ, at));
}

[numthreads(4, 4, 4)]
void main(uint3 chunk : SV_GroupID, uint3 lane3 : SV_GroupThreadID, uint lane : SV_GroupIndex)
{
    uint3 size;
    t_VolumeGlow.GetDimensions(size.x, size.y, size.z);
    // Read where eight cells meet: one look is their average. (A box's cells are a multiple of 4 along each side.)
    const uint3 looks = g_Lights.cells / 2u;
    const uint3 from = chunk * looks / g_Lights.chunks;
    const uint3 to = (chunk + 1u) * looks / g_Lights.chunks;
    // (Places measured from the chunk's middle: the spread of a small glow far from the world's middle keeps its precision.)
    const float3 middle = ToWorld(float3(from + to) * 0.5 / float3(looks));
    float4 light = 0.0;
    float4 where = 0.0;
    for (uint z = from.z + lane3.z; z < to.z; z += 4u)
        for (uint y = from.y + lane3.y; y < to.y; y += 4u)
            for (uint x = from.x + lane3.x; x < to.x; x += 4u)
            {
                const uint3 look = uint3(x, y, z);
                const float3 glow = max(t_VolumeGlow.SampleLevel(s_Linear, float3(g_Lights.atlasAt + look * 2u + 1u) / float3(size), 0).rgb, 0.0);
                const float weight = dot(glow, float3(0.2126, 0.7152, 0.0722));
                if (!(weight > 0.0))
                    continue;
                const float3 at = ToWorld((float3(look) + 0.5) / float3(looks)) - middle;
                light += float4(glow, weight);
                where += float4(at * weight, dot(at, at) * weight);
            }
    s_Light[lane] = light;
    s_Where[lane] = where;
    GroupMemoryBarrierWithGroupSync();
    for (uint width = 32u; width > 0u; width /= 2u)
    {
        if (lane < width)
        {
            s_Light[lane] += s_Light[lane + width];
            s_Where[lane] += s_Where[lane + width];
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (lane != 0u)
        return;
    const uint number = g_Lights.firstLight + chunk.x + g_Lights.chunks.x * (chunk.y + g_Lights.chunks.y * chunk.z);
    const float4 total = s_Light[0];
    if (!(total.w > 0.0))
    {
        u_Lights[number] = GlowSphereLight(middle, 0.0, 0.01);
        return;
    }
    const float3 centre = s_Where[0].xyz / total.w;
    const float radius = clamp(sqrt(max(s_Where[0].w / total.w - dot(centre, centre), 0.0)), 0.02, 5.0);
    // (Glow is light given off a metre, each way: over a small volume, what a surface facing it 1 m away receives.)
    u_Lights[number] = GlowSphereLight(middle + centre, total.rgb * (8.0 * g_Lights.cellVolume), radius);
}
