// RayEngine - the scene's sun, as the renderers take it (lights and sky L1): the first Directional
// Light that is on, on an entity that is drawn (switched on, in the current stage), shining along
// its entity's forward (+Z). No GPU, so it is covered by tests.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "SunParameters.h"
#include "scene/SceneWorld.h"

namespace ray
{
    // No sun (shader::SunEnabled false) when there is none. `count` (optional) gets how many are on, so a second
    // one can be reported (only one counts).
    shader::SunConstants SceneSun(SceneWorld& world, size_t* count = nullptr);
}
