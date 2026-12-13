// RayEngine - the far fog's sun weights for the sky, worked out for a few points of the screen
// (2026-11-13, the performance pass). Where a pixel sees the plain sky, the fog past Max Distance
// and the Sun Glow each need the sun's light summed along the pixel's ray out to 10 km: 24 steps of
// the fog's closed forms each (FogDistantSunWeight, FogParameters.h). For every such pixel that was
// about 0.28 ms on an RTX 5050 at 768 x 399 (the author, View > Debug > Measurements > Far Fog Without
// Its Light), inside the DLSS images' pass. The sums depend only on the pixel's direction and change
// slowly across the sky, so they're worked out here at every FOG_FAR_WEIGHT_STEPth pixel each way
// (a sixteenth of the points) and FogOverPixel reads between them; what's sharp (the Sun Glow's
// tight lobe, the phase function, the clouds over the sun) is still applied per pixel there.
// x: the fog from where the grid ends to 10 km; y: all of it, from the camera (the Sun Glow's).
// Only for the plain sky: a far surface's ends at the surface, a different length every pixel.
// Copyright (c) 2026 RayEngine contributors.

#pragma pack_matrix(row_major)

#include "Bridge.hlsli"

[numthreads(LIGHTING_GROUP_SIZE, LIGHTING_GROUP_SIZE, 1)]
void main(uint2 spot : SV_DispatchThreadID)
{
    uint2 size;
    u_FogFarWeights.GetDimensions(size.x, size.y);
    if (any(spot >= size))
        return;
    const FogConstants fog = g_Const.fog;
    float2 weights = 0.0;
    if (fog.enabled != 0 && fog.density > 0.0 && SunEnabled(g_Const.sun))
    {
        // (The direction through that point of the screen, as FogOverPixel's pixelDir.)
        const CameraConstants cam = g_Const.camera;
        const float2 uv = float2(spot) * float(FOG_FAR_WEIGHT_STEP) / g_Const.viewportSize;
        const float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
        const float3 dir = normalize(cam.forward + ndc.x * cam.tanHalfFovY * cam.aspect * cam.right + ndc.y * cam.tanHalfFovY * cam.up);
        const float gridEnd = fog.maxDistance / max(dot(dir, cam.forward), 1e-3);
        weights.x = FogDistantSunWeight(fog, cam.position, dir, gridEnd, 1.0e4, g_Const.sun.direction);
        if (fog.glow > 0.0)
            weights.y = FogDistantSunWeight(fog, cam.position, dir, 0.0, 1.0e4, g_Const.sun.direction);
    }
    u_FogFarWeights[spot] = weights;
}
