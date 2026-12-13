// RayEngine - where what a pixel reflects was on screen last frame: DLSS-RR's specular motion
// vectors (DlssInputs.hlsl keeps its own copy for now) and RayDenoiser's (Composite.hlsl, as the research
// branch's training capture writes `specular_motion`). Include after Bridge.hlsli.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

// Where a direction (a point infinitely far away: the sky) was on screen last frame, in pixels.
float2 PreviousPixelOfDirection(float3 dir, out bool valid)
{
    const CameraConstants cam = g_Const.prevCamera;
    const float depth = dot(dir, cam.forward);
    valid = depth > 1e-4;
    const float x = dot(dir, cam.right) / (depth * cam.tanHalfFovY * cam.aspect);
    const float y = dot(dir, cam.up) / (depth * cam.tanHalfFovY);
    return float2(x * 0.5 + 0.5, 0.5 - y * 0.5) * g_Const.viewportSize;
}

// The motion of a pixel with no surface found (the sky; or through glass or water to nothing, an Ocean with no floor),
// in pixels to last frame from `at` (where the primary ray went). The sky moves as a direction. Through water or glass
// to nothing, what the pixel shows is on that surface (its reflections, the sun's glint), so it moves as the surface's
// point does (DLSS-RR's guide since 2026-10-17: the glint smeared as the camera moved); not through a window, where
// what a pane shows of the sky is the sky (2026-11-11), so only where the surface reflects half the pixel or more, or
// is the simulated sea. LIGHTING_TEST_GLASS_SKY_ON_GLASS: every glass. `onSurfaceDistance`: how far along the ray that
// surface is, 0 for the sky. Reads u_SkyRay and u_GlassMirror: call after they're written. (-1e4, -1e4): nowhere on
// screen last frame.
float2 NoSurfaceMotion(uint2 pixel, float2 at, out float onSurfaceDistance)
{
    const CameraConstants cam = g_Const.camera;
    const float2 uv = at / g_Const.viewportSize;
    const float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    const float3 dir = normalize(cam.forward + ndc.x * cam.tanHalfFovY * cam.aspect * cam.right + ndc.y * cam.tanHalfFovY * cam.up);
    bool valid;
    float2 motion = PreviousPixelOfDirection(dir, valid) - at;
    if (!valid)
        motion = float2(-1e4, -1e4);
    onSurfaceDistance = 0.0;
    const float4 skyRay = u_SkyRay[pixel];
    const GlassMirrorInfo skyGlass = ReadGlassMirror(pixel);
    const bool onSurface = (g_Const.testFlags & LIGHTING_TEST_GLASS_SKY_ON_GLASS) != 0
        || !skyGlass.found || skyGlass.simulated || 2.0 * skyGlass.reflectance >= 0.5;
    if (skyRay.w < 0.0 && onSurface)
    {
        // (The water's own distance where it holds the reflection layer behind a window (#365, #371), not the
        // window's; in a mirror, as far as the light travelled.)
        const float distance = skyGlass.found && skyGlass.simulated ? skyGlass.distance : -skyRay.w;
        float prevDepth;
        const float3 prevScreen = ProjectToPreviousFrame(cam.position + dir * distance, prevDepth);
        motion = prevDepth > 0.0 ? prevScreen.xy - at : float2(-1e4, -1e4);
        onSurfaceDistance = distance;
    }
    return motion;
}

// The reflection's own motion (sharp reflections; 2026-10-15): what a pixel reflects appears
// behind its surface, along the primary ray, as far again as the reflection's distance (as replaced
// mirrors and the reflection layer place it), so it moves as a point there would; one reflecting the
// sky, as a direction. The surface and what it reflects taken as still (the camera's motion only).
// No reflection: the surface's own motion. `at`: where the primary ray went (pixel centre plus the
// jitter); `hit`: the specular light's w (its first bounce's distance); `surfaceMotion`: the
// surface's motion vector; `viewDepth`: the surface's. (-1e4, -1e4): nowhere on screen last frame.
float2 SpecularMotionAt(float2 at, float hit, float2 surfaceMotion, float viewDepth, GlassMirrorInfo glassMirror)
{
    const CameraConstants cam = g_Const.camera;
    const float2 uv = at / g_Const.viewportSize;
    const float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    const float3 dir = normalize(cam.forward + ndc.x * cam.tanHalfFovY * cam.aspect * cam.right + ndc.y * cam.tanHalfFovY * cam.up);
    float2 specularMotion = surfaceMotion;
    if (hit >= 65504.0 || !isfinite(hit))
    {
        bool valid;
        const float2 previous = PreviousPixelOfDirection(dir, valid);
        specularMotion = valid ? previous - at : float2(-1e4, -1e4);
    }
    else if (hit > 0.0)
    {
        // Glass or water seen first (u_GlassMirror) reflects from the glass, not from
        // what lies behind it: its distance is u_SkyRay.w's.
        const float travelled = glassMirror.found ? glassMirror.distance : viewDepth / max(dot(dir, cam.forward), 1e-4);
        float prevDepth;
        const float3 prevScreen = ProjectToPreviousFrame(cam.position + dir * (travelled + hit), prevDepth);
        specularMotion = prevDepth > 0.0 ? prevScreen.xy - at : float2(-1e4, -1e4);
    }
    return specularMotion;
}
