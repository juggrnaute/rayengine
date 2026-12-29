// RayEngine - camera paths (docs/plans/video.md): a Camera Path's keys (its children with a Camera Key) as places in time, and where the
// camera is between them. For filming a scene (the Camera Path window). No GPU, so it's covered by tests.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "scene/SceneWorld.h"

#include <donut/core/math/math.h>
#include <vector>

namespace ray
{
    struct PathKey
    {
        flecs::entity_t entity = 0;
        float seconds = 0.f;
        donut::math::float3 eye = donut::math::float3(0.f);
        donut::math::float3 forward = donut::math::float3(0.f, 0.f, 1.f);
        float fieldOfView = 50.f;   // vertical, degrees
    };

    struct PathView
    {
        donut::math::float3 eye = donut::math::float3(0.f);
        donut::math::float3 forward = donut::math::float3(0.f, 0.f, 1.f);
        float fieldOfView = 50.f;
    };

    // The scene's Camera Paths, in the scene's order: those in the current stage and switched on.
    std::vector<flecs::entity> ScenePaths(SceneWorld& world);
    // A path's keys in time order (keys at the same time: in the scene's order). Transforms as last worked out.
    std::vector<PathKey> PathKeys(SceneWorld& world, flecs::entity path);
    // How long it lasts: its last key's time (it starts at 0 whatever the first key's is).
    float PathSeconds(const std::vector<PathKey>& keys);
    // The camera at a moment: smoothly through every key, held before the first and after the last. `easeEnds`: it starts and
    // stops gently; otherwise it's already moving. Two keys in the same place hold still between them.
    PathView PathViewAt(const std::vector<PathKey>& keys, float seconds, bool easeEnds);
    // How many pictures it takes: one at the start and one each 1/`frameRate` s, the end's included.
    uint32_t PathFrames(float seconds, uint32_t frameRate);
}
