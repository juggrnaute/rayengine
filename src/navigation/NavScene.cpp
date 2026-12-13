// RayEngine - what navigation takes from the scene besides its colliders: see NavScene.h.
// Copyright (c) 2026 RayEngine contributors.

#include "navigation/NavScene.h"

#include "scene/Components.h"
#include "scene/Flecs.h"
#include "scene/SceneWorld.h"

#include <cmath>

using namespace donut::math;

namespace ray
{
    std::vector<NavWater> NavWatersOf(SceneWorld& world)
    {
        std::vector<NavWater> out;
        world.World().each([&](flecs::entity entity, const Water& water) {
            if (!water.enabled || !water.present || !world.InCurrentStage(entity) || !SceneWorld::ActiveInHierarchy(entity))
                return;
            const WorldTransform* placed = entity.try_get<WorldTransform>();
            if (!placed)
                return;
            NavWater w;
            w.level = placed->value.m_translation.y;
            w.everywhere = water.mode == Water::Mode::Ocean;
            if (!w.everywhere)
            {
                // The plane's own X and Z in the world (rows of the transform), flattened onto the ground.
                const float3 x = placed->value.m_linear.row0, z = placed->value.m_linear.row2;
                const float xLength = std::sqrt(x.x * x.x + x.z * x.z);
                w.centre = float2(placed->value.m_translation.x, placed->value.m_translation.z);
                w.axisX = xLength > 1e-6f ? float2(x.x / xLength, x.z / xLength) : float2(1.f, 0.f);
                w.halfSize = float2(0.5f * water.width * length(x), 0.5f * water.length * length(z));
            }
            out.push_back(w);
        });
        return out;
    }
}
