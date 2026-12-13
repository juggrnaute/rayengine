// RayEngine - the scene's Point and Spot lights, as the renderers take them (lights and sky L2):
// every one that is on and drawn (switched on, in the current stage), as records for the light
// list (LocalLights.h), in a stable order (by entity), with their entities so the renderer knows
// when the set changed. No GPU, so it is covered by tests.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "LocalLights.h"
#include "scene/SceneWorld.h"

#include <cstdint>
#include <vector>

namespace ray
{
    struct SceneLightList
    {
        std::vector<shader::TriangleLight> lights;
        std::vector<uint64_t> entities;     // the entity each light belongs to, in the same order
    };

    SceneLightList SceneLights(SceneWorld& world);
}
