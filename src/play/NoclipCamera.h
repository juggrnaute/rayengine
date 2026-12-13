// RayEngine - play mode's fly camera (gameplay plan G1, 2026-10-19): first person, flying
// freely through everything (no collision, no ground), until the project's own code and physics
// give play mode a real player.
// - the mouse looks (no button held: play mode captures it);
// - W/S forward and back along the view (so looking up and pressing W climbs), A/D sideways;
// - Space or E straight up, Ctrl or Q straight down;
// - Shift: four times as fast; the scroll wheel sets the speed (each step a quarter more or less).
// Speeds ease in and out over a few hundredths of a second, so starting and stopping don't jolt.
//
// Plain math, no window or GPU, so it is covered by tests. Y up, right-handed, metres; the same
// yaw and pitch as the editor's camera (yaw 0 looks along -Z, positive turns left).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <donut/core/math/math.h>

namespace ray
{
    class NoclipCamera
    {
    public:
        // What the player is pressing this frame.
        struct Input
        {
            donut::math::float2 look = { 0.f, 0.f };   // mouse movement, pixels (x right, y down)
            float forward = 0.f;                       // -1 (S) to 1 (W)
            float right = 0.f;                         // -1 (A) to 1 (D)
            float up = 0.f;                            // -1 (Ctrl, Q) to 1 (Space, E)
            bool fast = false;                         // Shift
            float scroll = 0.f;                        // scroll wheel steps (positive: faster)
        };

        // Starts at `position`, looking along `forward` (any length; straight up or down is
        // turned to just short of it), standing still.
        void Place(const donut::math::float3& position, const donut::math::float3& forward);

        // One frame of `seconds`.
        void Update(const Input& input, float seconds);

        [[nodiscard]] donut::math::float3 Position() const { return m_position; }
        [[nodiscard]] donut::math::float3 Forward() const;
        [[nodiscard]] donut::math::float3 Right() const;    // level with the ground
        [[nodiscard]] donut::math::float3 Velocity() const { return m_velocity; }
        [[nodiscard]] float Speed() const { return m_speed; }   // metres a second, without Shift

        float lookDegreesPerPixel = 0.12f;
        float fastFactor = 4.f;
        static constexpr float kMinSpeed = 0.5f;
        static constexpr float kMaxSpeed = 200.f;
        static constexpr float kDefaultSpeed = 5.f;   // a brisk run

    private:
        donut::math::float3 m_position = { 0.f, 0.f, 0.f };
        donut::math::float3 m_velocity = { 0.f, 0.f, 0.f };
        float m_yaw = 0.f;      // radians
        float m_pitch = 0.f;    // radians; positive looks up
        float m_speed = kDefaultSpeed;
    };
}
