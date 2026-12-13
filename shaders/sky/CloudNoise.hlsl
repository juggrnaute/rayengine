// RayEngine - the clouds' baked noise (lights and sky K4b-2b; docs/plans/lights-and-sky.md): two
// 3D textures made once on the GPU when the engine starts, which Clouds shaders read instead of
// working noise out from scratch at every point (CloudShapeNoise, CloudDetailNoise in
// surface/CloudNoise.hlsli): a texture read where the procedural noise took dozens of hashes.
// Both repeat seamlessly (each noise's cells wrap round the texture), so they tile through space.
//   Shape  (128^3): R the big shapes: smooth gradient noise carved by round cells (billowing
//          heaps); G, B, A round cells at three sizes (8, 16 and 32 across the texture), each with
//          two finer octaves.
//   Detail (32^3):  R, G, B round cells at 2, 4 and 8 across, with finer octaves: edges' billows.
// One level each (no smaller levels: writing a 3D texture's smaller level, the graphics library
// describes the view with the whole texture's depth, which D3D12 doesn't allow: memory corrupted,
// the author's crashes, 2026-10-23); CloudNoiseRead fades their detail with distance instead.
// Copyright (c) 2026 RayEngine contributors.

#include <donut/shaders/binding_helpers.hlsli>

struct CloudNoiseConstants
{
    uint size;     // the level's texels across
    uint kind;     // 0: shape, 1: detail
    uint pad0;
    uint pad1;
};
VK_PUSH_CONSTANT ConstantBuffer<CloudNoiseConstants> g_Noise : register(b0);
RWTexture3D<float4> u_Noise : register(u0);

uint NoiseHash(uint3 c)
{
    uint h = c.x * 0x8da6b343u ^ c.y * 0xd8163841u ^ c.z * 0xcb1ab31fu;
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return h;
}

float3 NoiseHash3(uint3 c)
{
    return float3(NoiseHash(c) & 0xFFFFu, NoiseHash(c + uint3(71u, 113u, 197u)) & 0xFFFFu, NoiseHash(c + uint3(19u, 241u, 53u)) & 0xFFFFu)
        * (1.0 / 65535.0);
}

// A cell of a grid `period` cells across, wrapped (so the noise repeats every period).
uint3 Wrap(int3 cell, int period)
{
    return uint3((cell % period + period) % period);
}

// Round cells: the distance to the nearest of random points, one per cell, `p` in cells; 1 minus it.
float CellsTiled(float3 p, int period)
{
    const int3 i = int3(floor(p));
    const float3 f = p - float3(i);
    float nearest = 8.0;
    for (int z = -1; z <= 1; ++z)
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x)
            {
                const int3 o = int3(x, y, z);
                const float3 toPoint = float3(o) + NoiseHash3(Wrap(i + o, period)) - f;
                nearest = min(nearest, dot(toPoint, toPoint));
            }
    return saturate(1.0 - sqrt(nearest));
}

// Smooth gradient noise, `p` in cells, about -1 to 1.
float GradientTiled(float3 p, int period)
{
    const int3 i = int3(floor(p));
    const float3 f = p - float3(i);
    const float3 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    float corners[8];
    for (int k = 0; k < 8; ++k)
    {
        const int3 o = int3(k & 1, (k >> 1) & 1, (k >> 2) & 1);
        const float3 g = normalize(NoiseHash3(Wrap(i + o, period)) * 2.0 - 1.0 + 1e-4);
        corners[k] = dot(g, f - float3(o));
    }
    const float x00 = lerp(corners[0], corners[1], u.x), x10 = lerp(corners[2], corners[3], u.x);
    const float x01 = lerp(corners[4], corners[5], u.x), x11 = lerp(corners[6], corners[7], u.x);
    return lerp(lerp(x00, x10, u.y), lerp(x01, x11, u.y), u.z) * 1.6;
}

// Round cells `cells` across the texture, with two finer octaves (half and a quarter as strong).
float CellsOctaves(float3 uvw, int cells)
{
    return CellsTiled(uvw * cells, cells) * 0.625 + CellsTiled(uvw * cells * 2, cells * 2) * 0.25
        + CellsTiled(uvw * cells * 4, cells * 4) * 0.125;
}

[numthreads(4, 4, 4)]
void MakeNoise(uint3 texel : SV_DispatchThreadID)
{
    const uint size = g_Noise.size;
    if (any(texel >= size))
        return;
    const float3 uvw = (float3(texel) + 0.5) / float(size);
    float4 result;
    if (g_Noise.kind == 0)
    {
        // The big shapes: gradient noise (three octaves, 4 cells across) carved by round cells, so
        // its blobs billow (the gradient noise remapped from the cells' level up to 1).
        float smooth = 0.0;
        float amplitude = 1.0, total = 0.0;
        for (int o = 0; o < 3; ++o)
        {
            const int cells = int(4u << uint(o));
            smooth += GradientTiled(uvw * cells, cells) * amplitude;
            total += amplitude;
            amplitude *= 0.5;
        }
        smooth = saturate(smooth / total * 0.5 + 0.5);
        const float cells4 = CellsOctaves(uvw, 4);
        const float billows = saturate((smooth - (cells4 - 1.0)) / (2.0 - cells4));
        result = float4(billows, CellsOctaves(uvw, 8), CellsOctaves(uvw, 16), CellsOctaves(uvw, 32));
    }
    else
        result = float4(CellsOctaves(uvw, 2), CellsOctaves(uvw, 4), CellsOctaves(uvw, 8), 1.0);
    u_Noise[texel] = result;
}
