// RayEngine - placement edits for several instances, and where dropped prefabs land.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/PlacementEdits.h"
#include "scene/DecalGrid.h"

#include <cmath>

using namespace donut::math;

namespace ray
{
    float& PlacementValue(SceneDocument::Placement& placement, int row, int axis)
    {
        float3& vector = row == 0 ? placement.position : row == 1 ? placement.rotationDegrees : placement.scale;
        return axis == 0 ? vector.x : axis == 1 ? vector.y : vector.z;
    }

    PlacementSummary SummarizePlacements(const SceneDocument& document, const std::vector<std::string>& ids, const std::string& active)
    {
        PlacementSummary summary;
        if (flecs::entity instance = document.Find(active))
            summary.shown = document.GetPlacement(instance);
        for (const std::string& id : ids)
        {
            const flecs::entity instance = document.Find(id);
            if (!instance)
                continue;
            SceneDocument::Placement placement = document.GetPlacement(instance);
            for (int row = 0; row < 3; ++row)
                for (int axis = 0; axis < 3; ++axis)
                    if (PlacementValue(placement, row, axis) != PlacementValue(summary.shown, row, axis))
                        summary.mixed[row][axis] = true;
        }
        return summary;
    }

    void RefreshShownPlacement(PlacementSummary& summary, const SceneDocument& document, const std::string& active)
    {
        if (const flecs::entity instance = document.Find(active))
            summary.shown = document.GetPlacement(instance);
    }

    std::vector<SetPlacementCommand::Change> PlacementAxisEdit(const SceneDocument& document, const std::vector<std::string>& ids,
        int row, int axis, float value)
    {
        std::vector<SetPlacementCommand::Change> changes;
        changes.reserve(ids.size());
        for (const std::string& id : ids)
        {
            const flecs::entity instance = document.Find(id);
            if (!instance)
                continue;
            const SceneDocument::Placement before = document.GetPlacement(instance);
            SceneDocument::Placement after = before;
            PlacementValue(after, row, axis) = value;
            if (!(after == before))
                changes.push_back({ id, before, after });
        }
        return changes;
    }

    float3 DropPoint(const float3& origin, const float3& direction, bool hit, float distance)
    {
        if (hit)
            return origin + direction * distance;
        // The ground plane, if the ray meets it within a reasonable distance.
        constexpr float kMaxGroundDistance = 1000.f;
        if (std::abs(direction.y) > 1e-4f)
        {
            const float t = -origin.y / direction.y;
            if (t > 0.f && t < kMaxGroundDistance)
                return origin + direction * t;
        }
        constexpr float kInFront = 10.f;
        return origin + direction * kInFront;
    }

    SceneDocument::Placement DecalPlacementOn(const float3& point, const float3& normal, float turnDegrees)
    {
        SceneDocument::Placement placement;
        placement.position = point;
        placement.rotationDegrees = EulerDegreesFromRotation(DecalAxesOn(normal, turnDegrees), float3(0.f));
        return placement;
    }
}
