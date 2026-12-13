// RayEngine - the scene's wind (Deform D1, docs/plans/deform.md): the first Wind component on and
// drawn (the lowest entity ID, as the post effects), as the engine block's values every shader
// reads (shaders/surface/EngineBlock.h). No Wind: still air.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "scene/SceneWorld.h"
#include "surface/EngineBlock.h"

#include <cstddef>

namespace ray
{
    // Fills the wind part of `block` (time is the caller's). `count`, if given: how many Winds are on.
    // `swayDistance`, if given: the Wind's Sway Distance (0, everywhere, with no Wind).
    void SceneWind(SceneWorld& world, shader::EngineBlock& block, size_t* count = nullptr, float* swayDistance = nullptr);
}
