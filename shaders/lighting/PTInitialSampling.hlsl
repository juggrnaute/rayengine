// RayEngine - bounce light: new paths for each pixel from the primary surface (inline ray queries).
// Copyright (c) 2026 RayEngine contributors.
// [Runs] surfaces

#include "lighting/PathTracer.hlsli"
#include "lighting/BounceLight.hlsli"

[numthreads(LIGHTING_GROUP_SIZE, LIGHTING_GROUP_SIZE, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
    if (any(pixel >= uint2(g_Const.viewportSize)))
        return;
    BounceLightPlain(pixel);   // (traced and written for the denoiser here, BounceLight.hlsli)
}
