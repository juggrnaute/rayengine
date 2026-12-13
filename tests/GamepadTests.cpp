// RayEngine - game controllers while playing (play/Gamepads, ray::Input's gamepad calls).
// Copyright (c) 2026 RayEngine contributors.

#include "play/GameRuntime.h"
#include "play/Gamepads.h"
#include "rayengine/Input.h"
#include "scene/SceneDocument.h"
#include "scene/SceneWorld.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace ray;

namespace
{
    std::array<RawGamepad, kGamepads> OnePad(RawGamepad pad)
    {
        pad.present = true;
        std::array<RawGamepad, kGamepads> pads{};
        pads[0] = pad;
        return pads;
    }
}

TEST_CASE("Gamepads: a stick's dead zone, the same every way round")
{
    float x = 0.1f, y = 0.05f;   // resting a hair off centre
    ApplyStickDeadZone(x, y);
    CHECK(x == 0.f);
    CHECK(y == 0.f);
    x = 1.f, y = 0.f;            // all the way
    ApplyStickDeadZone(x, y);
    CHECK(x == doctest::Approx(1.f));
    x = 0.9f, y = 0.9f;          // a corner past the edge (some controllers' are square)
    ApplyStickDeadZone(x, y);
    CHECK(std::sqrt(x * x + y * y) == doctest::Approx(1.f));
    CHECK(x == doctest::Approx(y));
    x = 0.575f, y = 0.f;         // halfway between the dead zone and the edge
    ApplyStickDeadZone(x, y);
    CHECK(x == doctest::Approx(0.5f));
    x = std::nanf(""), y = 0.f;
    ApplyStickDeadZone(x, y);
    CHECK(x == 0.f);
}

TEST_CASE("Gamepads: buttons in the game's order, sticks up as +y, triggers 0 to 1, pressed once")
{
    GamepadReader reader;
    RawGamepad pad;
    pad.buttons[0] = 1;    // A
    pad.buttons[12] = 1;   // the window system's d-pad right
    pad.buttons[14] = 1;   // its d-pad left
    pad.axes[1] = -1.f;    // left stick pushed away (the window system's y is down)
    pad.axes[2] = 0.5f;
    pad.axes[5] = 1.f;     // right trigger all the way
    // Play's first frame: held, but nothing counts as just pressed.
    GamepadFrame frame = reader.Read(OnePad(pad));
    CHECK(frame.connected == 1u);
    CHECK(frame.held[0][size_t(GamepadButton::A)] == 1);
    CHECK(frame.held[0][size_t(GamepadButton::Right)] == 1);
    CHECK(frame.held[0][size_t(GamepadButton::Left)] == 1);
    CHECK(frame.held[0][size_t(GamepadButton::Up)] == 0);
    CHECK(frame.held[0][size_t(GamepadButton::RightTrigger)] == 1);
    CHECK(frame.held[0][size_t(GamepadButton::LeftTrigger)] == 0);
    CHECK(frame.pressed[0][size_t(GamepadButton::A)] == 0);
    CHECK(frame.axes[0][1] == doctest::Approx(1.f));
    CHECK(frame.axes[0][2] > 0.f);
    CHECK(frame.axes[0][4] == 0.f);   // left trigger at rest (-1 from the window system)
    CHECK(frame.axes[0][5] == doctest::Approx(1.f));

    // Let go of A, then press it: pressed the frame it went down, not the next.
    pad.buttons[0] = 0;
    reader.Read(OnePad(pad));
    pad.buttons[0] = 1;
    frame = reader.Read(OnePad(pad));
    CHECK(frame.pressed[0][size_t(GamepadButton::A)] == 1);
    frame = reader.Read(OnePad(pad));
    CHECK(frame.pressed[0][size_t(GamepadButton::A)] == 0);
    CHECK(frame.held[0][size_t(GamepadButton::A)] == 1);

    // Play again with A still held: not a press.
    reader.Reset();
    frame = reader.Read(OnePad(pad));
    CHECK(frame.pressed[0][size_t(GamepadButton::A)] == 0);

    // None connected: nothing.
    frame = reader.Read({});
    CHECK(frame.connected == 0u);
    CHECK(frame.held[0][size_t(GamepadButton::A)] == 0);
}

TEST_CASE("Gamepads: ray::Input reads them through the runtime, and Input::Move takes keys or the stick")
{
    SceneWorld world;
    SceneDocument document{ world };
    GameRuntime runtime;
    runtime.Begin(document, world, nullptr);
    const detail::EngineApi* before = detail::g_api;
    detail::g_api = runtime.Api();   // (as a project's library has it)

    GamepadReader reader;
    PlayInput input;
    RawGamepad pad;
    pad.buttons[7] = 1;      // Start: ray's Menu
    pad.axes[0] = 0.6f;      // the left stick part way right
    reader.Read(OnePad(pad));
    input.pads = reader.Read(OnePad(pad));
    runtime.Tick(1.f / 60.f, input);
    CHECK(Input::GamepadConnected());
    CHECK_FALSE(Input::GamepadConnected(1));
    CHECK_FALSE(Input::GamepadConnected(7));
    CHECK(Input::Held(GamepadButton::Menu));
    CHECK_FALSE(Input::Held(GamepadButton::Menu, 1));
    CHECK_FALSE(Input::Pressed(GamepadButton::Menu));
    CHECK(Input::LeftStick().x > 0.4f);
    CHECK(Input::LeftStick().x < 0.6f);
    CHECK(Input::RightTrigger() == 0.f);

    // Walking: the stick part way is walking slowly; a key and the stick together never past 1.
    CHECK(Input::Move().x == doctest::Approx(Input::LeftStick().x));
    CHECK(Input::Move().y == 0.f);
    input.captured = true;
    input.keysHeld[size_t(Key::W)] = 1;
    runtime.Tick(1.f / 60.f, input);
    const Vec2 move = Input::Move();
    CHECK(move.y > 0.f);
    CHECK(move.x * move.x + move.y * move.y == doctest::Approx(1.f));
    // Keys alone: W and D together, a diagonal of length 1.
    input.pads = reader.Read({});
    input.keysHeld[size_t(Key::D)] = 1;
    runtime.Tick(1.f / 60.f, input);
    CHECK(Input::Move().x == doctest::Approx(std::sqrt(0.5f)));
    CHECK(Input::Move().y == doctest::Approx(std::sqrt(0.5f)));
    CHECK_FALSE(Input::GamepadConnected());

    detail::g_api = before;
    runtime.End();
}
