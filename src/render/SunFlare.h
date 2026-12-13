// RayEngine - the sun's lens flare (2026-11-17; docs/plans/milestone-1.md, "Post effects still to
// come"): where the sun lands on the screen, and how strongly the flare shows for that. No GPU, tested;
// the drawing is shaders/post/Post.hlsl's (SunFlare), the sun's cover its SunVisibility.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <donut/core/math/math.h>

namespace ray
{
    // Where `toSun` (unit, towards the sun) lands in the picture, as the renderers' camera rays go
    // (EditorCamera's CameraRay): `uv` 0 to 1 across and down inside the picture, outside it beyond the
    // edges. False if the sun is behind the camera.
    bool SunScreenPosition(const donut::math::float3& toSun, const donut::math::float3& forward, const donut::math::float3& up,
        float verticalFovDegrees, float aspect, donut::math::float2& uv);

    // How much of the flare shows for a sun at `uv`: all of it inside the picture, fading to none a
    // tenth of the picture beyond its edges (a real lens flares a little from a sun just out of shot).
    float SunFlareEdgeFade(const donut::math::float2& uv);
}
