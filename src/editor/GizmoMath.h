// RayEngine - the math behind the move, rotate and scale gizmos, without the gizmo itself
// (ImGuizmo draws it and reads the mouse; see EditorViewport.cpp), so it is covered by tests.
//
// A drag works on a "gizmo frame": a transform placed at the pivot and turned like the active
// instance (Local) or the world (Global). ImGuizmo moves, turns or scales that frame; every
// selected instance then follows the frame's change since the drag began, from where it was when
// the drag began (so nothing drifts over a long drag).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "scene/SceneDocument.h"

#include <donut/core/math/math.h>

namespace ray
{
    // Unity's tools: Q view (no gizmo), W move, E rotate, R scale.
    enum class GizmoTool { View, Move, Rotate, Scale };

    // Unity's "increment snapping" while Ctrl is held: metres, degrees, and scale steps.
    struct GizmoSnap
    {
        float move = 0.25f;
        float rotate = 15.f;
        float scale = 0.1f;
    };

    // An instance's placement as a transform (row vectors: scale, then rotate, then move).
    donut::math::affine3 PlacementMatrix(const SceneDocument::Placement& placement);

    // The frame the gizmo starts from: at `pivot`, turned like `active` when `local`, unscaled.
    donut::math::affine3 GizmoFrame(const SceneDocument::Placement& active, const donut::math::float3& pivot, bool local);

    // Where an instance ends up when the gizmo frame went from `start` to `now`: moved and turned
    // with the frame (around the pivot), or for the scale tool, its own scale multiplied by the
    // frame's (and its position scaled away from the pivot). Rotation stays in Euler degrees close
    // to the instance's own, so a value typed in the Inspector doesn't jump to an equivalent one.
    SceneDocument::Placement ApplyGizmo(GizmoTool tool, const donut::math::affine3& start, const donut::math::affine3& now,
        const SceneDocument::Placement& placement);

    // Matrices the way ImGuizmo takes them: 16 floats, row vectors (translation in elements 12 to
    // 14). The camera's view and projection (right-handed, OpenGL-style depth), and transforms.
    void GizmoCameraMatrices(const donut::math::float3& position, const donut::math::float3& forward, const donut::math::float3& up,
        float verticalFovDegrees, float aspect, float view[16], float projection[16]);
    void ToGizmoMatrix(const donut::math::affine3& transform, float out[16]);
    donut::math::affine3 FromGizmoMatrix(const float matrix[16]);

    // (EulerDegreesFromRotation, shared with reparenting, is in scene/Components.h.)

    // A placement relative to a parent (whose transform in the world is `parentWorld`), seen in the
    // world; and back. With no parent (identity), both give back exactly what they were given.
    SceneDocument::Placement WorldPlacement(const SceneDocument::Placement& local, const donut::math::affine3& parentWorld);
    SceneDocument::Placement LocalPlacement(const SceneDocument::Placement& world, const donut::math::affine3& parentWorld,
        const donut::math::float3& hintDegrees);

    // Align with View (2026-11-04): `world` (a placement in the world) moved to `eye` and turned
    // so its front (+Z, decision 0017) looks along `forward` with its up towards `up` (no roll); its
    // scale kept, its angles the ones nearest its own.
    SceneDocument::Placement AlignedWithView(const SceneDocument::Placement& world, const donut::math::float3& eye,
        const donut::math::float3& forward, const donut::math::float3& up);
}
