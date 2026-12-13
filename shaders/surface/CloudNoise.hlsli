// RayEngine - the clouds' baked noise, for Clouds shaders (lights and sky K4b-2b): two 3D textures
// the engine makes once at start (sky/CloudNoise.hlsl), read here: one texture read where the
// procedural noise (surface/Noise.hlsli) works out dozens of hashes, so a volumetric shader can
// afford several layers of it at every point it's asked about. Both repeat seamlessly through space.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_CLOUD_NOISE_HLSLI
#define RAY_CLOUD_NOISE_HLSLI

#include "surface/EngineBlock.h"
#include "sky/CloudVolume.h"

// Where the engine says the textures are: the clouds' block's second word, two bindless numbers
// (the shape's in its low half, the detail's in its high half); 0xFFFF: not made (yet).
#define CLOUD_NOISE_WORD (CLOUD_BLOCK_OFFSET + 4)
#define CLOUD_NOISE_NONE 0xFFFFu
#define CLOUD_SHAPE_TEXELS 128.0
#define CLOUD_DETAIL_TEXELS 64.0

// Reads one of them at `p` (its whole texture repeats every 1 unit of p), each channel fading to the
// noise's middle (0.5) once `footprint` units (0: all of it) span its own features (`features`: how
// many to a unit), not the texture's texels: far off, the finer channels would only shimmer, but the
// coarser ones still show. (Faded by the texel, all of it went within a few kilometres, and distant
// clouds were smooth blobs: 2026-10-25, "the references have a really high level of detail
// even at a distance".)
float4 CloudNoiseRead(uint index, float4 features, float3 p, float footprint)
{
    if (index == CLOUD_NOISE_NONE)
        return 0.5;
    const float4 value = t_BindlessVolumes[index].SampleLevel(s_MaterialSampler, p, 0);
    return lerp(value, 0.5, saturate(footprint * features - 0.5));
}

// The big shapes, at `p` (the texture repeats every 1 unit; `footprint` in those units, 0: all the
// detail): R heaps that billow (smooth noise carved by round cells), the clouds' bodies; G, B, A
// round cells, finer each (8, 16, 32 to a unit, with finer octaves of their own). All 0 to 1.
float4 CloudShapeNoise(float3 p, float footprint)
{
    return CloudNoiseRead(t_SurfaceProperties.Load(CLOUD_NOISE_WORD) & 0xFFFFu, float4(8.0, 16.0, 32.0, 64.0), p, footprint);
}

// Fine detail for the edges, at `p` (repeating every 1 unit): R, G, B round cells at 2, 4 and 8 to a
// unit, with finer octaves (64 texels across since 2026-10-25: sharper). All 0 to 1; 1 minus one is
// the same cells turned inside out (wisps).
float4 CloudDetailNoise(float3 p, float footprint)
{
    return CloudNoiseRead(t_SurfaceProperties.Load(CLOUD_NOISE_WORD) >> 16, float4(4.0, 8.0, 16.0, 16.0), p, footprint);
}

// ---- The cover map (sky/CloudCover.hlsl): where each layer has cloud, seen from above ----------
// A volumetric shader that answers CloudInput.height -4 (its [Shader] line says `covermap`) has the
// engine make it: each layer's 2D cover at the clouds' time CloudCoverTime(), a channel each, over a
// square about 140 km across round the camera. Reading it is one texture read where working the cover
// out takes several noise evaluations; while it's being made (a few frames after an edit) there is
// none, and the shader works its cover out as before.

// Whether the cover map is there to read.
bool CloudCoverReady()
{
    return asint(t_SurfaceProperties.Load(152)) >= 0;
}

// The clouds' time (CloudInput.time) it was made for: a layer that drifts with the wind reads it at
// its position moved back by how far the wind has carried it since.
float CloudCoverTime()
{
    return asfloat(t_SurfaceProperties.Load(132));
}

// The four layers' cover at world `position` (x, z, metres) as the map has it (0 outside it).
float4 CloudCoverRead(float2 position)
{
    const int index = asint(t_SurfaceProperties.Load(152));
    if (index < 0)
        return 0.0;
    const float2 uv = CloudCoverUv(position, asfloat(t_SurfaceProperties.Load2(8)));
    if (any(uv < 0.0) || any(uv > 1.0))
        return 0.0;
    return t_BindlessTextures[uint(index)].SampleLevel(s_MaterialSampler, uv, 0);
}

#endif // RAY_CLOUD_NOISE_HLSLI
