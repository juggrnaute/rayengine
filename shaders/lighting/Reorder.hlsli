// RayEngine - Shader Execution Reordering (DXR 1.2, Shader Model 6.9) in the ray tracing pipelines'
// ray generation shaders: a ray is traced, the GPU regroups the threads by what they hit
// (MaybeReorderThread), then the hit's shaders run (Invoke), so threads that run the same surface
// shader run it together. Tried 2026-10-30 now that bounce light and the camera's pass go through
// pipelines (docs/plans/performance.md): View > Debug > Measurements > Reorder Rays by What They Hit
// (LIGHTING_TEST_REORDER). Vulkan's compiler doesn't take the calls: there it traces as before.
// Copyright (c) 2026 RayEngine contributors.
#ifndef RAY_LIGHTING_REORDER_HLSLI
#define RAY_LIGHTING_REORDER_HLSLI

// As TraceRay(bvh, flags, 0xFF, 0, 1, 0, ray, payload), regrouped by what it hit when `reorder`
// (a constant for the whole dispatch).
#if defined(__spirv__)
#define TRACE_RAY_REORDERED(bvh, flags, ray, payload, reorder) TraceRay(bvh, flags, 0xFF, 0, 1, 0, ray, payload)
#else
#define TRACE_RAY_REORDERED(bvh, flags, ray, payload, reorder) \
    { \
        dx::HitObject reorderHit = dx::HitObject::TraceRay(bvh, flags, 0xFF, 0, 1, 0, ray, payload); \
        if (reorder) \
            dx::MaybeReorderThread(reorderHit); \
        dx::HitObject::Invoke(reorderHit, payload); \
    }
#endif

#endif // RAY_LIGHTING_REORDER_HLSLI
