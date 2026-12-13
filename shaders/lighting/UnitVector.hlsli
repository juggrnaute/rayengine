// RayEngine - unit vectors packed into 32 bits, for ray tracing pipelines' payloads (each number a
// payload carries costs on every ray).
// Copyright (c) 2026 RayEngine contributors.
#ifndef RAY_LIGHTING_UNIT_VECTOR_HLSLI
#define RAY_LIGHTING_UNIT_VECTOR_HLSLI

// A unit vector in 32 bits (octahedral, 16 bits a side: about 0.005 degrees).
uint PackUnitVector(float3 n)
{
    n /= abs(n.x) + abs(n.y) + abs(n.z);
    float2 e = n.xy;
    if (n.z < 0.0)
        e = (1.0 - abs(n.yx)) * select(n.xy >= 0.0, 1.0, -1.0);
    const uint2 q = uint2(round(saturate(e * 0.5 + 0.5) * 65535.0));
    return q.x | (q.y << 16);
}

float3 UnpackUnitVector(uint packed)
{
    const float2 e = float2(packed & 0xFFFFu, packed >> 16) / 65535.0 * 2.0 - 1.0;
    float3 n = float3(e, 1.0 - abs(e.x) - abs(e.y));
    const float fold = saturate(-n.z);
    n.xy += select(n.xy >= 0.0, -fold, fold);
    return normalize(n);
}

// Four numbers in 64 bits, each at half precision (about 3 significant digits; up to 65504, larger
// clamped): colours, roughness, coat and the like in payloads (2026-10-30: each number a payload
// carries costs on every ray).
uint2 PackHalf4(float3 v, float w)
{
    const float4 c = clamp(float4(v, w), -65504.0, 65504.0);
    return uint2(f32tof16(c.x) | (f32tof16(c.y) << 16), f32tof16(c.z) | (f32tof16(c.w) << 16));
}

float4 UnpackHalf4(uint2 packed)
{
    return float4(f16tof32(packed.x & 0xFFFFu), f16tof32(packed.x >> 16), f16tof32(packed.y & 0xFFFFu), f16tof32(packed.y >> 16));
}

#endif // RAY_LIGHTING_UNIT_VECTOR_HLSLI
