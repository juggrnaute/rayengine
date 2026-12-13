// RayEngine - game controllers while playing (ray::Input's gamepad calls): what the window system
// reports for each, turned into what the game reads (buttons held and pressed this frame, sticks with
// their dead zone, triggers 0 to 1). No GPU, no window: the Viewer polls the controllers and hands
// their raw state here, so the tests can feed it their own.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <array>
#include <cstdint>

namespace ray
{
    inline constexpr int kGamepads = 4;          // read at once: the first four connected
    inline constexpr int kGamepadButtons = 16;   // ray::GamepadButton's
    inline constexpr int kGamepadAxes = 6;       // left x, left y, right x, right y, left trigger, right trigger

    // One controller as the window system reports it (GLFW's gamepad layout: its buttons A, B, X, Y,
    // bumpers, Back, Start, Guide, the stick clicks, then the d-pad up, right, down, left; its axes the
    // sticks -1 to 1 with y down, the triggers -1 at rest to 1).
    struct RawGamepad
    {
        bool present = false;
        uint8_t buttons[15] = {};
        float axes[6] = { 0.f, 0.f, 0.f, 0.f, -1.f, -1.f };
    };

    // What the game reads, for every controller at once (FrameState's copy of it).
    struct GamepadFrame
    {
        uint32_t connected = 0;                           // bit n: controller n is there
        uint8_t held[kGamepads][kGamepadButtons] = {};    // by ray::GamepadButton
        uint8_t pressed[kGamepads][kGamepadButtons] = {}; // went down this frame
        float axes[kGamepads][kGamepadAxes] = {};         // sticks -1 to 1 (y up), triggers 0 to 1
    };

    // A stick's dead zone: inside it reads exactly 0, outside it is stretched back to the full -1 to 1,
    // the same in every direction (so diagonals aren't faster), never longer than 1.
    inline constexpr float kStickDeadZone = 0.15f;
    void ApplyStickDeadZone(float& x, float& y);

    // Turns each frame's raw state into the game's; remembers last frame's buttons for "pressed".
    class GamepadReader
    {
    public:
        GamepadFrame Read(const std::array<RawGamepad, kGamepads>& pads);
        // Play started again: nothing counts as pressed on the first frame for a button already held.
        void Reset() { m_started = false; }

    private:
        uint8_t m_was[kGamepads][kGamepadButtons] = {};
        bool m_started = false;
    };
}
