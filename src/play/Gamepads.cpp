// RayEngine - game controllers while playing: see Gamepads.h.
// Copyright (c) 2026 RayEngine contributors.

#include "play/Gamepads.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ray
{
    namespace
    {
        // ray::GamepadButton's order (include/rayengine/Input.h) from GLFW's: -1 for the triggers (from
        // their axes).
        constexpr int kFromRaw[kGamepadButtons] = {
            0,    // A
            1,    // B
            2,    // X
            3,    // Y
            4,    // LeftBumper
            5,    // RightBumper
            6,    // View (GLFW's Back)
            7,    // Menu (GLFW's Start)
            9,    // LeftStick (pressed in)
            10,   // RightStick
            11,   // Up
            13,   // Down
            14,   // Left
            12,   // Right
            -1,   // LeftTrigger (pressed past halfway)
            -1,   // RightTrigger
        };
        constexpr int kLeftTriggerButton = 14;
        constexpr int kRightTriggerButton = 15;
    }

    void ApplyStickDeadZone(float& x, float& y)
    {
        const float length = std::sqrt(x * x + y * y);
        if (!(length > kStickDeadZone))   // (NaN too)
        {
            x = y = 0.f;
            return;
        }
        const float stretched = std::min((length - kStickDeadZone) / (1.f - kStickDeadZone), 1.f);
        x *= stretched / length;
        y *= stretched / length;
    }

    GamepadFrame GamepadReader::Read(const std::array<RawGamepad, kGamepads>& pads)
    {
        GamepadFrame frame;
        for (int p = 0; p < kGamepads; ++p)
        {
            const RawGamepad& raw = pads[size_t(p)];
            if (!raw.present)
                continue;
            frame.connected |= 1u << p;
            float* axes = frame.axes[p];
            axes[0] = raw.axes[0];
            axes[1] = -raw.axes[1];   // (up is +y for the game)
            axes[2] = raw.axes[2];
            axes[3] = -raw.axes[3];
            ApplyStickDeadZone(axes[0], axes[1]);
            ApplyStickDeadZone(axes[2], axes[3]);
            for (int t = 4; t < 6; ++t)
            {
                const float v = std::isfinite(raw.axes[t]) ? (raw.axes[t] + 1.f) * 0.5f : 0.f;
                axes[t] = v < 0.02f ? 0.f : std::min(v, 1.f);   // (a trigger at rest can read a hair above it)
            }
            for (int b = 0; b < kGamepadButtons; ++b)
                frame.held[p][b] = kFromRaw[b] >= 0 ? (raw.buttons[kFromRaw[b]] ? 1 : 0) : 0;
            frame.held[p][kLeftTriggerButton] = axes[4] > 0.5f ? 1 : 0;
            frame.held[p][kRightTriggerButton] = axes[5] > 0.5f ? 1 : 0;
        }
        for (int p = 0; p < kGamepads; ++p)
            for (int b = 0; b < kGamepadButtons; ++b)
                frame.pressed[p][b] = m_started && frame.held[p][b] && !m_was[p][b] ? 1 : 0;
        std::memcpy(m_was, frame.held, sizeof m_was);
        m_started = true;
        return frame;
    }
}
