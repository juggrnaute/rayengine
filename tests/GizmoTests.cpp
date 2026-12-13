// RayEngine - gizmo tests: what moving, rotating and scaling with the gizmos does to instances,
// and reading Euler angles back from a rotation without jumps.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "editor/EditorCamera.h"
#include "editor/GizmoMath.h"

using namespace ray;
using namespace donut::math;

namespace
{
    bool Near(const float3& a, const float3& b, float tolerance = 1e-3f)
    {
        return length(a - b) < tolerance;
    }

    SceneDocument::Placement Placed(float3 position, float3 rotation = float3(0.f), float3 scale = float3(1.f))
    {
        SceneDocument::Placement p;
        p.position = position;
        p.rotationDegrees = rotation;
        p.scale = scale;
        return p;
    }

    // The frame after ImGuizmo turned it by `degrees` about the world axis `axis`, around its centre.
    affine3 Turned(const affine3& frame, const float3& axis, float degreesTurned)
    {
        affine3 now = frame;
        now.m_linear = frame.m_linear * rotationQuat(axis, radians(degreesTurned)).toMatrix();
        return now;
    }
}

TEST_CASE("Gizmo: Euler angles read back as written, in Unity's order")
{
    const float3 cases[] = { { 0, 0, 0 }, { 30, 0, 0 }, { 0, 45, 0 }, { 0, 0, 60 }, { 10, 20, 30 }, { -35, 120, -75 }, { 80, -170, 15 } };
    for (const float3& e : cases)
    {
        const float3x3 r = PlacementMatrix(Placed(float3(0.f), e)).m_linear;
        CHECK(Near(EulerDegreesFromRotation(r, e), e));
        CHECK(Near(EulerDegreesFromRotation(r, float3(0.f)), e, 1e-2f));   // and without a hint, for these
    }
}

TEST_CASE("Gizmo: of the equivalent angles, the one nearest the instance's own is kept")
{
    // 370 degrees is 10 degrees; an instance authored at 370 stays at 370.
    const float3x3 r = PlacementMatrix(Placed(float3(0.f), float3(0, 370, 0))).m_linear;
    CHECK(Near(EulerDegreesFromRotation(r, float3(0, 365, 0)), float3(0, 370, 0)));
    // (180, 0, 180) and (0, 180, 0) are the same rotation: keep whichever the instance used.
    const float3x3 flipped = PlacementMatrix(Placed(float3(0.f), float3(180, 0, 180))).m_linear;
    CHECK(Near(EulerDegreesFromRotation(flipped, float3(179, 1, 179)), float3(180, 0, 180), 1e-2f));
    CHECK(Near(EulerDegreesFromRotation(flipped, float3(1, 179, 1)), float3(0, 180, 0), 1e-2f));
}

TEST_CASE("Gizmo: moving moves every selected instance by the same amount")
{
    const SceneDocument::Placement active = Placed(float3(1, 0, 2), float3(0, 30, 0));
    const SceneDocument::Placement other = Placed(float3(-4, 1, 0), float3(0, 0, 90), float3(2.f));
    const affine3 start = GizmoFrame(active, active.position, true);
    affine3 now = start;
    now.m_translation += float3(3, 0, -1);

    const SceneDocument::Placement a = ApplyGizmo(GizmoTool::Move, start, now, active);
    const SceneDocument::Placement b = ApplyGizmo(GizmoTool::Move, start, now, other);
    CHECK(Near(a.position, float3(4, 0, 1)));
    CHECK(Near(b.position, float3(-1, 1, -1)));
    CHECK(Near(a.rotationDegrees, active.rotationDegrees));
    CHECK(Near(b.scale, other.scale));
}

TEST_CASE("Gizmo: rotating turns instances about the pivot and adds to their rotation")
{
    const SceneDocument::Placement active = Placed(float3(0, 0, 0), float3(0, 20, 0), float3(1, 2, 3));
    const SceneDocument::Placement other = Placed(float3(2, 0, 0));
    const affine3 start = GizmoFrame(active, active.position, false);   // Global
    const affine3 now = Turned(start, float3(0, 1, 0), 90.f);

    const SceneDocument::Placement a = ApplyGizmo(GizmoTool::Rotate, start, now, active);
    CHECK(Near(a.position, active.position));
    CHECK(Near(a.rotationDegrees, float3(0, 110, 0), 1e-2f));
    CHECK(Near(a.scale, active.scale));                      // scale untouched

    // The other one swings around the pivot: a quarter turn about +Y takes +X to -Z.
    const SceneDocument::Placement b = ApplyGizmo(GizmoTool::Rotate, start, now, other);
    CHECK(Near(b.position, float3(0, 0, -2)));
    CHECK(Near(b.rotationDegrees, float3(0, 90, 0), 1e-2f));
}

TEST_CASE("Gizmo: rotating past a half turn keeps counting, without flipping the angles")
{
    SceneDocument::Placement p = Placed(float3(0.f), float3(0, 170, 0));
    const affine3 start = GizmoFrame(p, p.position, true);
    const SceneDocument::Placement turned = ApplyGizmo(GizmoTool::Rotate, start, Turned(start, float3(0, 1, 0), 30.f), p);
    CHECK(Near(turned.rotationDegrees, float3(0, 200, 0), 1e-2f));
}

TEST_CASE("Gizmo: scaling multiplies each instance's scale and spreads positions from the pivot")
{
    const SceneDocument::Placement active = Placed(float3(0.f), float3(0.f), float3(2, 1, 1));
    const SceneDocument::Placement other = Placed(float3(1, 0, 0));
    const affine3 start = GizmoFrame(active, active.position, true);
    affine3 now = start;
    now.m_linear.row0 *= 3.f;   // ImGuizmo stretched the frame's X axis three times

    const SceneDocument::Placement a = ApplyGizmo(GizmoTool::Scale, start, now, active);
    CHECK(Near(a.scale, float3(6, 1, 1)));
    CHECK(Near(a.position, float3(0.f)));
    const SceneDocument::Placement b = ApplyGizmo(GizmoTool::Scale, start, now, other);
    CHECK(Near(b.scale, float3(3, 1, 1)));
    CHECK(Near(b.position, float3(3, 0, 0)));
}

TEST_CASE("Gizmo: the camera matrices put points where the renderer draws them")
{
    const float3 position(2, 3, 9), forward = normalize(float3(-0.2f, -0.3f, -1.f)), up(0, 1, 0);
    const float2 size(1600.f, 900.f);
    float view[16], projection[16];
    GizmoCameraMatrices(position, forward, up, 50.f, size.x / size.y, view, projection);
    const float3 points[] = { { 0, 0, 0 }, { 1, 2, -3 }, { -4, 0.5f, 1 } };
    for (const float3& point : points)
    {
        // Row vector times view, then projection; then to pixels (y down).
        float clip[4] = {};
        float camera[4] = {};
        const float in[4] = { point.x, point.y, point.z, 1.f };
        for (int c = 0; c < 4; ++c)
            for (int r = 0; r < 4; ++r)
                camera[c] += in[r] * view[r * 4 + c];
        for (int c = 0; c < 4; ++c)
            for (int r = 0; r < 4; ++r)
                clip[c] += camera[r] * projection[r * 4 + c];
        const float2 pixel((clip[0] / clip[3] * 0.5f + 0.5f) * size.x, (0.5f - clip[1] / clip[3] * 0.5f) * size.y);
        float2 expected;
        REQUIRE(ProjectToViewport(position, forward, up, 50.f, size, point, expected));
        CHECK(pixel.x == doctest::Approx(expected.x).epsilon(0.001));
        CHECK(pixel.y == doctest::Approx(expected.y).epsilon(0.001));
    }

    // Transforms survive the trip to ImGuizmo's layout and back.
    const affine3 t = PlacementMatrix(Placed(float3(1, 2, 3), float3(10, 20, 30), float3(1, 2, 3)));
    float m[16];
    ToGizmoMatrix(t, m);
    const affine3 back = FromGizmoMatrix(m);
    CHECK(Near(back.m_translation, t.m_translation));
    CHECK(Near(back.m_linear.row1, t.m_linear.row1));
}

TEST_CASE("Align with View: an object moved to the view and turned to look along it, its scale kept")
{
    // Looking down at 45 degrees towards +X: the object's front (+Z, decision 0017) points that way.
    const float3 forward = normalize(float3(1.f, -1.f, 0.f));
    const SceneDocument::Placement aligned = AlignedWithView(Placed(float3(0.f), float3(0.f, 30.f, 0.f), float3(2.f)),
        float3(5.f, 6.f, 7.f), forward, float3(0.f, 1.f, 0.f));
    CHECK(Near(aligned.position, float3(5.f, 6.f, 7.f)));
    CHECK(Near(aligned.scale, float3(2.f)));
    const quat rotation = RotationFromEulerDegrees(aligned.rotationDegrees);
    CHECK(Near(applyQuat(rotation, float3(0.f, 0.f, 1.f)), forward));
    // No roll: its up as high as it can be, its right (-X) level.
    CHECK(applyQuat(rotation, float3(0.f, 1.f, 0.f)).y > 0.7f);
    CHECK(std::abs(applyQuat(rotation, float3(-1.f, 0.f, 0.f)).y) < 1e-3f);
    // Straight down (the Top view): still a turn, no NaNs.
    const SceneDocument::Placement down = AlignedWithView(Placed(float3(0.f)), float3(0.f, 10.f, 0.f), float3(0.f, -1.f, 0.f),
        float3(0.f, 0.f, 1.f));
    CHECK(Near(applyQuat(RotationFromEulerDegrees(down.rotationDegrees), float3(0.f, 0.f, 1.f)), float3(0.f, -1.f, 0.f)));
}
