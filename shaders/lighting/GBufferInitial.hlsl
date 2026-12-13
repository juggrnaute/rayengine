// RayEngine - the direct light pass pass 1: primary rays and initial light samples, as a compute shader (the
// pass itself: lighting/GBufferCommon.hlsli; its ray tracing pipeline version: GBufferDxr.hlsl).
// Copyright (c) 2026 RayEngine contributors.
// [Runs] surfaces sky

#include "lighting/GBufferCommon.hlsli"

[numthreads(LIGHTING_GROUP_SIZE, LIGHTING_GROUP_SIZE, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
    GBufferPixel(pixel);
}
