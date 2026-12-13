// RayEngine - bounce light's new paths in a ray tracing pipeline (decision 0004's option B in real time;
// docs/plans/master-shaders.md, B0): RayGenInitial, as PTInitialSampling.hlsl, with the hit groups of
// lighting/PathPipeline.hlsli.
// View > Debug > Measurements > Bounce Light Through a Ray Tracing Pipeline switches to it.
// Copyright (c) 2026 RayEngine contributors.
// [Runs apart] none

#define RAY_PT_PIPELINE
#define RAY_TRANSMITTANCE_BY_PIPELINE
#include "lighting/PathTracer.hlsli"
#include "lighting/PathPipeline.hlsli"

#ifndef RAY_SURFACE_HIT   // (a surface shader's hit group alone: PathPipeline.hlsli; decision 0004, per-shader compiling)
#include "lighting/BounceLight.hlsli"
[shader("raygeneration")]
void RayGenInitial()
{
    const uint2 pixel = DispatchRaysIndex().xy;
    if (any(pixel >= uint2(g_Const.viewportSize)))
        return;
    BounceLightPlain(pixel);   // (traced and written for the denoiser here, BounceLight.hlsli)
}
#endif
