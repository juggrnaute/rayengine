// RayEngine - placement edits that aren't gizmo drags: the Inspector's Transform with several
// instances selected, and where a prefab dropped in the Scene lands. No window or GPU, so it is
// covered by tests.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "editor/Commands.h"

#include <donut/core/math/math.h>
#include <string>
#include <vector>

namespace ray
{
    // The Transform the Inspector shows for a selection: the active instance's values, and for each
    // of position, rotation and scale (rows 0 to 2), which of X, Y, Z differ between the selected
    // instances (shown as "—", as Unity does).
    struct PlacementSummary
    {
        SceneDocument::Placement shown;
        bool mixed[3][3] = {};
    };
    // `active` is the instance whose values are shown (the last one selected).
    PlacementSummary SummarizePlacements(const SceneDocument& document, const std::vector<std::string>& ids,
        const std::string& active);

    // During a gizmo drag: the shown values from the active instance, the mixed flags kept (the
    // selection moves together, so which numbers differ stays the same).
    void RefreshShownPlacement(PlacementSummary& summary, const SceneDocument& document, const std::string& active);

    // One number of a placement: row 0 position, 1 rotation (degrees), 2 scale; axis 0 to 2.
    float& PlacementValue(SceneDocument::Placement& placement, int row, int axis);

    // An edit of one number in the Inspector with several selected: every instance gets the new
    // value on that axis and keeps its other values (Unity's multi-object editing). Instances that
    // already have it are left out.
    std::vector<SetPlacementCommand::Change> PlacementAxisEdit(const SceneDocument& document, const std::vector<std::string>& ids,
        int row, int axis, float value);

    // Where a prefab dropped in the Scene goes: its pivot on the surface under the cursor; with
    // nothing under it, where the cursor's ray meets the ground plane (height 0); looking up at the
    // sky, a few metres in front of the camera.
    donut::math::float3 DropPoint(const donut::math::float3& origin, const donut::math::float3& direction, bool hit,
        float distance);

    // Where a decal dropped on a surface goes (decals D2): at `point`, facing into the surface (its
    // +Z, the way it projects, against `normal`), its top towards the sky on a wall, and turned
    // `turnDegrees` about the way it projects (0: upright; a random turn gives copies of one decal
    // variety). `normal`: the surface's, in the world, facing the viewer.
    SceneDocument::Placement DecalPlacementOn(const donut::math::float3& point, const donut::math::float3& normal, float turnDegrees);
}
