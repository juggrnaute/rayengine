// RayEngine - the editor's scene camera, with Unity's Scene view controls (Unity manual, "Scene
// view navigation"):
// - hold the right mouse button and move: look around, turning in place;
// - middle mouse drag: pan (the scene follows the cursor);
// - Alt + left mouse drag: orbit around the pivot;
// - scroll wheel, or Alt + right mouse drag: zoom towards the pivot;
// - F: frame the selection.
// No WASD flying (the author's call). The camera keeps a pivot point in front of it, at `distance`;
// orbiting turns around it, zooming moves towards it, framing moves it to the selection.
//
// Plain math, no window or GPU, so it is covered by tests. Y up, right-handed, metres.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <donut/core/math/math.h>

namespace ray
{
    class EditorCamera
    {
    public:
        // Places the camera at `eye`, looking at `target`, which becomes the pivot.
        void LookAt(const donut::math::float3& eye, const donut::math::float3& target);

        // Mouse movements in pixels (x right, y down, as the window reports them).
        void Look(const donut::math::float2& delta);
        void Orbit(const donut::math::float2& delta);
        // `viewportHeight` in pixels: a pan moves the pivot's plane exactly with the cursor.
        void Pan(const donut::math::float2& delta, float viewportHeight);
        // Scroll steps (positive: closer), or an Alt + right drag in pixels (right/down: closer).
        void Zoom(float steps);
        void ZoomDrag(const donut::math::float2& delta);

        // Moves the pivot to the box's centre and backs off until it fits the view, keeping the
        // direction the camera looks in.
        void Frame(const donut::math::box3& bounds);

        // Looks from a set direction at the pivot, as far as before (the Scene view's 1, 2, 3 and 4
        // keys): `yawDegrees` 0 along -Z, 90 along -X, 180 along +Z (forwards: the editor's views since
        // 2026-11-03); `pitchDegrees` negative down (kept short of
        // straight down, where "up" on screen would be undefined).
        void SetDirection(float yawDegrees, float pitchDegrees);
        // A new field of view, the pivot's plane as wide in the view as before (the camera moves back
        // or in): the isometric view's narrow lens.
        void SetFieldOfViewKeepingFraming(float degrees);

        [[nodiscard]] donut::math::float3 Position() const { return m_pivot - Forward() * m_distance; }
        [[nodiscard]] donut::math::float3 Forward() const;
        [[nodiscard]] donut::math::float3 Right() const;
        [[nodiscard]] donut::math::float3 Up() const;
        [[nodiscard]] donut::math::float3 Pivot() const { return m_pivot; }
        [[nodiscard]] float Distance() const { return m_distance; }

        float verticalFovDegrees = 50.f;   // matches PathTraceSettings
        float lookDegreesPerPixel = 0.2f;

    private:
        donut::math::float3 m_pivot = { 0.f, 0.f, 0.f };
        float m_distance = 5.f;
        float m_yaw = 0.f;      // radians; 0 looks along -Z, positive turns left
        float m_pitch = 0.f;    // radians; positive looks up
    };

    // A Camera component's rotation (Euler degrees, as the Inspector shows) for looking along
    // `forward`, level: Create > Camera puts one where the Scene view is, looking the same way.
    donut::math::float3 CameraRotationDegrees(const donut::math::float3& forward);

    // The ray from the camera through a point of the image (uv: 0..1, origin top left), the same
    // way the renderers trace their primary rays. For picking.
    void CameraRay(const donut::math::float3& position, const donut::math::float3& forward, const donut::math::float3& up,
        float verticalFovDegrees, float aspect, const donut::math::float2& uv, donut::math::float3& origin, donut::math::float3& direction);

    // Where a world point lands in the image, in pixels; false if it is behind the camera.
    bool ProjectToViewport(const donut::math::float3& position, const donut::math::float3& forward, const donut::math::float3& up,
        float verticalFovDegrees, const donut::math::float2& viewportSize, const donut::math::float3& point, donut::math::float2& pixel);

    // Where a world box lands in the image: the rectangle around its corners in front of the
    // camera (pixels). False if it is entirely behind the camera.
    bool ProjectBox(const donut::math::float3& position, const donut::math::float3& forward, const donut::math::float3& up,
        float verticalFovDegrees, const donut::math::float2& viewportSize, const donut::math::box3& box,
        donut::math::float2& rectMin, donut::math::float2& rectMax);

    // Box selection in the Scene panel: does a world box, as this camera sees it, overlap a
    // rectangle of the image (pixels, `rectMin` top left)? Uses the box's corners in front of the
    // camera; a box entirely behind it never overlaps.
    bool BoxOverlapsRect(const donut::math::float3& position, const donut::math::float3& forward, const donut::math::float3& up,
        float verticalFovDegrees, const donut::math::float2& viewportSize, const donut::math::box3& box,
        const donut::math::float2& rectMin, const donut::math::float2& rectMax);
}
