// RayEngine - bounce light's ray generation shader for Vulkan with its rays regrouped by what they hit (Shader
// Execution Reordering; lighting/Reorder.hlsli): PTPathsDxr.hlsl's, the same code, without the hit groups. Built for
// Vulkan only (ShadersVulkan.cfg), and used in place of PTPathsDxr.hlsl's own where the driver has
// VK_NV_ray_tracing_invocation_reorder (LightingPass::PreparePathPipeline): a file of its own because a shader holding
// those instructions can't be loaded without the extension. The hit and miss shaders are still PTPathsDxr.hlsl's, the
// engine's or a project's: a ray generation shader holds no surface shader, so a project never compiles this one.
// Copyright (c) 2026 RayEngine contributors.

#define RAY_VULKAN_REORDER
#define RAY_SURFACE_HITS_APART   // (no hit groups here)
#include "lighting/PTPathsDxr.hlsl"
