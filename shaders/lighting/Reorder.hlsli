// RayEngine - Shader Execution Reordering in the ray tracing pipelines' ray generation shaders: a ray is traced,
// the GPU regroups the threads by what they hit, then the hit's shaders run, so threads that run the same surface
// shader run it together. Tried 2026-10-30 now that bounce light and the camera's pass go through
// pipelines (docs/plans/performance.md): View > Debug > Measurements > Don't Reorder Rays (LIGHTING_TEST_REORDER).
// - DirectX 12: DXR 1.2's hit objects (Shader Model 6.9).
// - Vulkan: the same three steps from NVIDIA's SPV_NV_shader_invocation_reorder (VK_NV_ray_tracing_invocation_reorder),
//   which DXC can't make from DirectX's calls, so they are declared here with its inline SPIR-V (opcodes and operands
//   as Khronos' SPIR-V grammar lists them). Only where a file asks for it (RAY_VULKAN_REORDER): a shader that holds
//   these can't be loaded where the driver lacks the extension, so it has a plain twin (PTPathsReorder.hlsl). Elsewhere
//   on Vulkan rays are traced as before. (Not the cross-vendor twin, SPV_EXT_shader_invocation_reorder, whose
//   instructions match one for one: DXC 1.9's optimizer leaves a shader that declares it alone, and what comes out is
//   invalid, 2026-12-19. For other makers' cards: once a DXC knows it, 5281, 5279, 5260, 5264 and capability 5383
//   become 5313, 5315, 5316, 5319 and 5388.)
// - Metal (RAY_METAL, set by the build): has none, so rays are traced as before.
// Copyright (c) 2026 RayEngine contributors.
#ifndef RAY_LIGHTING_REORDER_HLSLI
#define RAY_LIGHTING_REORDER_HLSLI

// RAY_REORDER_PAYLOAD(Payload): after the payload's struct, what TRACE_RAY_REORDERED needs to carry it.
// TRACE_RAY_REORDERED: as TraceRay(bvh, flags, 0xFF, 0, 1, 0, ray, payload), regrouped by what it hit when `reorder`
// (a constant for the whole dispatch).
#if defined(__spirv__) && defined(RAY_VULKAN_REORDER)

typedef vk::SpirvOpaqueType</* OpTypeHitObjectNV */ 5281> RayHitObject;

[[vk::ext_extension("SPV_NV_shader_invocation_reorder")]] [[vk::ext_capability(/* ShaderInvocationReorderNV */ 5383)]]
[[vk::ext_instruction(/* OpReorderThreadWithHitObjectNV */ 5279)]] void RaySpvReorder([[vk::ext_reference]] RayHitObject hit);

// (SPIR-V's rays carry a variable of the payload's own storage class, not a local: the local is copied in and out.
// Its location is one DXC, which numbers its own payloads from 0, doesn't reach.)
#define RAY_REORDER_PAYLOAD(Payload) \
    [[vk::ext_storage_class(/* RayPayloadKHR */ 5338)]] [[vk::ext_decorate(/* Location */ 30, 15)]] static Payload s_reorderPayload; \
    [[vk::ext_extension("SPV_NV_shader_invocation_reorder")]] [[vk::ext_capability(/* ShaderInvocationReorderNV */ 5383)]] \
    [[vk::ext_instruction(/* OpHitObjectTraceRayNV */ 5260)]] void RaySpvHitTrace([[vk::ext_reference]] RayHitObject hit, \
        RaytracingAccelerationStructure bvh, uint flags, uint mask, uint hitOffset, uint hitStride, uint miss, float3 origin, \
        float tMin, float3 direction, float tMax, [[vk::ext_reference]] Payload payload); \
    [[vk::ext_extension("SPV_NV_shader_invocation_reorder")]] [[vk::ext_capability(/* ShaderInvocationReorderNV */ 5383)]] \
    [[vk::ext_instruction(/* OpHitObjectExecuteShaderNV */ 5264)]] void RaySpvHitExecute([[vk::ext_reference]] RayHitObject hit, \
        [[vk::ext_reference]] Payload payload);

#define TRACE_RAY_REORDERED(bvh, flags, ray, payload, reorder) \
    { \
        RayHitObject reorderHit; \
        s_reorderPayload = payload; \
        RaySpvHitTrace(reorderHit, bvh, flags, 0xFF, 0, 1, 0, (ray).Origin, (ray).TMin, (ray).Direction, (ray).TMax, s_reorderPayload); \
        if (reorder) \
            RaySpvReorder(reorderHit); \
        RaySpvHitExecute(reorderHit, s_reorderPayload); \
        payload = s_reorderPayload; \
    }

#elif defined(__spirv__) || defined(RAY_METAL)

#define RAY_REORDER_PAYLOAD(Payload)
#define TRACE_RAY_REORDERED(bvh, flags, ray, payload, reorder) TraceRay(bvh, flags, 0xFF, 0, 1, 0, ray, payload)

#else

#define RAY_REORDER_PAYLOAD(Payload)
#define TRACE_RAY_REORDERED(bvh, flags, ray, payload, reorder) \
    { \
        dx::HitObject reorderHit = dx::HitObject::TraceRay(bvh, flags, 0xFF, 0, 1, 0, ray, payload); \
        if (reorder) \
            dx::MaybeReorderThread(reorderHit); \
        dx::HitObject::Invoke(reorderHit, payload); \
    }

#endif

#endif // RAY_LIGHTING_REORDER_HLSLI
