// RayEngine - the editor camera.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/EditorCamera.h"

#include "scene/Components.h"

#include <algorithm>
#include <cmath>

using namespace donut::math;

namespace ray
{
    static constexpr float kMaxPitch = 1.5533430f;   // 89 degrees: never quite straight up or down
    static constexpr float kMinDistance = 0.01f;

    float3 EditorCamera::Forward() const
    {
        const float c = std::cos(m_pitch);
        return float3(-std::sin(m_yaw) * c, std::sin(m_pitch), -std::cos(m_yaw) * c);
    }

    float3 EditorCamera::Right() const
    {
        return normalize(cross(Forward(), float3(0.f, 1.f, 0.f)));
    }

    float3 EditorCamera::Up() const
    {
        return cross(Right(), Forward());
    }

    void EditorCamera::LookAt(const float3& eye, const float3& target)
    {
        float3 toTarget = target - eye;
        m_distance = std::max(length(toTarget), kMinDistance);
        toTarget = length(toTarget) > 0.f ? toTarget / length(toTarget) : float3(0.f, 0.f, -1.f);
        m_yaw = std::atan2(-toTarget.x, -toTarget.z);
        m_pitch = std::clamp(std::asin(std::clamp(toTarget.y, -1.f, 1.f)), -kMaxPitch, kMaxPitch);
        m_pivot = eye + Forward() * m_distance;
    }

    void EditorCamera::Look(const float2& delta)
    {
        // Turning in place: the camera stays put and the pivot swings around it.
        const float3 position = Position();
        m_yaw -= radians(delta.x * lookDegreesPerPixel);
        m_pitch = std::clamp(m_pitch - radians(delta.y * lookDegreesPerPixel), -kMaxPitch, kMaxPitch);
        m_pivot = position + Forward() * m_distance;
    }

    void EditorCamera::Orbit(const float2& delta)
    {
        // The pivot stays put and the camera swings around it.
        m_yaw -= radians(delta.x * lookDegreesPerPixel);
        m_pitch = std::clamp(m_pitch - radians(delta.y * lookDegreesPerPixel), -kMaxPitch, kMaxPitch);
    }

    void EditorCamera::Pan(const float2& delta, float viewportHeight)
    {
        // One pixel at the pivot's distance is this many metres, so what's under the cursor at
        // that depth stays under it.
        const float metresPerPixel = 2.f * m_distance * std::tan(radians(verticalFovDegrees) * 0.5f) / std::max(viewportHeight, 1.f);
        m_pivot += (-Right() * delta.x + Up() * delta.y) * metresPerPixel;
    }

    void EditorCamera::Zoom(float steps)
    {
        // Each step covers a fixed share of the remaining distance, so zooming feels the same near
        // and far. Close to the pivot, the pivot is pushed forward instead, so zooming never stops.
        const float target = m_distance * std::pow(0.85f, steps);
        if (target >= kMinDistance * 10.f)
            m_distance = target;
        else
            m_pivot += Forward() * (m_distance - target);
    }

    void EditorCamera::ZoomDrag(const float2& delta)
    {
        Zoom((delta.x + delta.y) * 0.02f);
    }

    void EditorCamera::Frame(const box3& bounds)
    {
        if (bounds.isempty())
            return;
        const float radius = std::max(length(bounds.diagonal()) * 0.5f, 0.05f);
        m_pivot = bounds.center();
        // Far enough that a sphere around the box fits the view's height, with a little margin.
        m_distance = radius / std::sin(radians(verticalFovDegrees) * 0.5f) * 1.1f;
    }

    void EditorCamera::SetDirection(float yawDegrees, float pitchDegrees)
    {
        m_yaw = radians(yawDegrees);
        m_pitch = radians(std::clamp(pitchDegrees, -89.9f, 89.9f));
    }

    void EditorCamera::SetFieldOfViewKeepingFraming(float degrees)
    {
        degrees = std::clamp(degrees, 0.5f, 170.f);
        const float before = std::tan(radians(verticalFovDegrees) * 0.5f), after = std::tan(radians(degrees) * 0.5f);
        m_distance = std::max(m_distance * before / after, kMinDistance);
        verticalFovDegrees = degrees;
    }

    float3 CameraRotationDegrees(const float3& forward)
    {
        // A Camera looks along its +Z (play/GameCamera, decision 0017); level (no roll), as the Scene view's.
        const float3 z = normalize(forward);
        const float3 worldUp = std::abs(z.y) > 0.999f ? float3(0.f, 0.f, 1.f) : float3(0.f, 1.f, 0.f);
        const float3 x = normalize(cross(worldUp, z));
        const float3 y = cross(z, x);
        return EulerDegreesFromRotation(float3x3(x, y, z), float3(0.f));
    }

    void CameraRay(const float3& position, const float3& forward, const float3& up, float verticalFovDegrees, float aspect,
        const float2& uv, float3& origin, float3& direction)
    {
        // As in the renderers (LightingPass::MakeCamera, GBufferInitial.hlsl).
        const float3 f = normalize(forward);
        const float3 r = normalize(cross(f, up));
        const float3 u = cross(r, f);
        const float tanHalf = std::tan(radians(verticalFovDegrees) * 0.5f);
        const float2 ndc(uv.x * 2.f - 1.f, 1.f - uv.y * 2.f);
        origin = position;
        direction = normalize(f + ndc.x * tanHalf * aspect * r + ndc.y * tanHalf * u);
    }

    bool ProjectToViewport(const float3& position, const float3& forward, const float3& up, float verticalFovDegrees,
        const float2& viewportSize, const float3& point, float2& pixel)
    {
        const float3 f = normalize(forward);
        const float3 r = normalize(cross(f, up));
        const float3 u = cross(r, f);
        const float3 d = point - position;
        const float depth = dot(d, f);
        if (depth <= 1e-4f)
            return false;
        const float tanHalf = std::tan(radians(verticalFovDegrees) * 0.5f);
        const float aspect = viewportSize.x / std::max(viewportSize.y, 1.f);
        const float x = dot(d, r) / (depth * tanHalf * aspect);
        const float y = dot(d, u) / (depth * tanHalf);
        pixel = float2((x * 0.5f + 0.5f) * viewportSize.x, (0.5f - y * 0.5f) * viewportSize.y);
        return true;
    }

    bool ProjectBox(const float3& position, const float3& forward, const float3& up, float verticalFovDegrees,
        const float2& viewportSize, const box3& box, float2& lo, float2& hi)
    {
        lo = float2(INFINITY);
        hi = float2(-INFINITY);
        bool any = false;
        for (int corner = 0; corner < 8; ++corner)
        {
            const float3 p((corner & 1) ? box.m_maxs.x : box.m_mins.x, (corner & 2) ? box.m_maxs.y : box.m_mins.y,
                (corner & 4) ? box.m_maxs.z : box.m_mins.z);
            float2 pixel;
            if (!ProjectToViewport(position, forward, up, verticalFovDegrees, viewportSize, p, pixel))
                continue;
            lo = min(lo, pixel);
            hi = max(hi, pixel);
            any = true;
        }
        return any;
    }

    bool BoxOverlapsRect(const float3& position, const float3& forward, const float3& up, float verticalFovDegrees,
        const float2& viewportSize, const box3& box, const float2& rectMin, const float2& rectMax)
    {
        float2 lo, hi;
        return ProjectBox(position, forward, up, verticalFovDegrees, viewportSize, box, lo, hi)
            && lo.x <= rectMax.x && hi.x >= rectMin.x && lo.y <= rectMax.y && hi.y >= rectMin.y;
    }
}
