// RayEngine - play mode's fly camera (play/NoclipCamera).
// Copyright (c) 2026 RayEngine contributors.

#include "play/NoclipCamera.h"
#include "editor/EditorCamera.h"

#include <doctest/doctest.h>

using namespace donut::math;
using ray::NoclipCamera;

namespace
{
    // Runs `seconds` in 60 Hz frames with the same keys held.
    void Hold(NoclipCamera& camera, const NoclipCamera::Input& input, float seconds)
    {
        const int frames = int(seconds * 60.f + 0.5f);
        for (int i = 0; i < frames; ++i)
            camera.Update(input, 1.f / 60.f);
    }

    bool Near(const float3& a, const float3& b, float tolerance)
    {
        return length(a - b) <= tolerance;
    }
}

TEST_CASE("Noclip camera: starts where it's placed, looking the same way as the editor's camera")
{
    // Play starts from the editor's view: same position, same direction.
    ray::EditorCamera editor;
    editor.LookAt(float3(3.f, 2.f, 8.f), float3(-1.f, 0.5f, 0.f));
    NoclipCamera camera;
    camera.Place(editor.Position(), editor.Forward());
    CHECK(Near(camera.Position(), editor.Position(), 1e-5f));
    CHECK(Near(camera.Forward(), editor.Forward(), 1e-5f));
    CHECK(Near(camera.Right(), editor.Right(), 1e-5f));
    CHECK(length(camera.Velocity()) == 0.f);
}

TEST_CASE("Noclip camera: W flies along the view, climbing when looking up")
{
    NoclipCamera camera;
    camera.Place(float3(0.f), normalize(float3(0.f, 1.f, -1.f)));   // 45 degrees up
    NoclipCamera::Input input;
    input.forward = 1.f;
    Hold(camera, input, 2.f);
    const float3 p = camera.Position();
    CHECK(p.y > 0.f);
    CHECK(p.z < 0.f);
    CHECK(p.y == doctest::Approx(-p.z).epsilon(0.01));
    // About the speed for the time held (less a moment of easing in).
    CHECK(length(p) == doctest::Approx(2.f * NoclipCamera::kDefaultSpeed).epsilon(0.03));
}

TEST_CASE("Noclip camera: A and D stay level, Space and Ctrl go straight up and down")
{
    NoclipCamera camera;
    camera.Place(float3(0.f), normalize(float3(0.f, -1.f, -1.f)));   // looking down
    NoclipCamera::Input input;
    input.right = 1.f;
    Hold(camera, input, 1.f);
    CHECK(camera.Position().y == doctest::Approx(0.f));
    CHECK(camera.Position().x > 4.f);

    camera.Place(float3(0.f), float3(0.f, 0.f, -1.f));
    input = {};
    input.up = 1.f;
    Hold(camera, input, 1.f);
    CHECK(Near(normalize(camera.Position()), float3(0.f, 1.f, 0.f), 1e-4f));
    input.up = -1.f;
    Hold(camera, input, 3.f);
    CHECK(camera.Position().y < 0.f);
}

TEST_CASE("Noclip camera: diagonals aren't faster, Shift is four times as fast")
{
    NoclipCamera straight, diagonal, fast;
    for (NoclipCamera* c : { &straight, &diagonal, &fast })
        c->Place(float3(0.f), float3(0.f, 0.f, -1.f));
    NoclipCamera::Input input;
    input.forward = 1.f;
    Hold(straight, input, 1.f);
    input.right = 1.f;
    Hold(diagonal, input, 1.f);
    input.right = 0.f;
    input.fast = true;
    Hold(fast, input, 1.f);
    CHECK(length(diagonal.Position()) == doctest::Approx(length(straight.Position())).epsilon(0.001));
    CHECK(length(fast.Position()) == doctest::Approx(4.f * length(straight.Position())).epsilon(0.001));
}

TEST_CASE("Noclip camera: letting go stops it quickly, whatever the frame rate")
{
    NoclipCamera a, b;
    a.Place(float3(0.f), float3(0.f, 0.f, -1.f));
    b.Place(float3(0.f), float3(0.f, 0.f, -1.f));
    NoclipCamera::Input input;
    input.forward = 1.f;
    for (int i = 0; i < 60; ++i)
        a.Update(input, 1.f / 60.f);
    for (int i = 0; i < 240; ++i)
        b.Update(input, 1.f / 240.f);
    CHECK(Near(a.Position(), b.Position(), 0.02f));   // the easing doesn't depend on the frame rate

    input.forward = 0.f;
    Hold(a, input, 0.3f);
    CHECK(length(a.Velocity()) == 0.f);
    // A long frame (a hitch) counts as at most a quarter second.
    NoclipCamera c;
    c.Place(float3(0.f), float3(0.f, 0.f, -1.f));
    input.forward = 1.f;
    c.Update(input, 5.f);
    CHECK(length(c.Position()) < 0.25f * NoclipCamera::kDefaultSpeed + 1e-4f);
}

TEST_CASE("Noclip camera: the mouse turns it, never past straight up or down")
{
    NoclipCamera camera;
    camera.Place(float3(0.f), float3(0.f, 0.f, -1.f));
    NoclipCamera::Input input;
    input.look = float2(90.f / camera.lookDegreesPerPixel, 0.f);   // 90 degrees to the right
    camera.Update(input, 1.f / 60.f);
    CHECK(Near(camera.Forward(), float3(1.f, 0.f, 0.f), 1e-4f));
    input.look = float2(0.f, -10000.f);   // far up
    camera.Update(input, 1.f / 60.f);
    CHECK(camera.Forward().y < 1.f);
    CHECK(camera.Forward().y > 0.99f);
    CHECK(length(camera.Right()) == doctest::Approx(1.f));
}

TEST_CASE("Noclip camera: the scroll wheel sets the speed, within limits")
{
    NoclipCamera camera;
    NoclipCamera::Input input;
    input.scroll = 1.f;
    camera.Update(input, 0.f);
    CHECK(camera.Speed() == doctest::Approx(NoclipCamera::kDefaultSpeed * 1.25f));
    input.scroll = 100.f;
    camera.Update(input, 0.f);
    CHECK(camera.Speed() == doctest::Approx(NoclipCamera::kMaxSpeed));
    input.scroll = -1000.f;
    camera.Update(input, 0.f);
    CHECK(camera.Speed() == doctest::Approx(NoclipCamera::kMinSpeed));
}
