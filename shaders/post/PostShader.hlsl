// RayEngine - a project's own full-screen effect (post shaders, 2026-11-16; docs/shaders.md, "Post
// shaders"): the Post Shader component's shader run on every pixel of the finished picture (after
// exposure, bloom, tone mapping and grading, at the output's size; before the game's UI). Reads the
// post effects' picture, writes its own.
// Copyright (c) 2026 RayEngine contributors.
// [Runs] post

#pragma pack_matrix(row_major)

#include <donut/shaders/binding_helpers.hlsli>
#include "post/PostShaderParameters.h"

ConstantBuffer<PostShaderConstants> g_PostShader : register(b0);
Texture2D<float4> t_PostPicture                  : register(t0);
RWTexture2D<float4> u_PostOutput                 : register(u0);
SamplerState s_PostLinear                        : register(s0);
#include "surface/Post.hlsli"

// The project's shaders live beside the scene's surface shaders and read their properties the same
// way (this pass's own property buffer, t17: an empty engine's block, then the Post Shader's) and
// their textures the same way (bindless). Nothing else of the scene is used: its BVH and geometry are
// declared out of the way, never bound (as sky/Sky.hlsl).
// (Post shaders are compiled into this pass alone: no other has PostInput.)
#ifndef RAY_RUNS_POST
#define RAY_RUNS_POST
#endif
#define SCENE_ACCESS_OWN_BVH
#define SCENE_INSTANCES_REGISTER t9
#define SCENE_GEOMETRY_REGISTER t10
#define SCENE_SAMPLER_REGISTER s1
RaytracingAccelerationStructure t_SceneBVH : register(t8);
#include "SceneAccess.hlsli"

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
    if (any(float2(pixel) >= g_PostShader.size))
        return;
    const float4 picture = t_PostPicture.Load(int3(pixel, 0));
    PostInput input;
    input.pixel = int2(pixel);
    input.size = g_PostShader.size;
    input.texel = 1.0 / g_PostShader.size;
    input.uv = (float2(pixel) + 0.5) * input.texel;
    input.time = g_PostShader.time;
    input.color = picture.rgb;
    s_SurfaceBlock = SurfaceBlockOf(0);   // (the Post Shader's settings: the block after the engine's)
    const float3 color = RunPostShader(g_PostShader.shader, input);
    // (A bad number would show as a black or white pixel for good: the picture's own instead.)
    u_PostOutput[pixel] = float4(any(isnan(color)) || any(isinf(color)) ? picture.rgb : saturate(color), picture.a);
}
