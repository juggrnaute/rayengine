// RayEngine - play mode's fly camera.
// Copyright (c) 2026 RayEngine contributors.

#include "play/NoclipCamera.h"

#include <algorithm>
#include <cmath>

using namespace donut::math;

namespace ray
{
    static constexpr float kMaxPitch = 1.5533430f;   // 89 degrees, as the editor's camera
    // How quickly the velocity reaches what the keys ask for: about 95% of the way in 0.1 s.
    static constexpr float kEaseRate = 30.f;

    void NoclipCamera::Place(const float3& position, const float3& forward)
    {
        m_position = position;
        m_velocity = float3(0.f);
        const float len = length(forward);
        const float3 f = len > 0.f ? forward / len : float3(0.f, 0.f, -1.f);
        m_yaw = std::atan2(-f.x, -f.z);
        m_pitch = std::clamp(std::asin(std::clamp(f.y, -1.f, 1.f)), -kMaxPitch, kMaxPitch);
    }

    float3 NoclipCamera::Forward() const
    {
        const float c = std::cos(m_pitch);
        return float3(-std::sin(m_yaw) * c, std::sin(m_pitch), -std::cos(m_yaw) * c);
    }

    float3 NoclipCamera::Right() const
    {
        return float3(std::cos(m_yaw), 0.f, -std::sin(m_yaw));
    }

    void NoclipCamera::Update(const Input& input, float seconds)
    {
        seconds = std::clamp(seconds, 0.f, 0.25f);   // a hitch (loading, a breakpoint) doesn't fling the camera

        m_yaw -= radians(input.look.x * lookDegreesPerPixel);
        m_pitch = std::clamp(m_pitch - radians(input.look.y * lookDegreesPerPixel), -kMaxPitch, kMaxPitch);
        if (input.scroll != 0.f)
            m_speed = std::clamp(m_speed * std::pow(1.25f, input.scroll), kMinSpeed, kMaxSpeed);

        float3 wish = Forward() * std::clamp(input.forward, -1.f, 1.f) + Right() * std::clamp(input.right, -1.f, 1.f)
            + float3(0.f, 1.f, 0.f) * std::clamp(input.up, -1.f, 1.f);
        const float wishLength = length(wish);
        if (wishLength > 1.f)
            wish /= wishLength;   // diagonals aren't faster
        const float3 target = wish * (m_speed * (input.fast ? fastFactor : 1.f));

        // Ease towards it, the same however the frame time is split: the velocity closes on the
        // target exponentially, and the position moves by that curve's exact integral.
        const float t = 1.f - std::exp(-kEaseRate * seconds);
        const float3 gap = m_velocity - target;
        m_position += target * seconds + gap * (t / kEaseRate);
        m_velocity = target + gap * (1.f - t);
        if (length(target) == 0.f && length(m_velocity) < 1e-3f)
            m_velocity = float3(0.f);
    }
}
