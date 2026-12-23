// RayEngine - the scene's height fog, as the renderer takes it (the fog spike): the first Height
// Fog component that is on, on an entity that is drawn (switched on, in the current stage: prefab
// mode shows the prefab's own fog). No GPU, so it is covered by tests.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "FogParameters.h"
#include "scene/SceneWorld.h"

namespace ray
{
    // Fog off (enabled = 0) when there is none. `count` (optional) gets how many are on, so a
    // second one can be reported (only one counts). With an Ocean (water W3), the fog stops at its
    // surface (hasFloor, floorHeight).
    // `global`: the game's graphics settings' Fog Quality (ray::Graphics; Low to Ultra), which a fog
    // whose Quality is Global follows. A fog with a Quality of its own keeps it.
    // `chosen`: gets the one that counts, for its Shader (untouched with none). FogConstants.shaded is left 0:
    // the viewer sets it once it has found the shader.
    shader::FogConstants SceneFog(SceneWorld& world, size_t* count = nullptr, HeightFog::Quality global = HeightFog::Quality::High,
        HeightFog* chosen = nullptr);

    // How finely the lit fog is computed: Height Fog's Quality preset, or Custom's own values.
    struct FogGrid
    {
        uint32_t cellSize = 8;      // screen pixels per cell, across
        uint32_t sliceCount = 64;   // slices from the camera to Max Distance
        uint32_t raysPerCell = 4;   // light samples per cell per frame
    };
    FogGrid FogGridOf(const HeightFog& fog, HeightFog::Quality global = HeightFog::Quality::High);
    // The GPU memory the fog's grid takes for `grid` at a render size of `width` x `height` (as
    // FogPass::MemoryBytes counts it, the smoke's volume left out): seven grids of four 16-bit
    // values and a byte a cell, and the tiles' depths.
    uint64_t FogGridBytes(const FogGrid& grid, uint32_t width, uint32_t height);

    // Height Fog's settings as the shaders take them.
    shader::FogConstants FogConstantsFrom(const HeightFog& fog, HeightFog::Quality global = HeightFog::Quality::High);

    // The fog for drawing spray over the surf (water R5, which the fog's grid draws): the scene's own
    // unchanged when there is one; with none, a fog of no thickness (nothing but the spray shows)
    // reaching `reach` metres on Medium's grid.
    shader::FogConstants FogForSpray(const shader::FogConstants& fog, float reach);

    // The fog for lighting particles that take the scene's light (particles P2a: the grid lights the
    // cells they're in): the scene's own unchanged when it has fog (its Max Distance the grid's reach;
    // particles beyond take the far light); with none, a fog of no thickness (as for spray) reaching
    // `reach` metres, or further if the spray's already reaches further.
    shader::FogConstants FogForParticles(const shader::FogConstants& fog, float reach);
}
