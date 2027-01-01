// RayEngine - the skinning pass (animation A2, docs/plans/animation.md): every vertex of a posed
// skinned mesh moved by its bones (up to four, by their weights) from the bind pose, before the
// mesh's BLAS is refitted and any ray is traced. Each bone's matrix (from the bind pose to where
// the bone is now, in the mesh's space) is in the palette, uploaded each frame from the CPU's pose.
// What the vertex buffer held is what rays saw last frame, so it becomes last frame's place, and
// motion vectors follow the vertices (GBufferInitial reads the previous-position range).
// Copyright (c) 2026 RayEngine contributors.

#include <donut/shaders/binding_helpers.hlsli>
#include <donut/shaders/packing.hlsli>
#include "deform/SkinParameters.h"

VK_PUSH_CONSTANT ConstantBuffer<SkinConstants> g_Skin : register(b0);
ByteAddressBuffer t_Rest           : register(t3);   // the bind pose, in the vertex buffer's layout, then the bones and weights
StructuredBuffer<float4> t_Palette : register(t4);   // 3 rows a bone: [rotation and scale | translation]
RWByteAddressBuffer u_Vertices     : register(u0);   // the mesh's vertex buffer (what rays see)

float3x4 BoneMatrix(uint bone)
{
    const uint row = g_Skin.paletteOffset + min(bone, g_Skin.boneCount - 1) * 3;
    return float3x4(t_Palette[row], t_Palette[row + 1], t_Palette[row + 2]);
}

int SignExtend(uint bits, uint count)
{
    return int(bits << (32 - count)) >> int(32 - count);
}

// Adds the vertex's blend shapes, each by its weight: a face's smile and closed eye, before the head's
// bone turns them.
void AddShapes(uint vertex, inout float3 position, inout float3 normal)
{
    const uint shapePoint = t_Rest.Load(g_Skin.shapeOffset + vertex * 4);
    if (shapePoint >= g_Skin.shapePoints)
        return;
    const uint starts = g_Skin.shapeOffset + g_Skin.vertexCount * 4;
    const uint2 range = t_Rest.Load2(starts + shapePoint * 4);
    const uint entries = starts + (g_Skin.shapePoints + 1) * 4;
    for (uint i = range.x; i < range.y; ++i)
    {
        const uint3 entry = t_Rest.Load3(entries + i * 12);
        const uint shape = entry.x & 0xFFFF;
        const float4 two = t_Palette[g_Skin.shapeWeights + min(shape, g_Skin.shapeCount - 1) / 2];
        const float2 weight = (shape & 1) != 0 ? two.zw : two.xy;
        if (weight.y == 0.0)
            continue;
        position += float3(SignExtend(entry.x >> 16, 16), SignExtend(entry.y & 0xFFFF, 16), SignExtend(entry.y >> 16, 16)) / 32767.0 * weight.x;
        normal += float3(SignExtend(entry.z & 0x3FF, 10), SignExtend((entry.z >> 10) & 0x3FF, 10), SignExtend((entry.z >> 20) & 0x3FF, 10))
            / 511.0 * 2.0 * weight.y;
    }
}

[numthreads(SKIN_GROUP_SIZE, 1, 1)]
void main(uint vertex : SV_DispatchThreadID)
{
    if (vertex >= g_Skin.vertexCount)
        return;
    const uint4 packed = t_Rest.Load4(g_Skin.skinOffset + vertex * 16);
    const uint4 bones = uint4(packed.x & 0xFFFF, packed.x >> 16, packed.y & 0xFFFF, packed.y >> 16);
    float4 weights = float4(packed.z & 0xFFFF, packed.z >> 16, packed.w & 0xFFFF, packed.w >> 16) / 65535.0;
    const float sum = weights.x + weights.y + weights.z + weights.w;
    weights = sum > 0.0 ? weights / sum : float4(1.0, 0.0, 0.0, 0.0);
    const float3x4 m = BoneMatrix(bones.x) * weights.x + BoneMatrix(bones.y) * weights.y
                     + BoneMatrix(bones.z) * weights.z + BoneMatrix(bones.w) * weights.w;

    float3 rest = asfloat(t_Rest.Load3(g_Skin.positionOffset + vertex * 12));
    float3 restNormal = g_Skin.normalOffset != 0xFFFFFFFFu ? Unpack_RGB8_SNORM(t_Rest.Load(g_Skin.normalOffset + vertex * 4)) : float3(0.0, 0.0, 0.0);
    if (g_Skin.shapeOffset != 0xFFFFFFFFu)
    {
        const float3 made = restNormal;
        AddShapes(vertex, rest, restNormal);
        restNormal = dot(restNormal, restNormal) > 1e-6 ? normalize(restNormal) : made;
    }
    float3 now = mul(m, float4(rest, 1.0));
    if (!all(isfinite(now)))
        now = rest;   // (a broken pose leaves the vertex where it was made rather than poisoning the BLAS)
    // What rays saw last frame: last frame's place.
    const float3 before = asfloat(u_Vertices.Load3(g_Skin.positionOffset + vertex * 12));
    u_Vertices.Store3(g_Skin.positionOffset + vertex * 12, asuint(now));
    u_Vertices.Store3(g_Skin.prevPositionOffset + vertex * 12, asuint(before));

    const float3x3 rotation = (float3x3)m;   // (and scale)
    if (g_Skin.normalOffset != 0xFFFFFFFFu)
    {
        const float3 n0 = restNormal;
        const float3 n = mul(rotation, n0);
        u_Vertices.Store(g_Skin.normalOffset + vertex * 4, Pack_RGB8_SNORM(dot(n, n) > 1e-12 ? normalize(n) : n0));
    }
    if (g_Skin.tangentOffset != 0xFFFFFFFFu)
    {
        const float4 t0 = Unpack_RGBA8_SNORM(t_Rest.Load(g_Skin.tangentOffset + vertex * 4));
        const float3 t = mul(rotation, t0.xyz);
        u_Vertices.Store(g_Skin.tangentOffset + vertex * 4, Pack_RGBA8_SNORM(float4(dot(t, t) > 1e-12 ? normalize(t) : t0.xyz, t0.w < 0.0 ? -1.0 : 1.0)));
    }
}
