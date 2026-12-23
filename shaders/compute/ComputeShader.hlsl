// RayEngine - one kernel of a project's Compute shader (decision 0024; docs/shaders.md, "Compute
// shaders"). Never compiled with the engine: the editor compiles it once for each kernel of each of the
// project's Compute shaders (render/ShaderBuild: RAY_COMPUTE_SHADER=i, RAY_COMPUTE_KERNEL=k), and the
// generated file then declares that shader's textures and buffers (u0..) and names the kernel
// (RAY_COMPUTE_ENTRY) and its thread group (RAY_COMPUTE_THREADS).
// Copyright (c) 2026 RayEngine contributors.
// [Runs] compute

#pragma pack_matrix(row_major)

#include <donut/shaders/binding_helpers.hlsli>
#include "compute/ComputeParameters.h"

ConstantBuffer<ComputeConstants> g_Compute : register(b0);

// The frame, where the pass runs after it is drawn (render/ComputePasses binds stand-ins otherwise):
// the camera's surfaces at the render size (the G-buffer: where, and which way they face), and the
// picture at its own size, read and written: the denoised light Before post, the finished colours
// After post (two formats, two slots: Vulkan names a storage image's format).
Texture2D<float4> t_FramePosition : register(t0);   // xyz world position, w how far along the view (0: sky)
Texture2D<float4> t_FrameNormal   : register(t1);   // xyz the normal (its length 1 + the lift), w roughness
#ifdef __spirv__
[[vk::image_format("rgba16f")]]
#endif
RWTexture2D<float4> u_PictureLight : register(u16);
#ifdef __spirv__
[[vk::image_format("rgba8")]]
#endif
RWTexture2D<float4> u_PictureFinal : register(u17);

// A Compute shader reads its settings as a surface shader reads a material's (this pass's own
// property buffer, t17: the engine's block, the Surface Effect's and Sky's places, the compute
// textures' words, then the Compute Pass's settings) and textures the same way (bindless); the scene
// (t8, its instances t9, geometry t10 and objects t11) for TraceScene.
#ifndef RAY_RUNS_COMPUTE
#define RAY_RUNS_COMPUTE
#endif
#define SCENE_ACCESS_OWN_BVH
#define SCENE_INSTANCES_REGISTER t9
#define SCENE_GEOMETRY_REGISTER t10
#define SCENE_SAMPLER_REGISTER s1
RaytracingAccelerationStructure t_SceneBVH : register(t8);
// By instance: its object (ray::Object::ShaderId; 0: none) and where the one it hangs under is in this
// list (0xFFFFFFFF: nothing); those come after the instances.
StructuredBuffer<uint2> t_InstanceObjects : register(t11);
#include "SceneAccess.hlsli"

#ifndef RAY_COMPUTE_ENTRY
#error "compute/ComputeShader.hlsl is compiled with RAY_COMPUTE_SHADER and RAY_COMPUTE_KERNEL, for a Compute shader of the project"
#endif

[numthreads(RAY_COMPUTE_THREADS)]
void main(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 local : SV_GroupThreadID, uint localIndex : SV_GroupIndex)
{
    ComputeInput input;
    input.id = id;
    input.size = uint3(g_Compute.sizeX, g_Compute.sizeY, g_Compute.sizeZ);
    input.inside = all(id < input.size);
    input.group = group;
    input.local = local;
    input.localIndex = localIndex;
    input.uv = (float2(id.xy) + 0.5) / float2(max(input.size.xy, uint2(1, 1)));
    input.time = g_Compute.time;
    input.deltaTime = g_Compute.deltaTime;
    input.frame = g_Compute.frame;
    input.position = g_Compute.position;
    input.camera = g_Compute.camera;
    s_SurfaceBlock = SurfaceBlockOf(0);   // (the Compute Pass's settings: the block after the engine's five)
    RAY_COMPUTE_ENTRY(input);
}
