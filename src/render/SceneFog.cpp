// RayEngine - the scene's height fog.
// Copyright (c) 2026 RayEngine contributors.

#include "render/SceneFog.h"
#include "render/Zeroed.h"

#include <algorithm>

namespace ray
{
    FogGrid FogGridOf(const HeightFog& fog, HeightFog::Quality global)
    {
        // Global: the game's setting (Low to Ultra; anything else counts as High, its default).
        if (fog.quality == HeightFog::Quality::Global)
        {
            HeightFog followed = fog;
            followed.quality = global == HeightFog::Quality::Global || global == HeightFog::Quality::Custom ? HeightFog::Quality::High : global;
            return FogGridOf(followed);
        }
        // The presets, as HDRP's Volumetric Fog Quality. Medium is what the fog spike was tuned at
        // (F2). Low halves the grid across and down, and the rays: about a quarter of the cost.
        // High, the default (2026-10-13: quality first), doubles the slices (detail along
        // the view) and the rays (less grain), keeping the cell size: its memory doubles, not
        // quadruples.
        // One ray per cell per frame in every preset (2026-10-20, his forest at 1114x532: High
        // with 8 rays 6 ms, 4 rays 3 ms "looks the same", 1 ray "looks pretty good too"; each ray a
        // shadow ray through the canopy, and the frames' blend averages them): the presets differ
        // in their grid. Custom keeps more rays for moving and flickering lights.
        switch (fog.quality)
        {
        case HeightFog::Quality::Low: return { 16, 64, 1 };
        case HeightFog::Quality::High: return { 8, 128, 1 };
        // Ultra: High at 4 px cells, four times the cells.
        case HeightFog::Quality::Ultra: return { 4, 128, 1 };
        case HeightFog::Quality::Custom:
            return { uint32_t(std::clamp(fog.cellSize, 4, 32)), uint32_t(std::clamp(fog.sliceCount, 16, 256)),
                uint32_t(std::clamp(fog.raysPerCell, 1, 16)) };
        case HeightFog::Quality::Medium:
        default: return { 8, 64, 1 };
        }
    }

    uint64_t FogGridBytes(const FogGrid& grid, uint32_t width, uint32_t height)
    {
        const uint64_t cell = std::max(grid.cellSize, 1u);
        const uint64_t x = (width + cell - 1) / cell, y = (height + cell - 1) / cell;
        return x * y * grid.sliceCount * (8 * 7 + 1) + x * y * 8;
    }

    shader::FogConstants FogConstantsFrom(const HeightFog& fog, HeightFog::Quality global)
    {
        shader::FogConstants c = Zeroed<shader::FogConstants>();
        c.enabled = fog.enabled && fog.present ? 1u : 0u;
        c.density = 1.f / std::max(fog.attenuationDistance, 0.01f);
        c.baseHeight = fog.baseHeight;
        c.falloff = 4.f / std::max(fog.maximumHeight - fog.baseHeight, 0.01f);
        c.albedo = fog.albedo;
        c.anisotropy = std::clamp(fog.anisotropy, -0.95f, 0.95f);
        c.glow = std::clamp(fog.glow, 0.f, 1.f);
        c.maxDistance = std::max(fog.maxDistance, 1.f);
        const FogGrid grid = FogGridOf(fog, global);
        c.cellSize = grid.cellSize;
        c.sliceCount = grid.sliceCount;
        c.raysPerCell = grid.raysPerCell;
        return c;
    }

    shader::FogConstants FogForSpray(const shader::FogConstants& fog, float reach)
    {
        if (fog.enabled != 0 && fog.density > 0.f)
            return fog;   // (the scene's fog)
        if (fog.enabled != 0)
        {
            // (No thickness already, for the particles, made first since P4: reaching the further.)
            shader::FogConstants c = fog;
            c.maxDistance = std::max(c.maxDistance, std::max(reach, 1.f));
            return c;
        }
        shader::FogConstants c = fog;   // (its floor kept: the spray stops at the sea's surface too)
        c.enabled = 1u;
        c.density = 0.f;
        c.baseHeight = 0.f;
        c.falloff = 1.f;
        c.albedo = shader::float3(1.f, 1.f, 1.f);
        c.anisotropy = 0.f;
        c.glow = 0.f;
        c.maxDistance = std::max(reach, 1.f);
        c.cellSize = 8;
        c.sliceCount = 64;
        c.raysPerCell = 1;
        return c;
    }

    shader::FogConstants FogForParticles(const shader::FogConstants& fog, float reach)
    {
        if (fog.enabled != 0 && fog.density > 0.f)
            return fog;   // (the scene's fog)
        if (fog.enabled == 0)
            return FogForSpray(fog, reach);
        shader::FogConstants c = fog;   // (no thickness already, for the spray: reaching the further)
        c.maxDistance = std::max(c.maxDistance, std::max(reach, 1.f));
        return c;
    }

    shader::FogConstants SceneFog(SceneWorld& world, size_t* count, HeightFog::Quality global, HeightFog* chosenOut)
    {
        // The one with the lowest entity ID, so the choice doesn't change from frame to frame.
        flecs::entity_t chosen = 0;
        HeightFog chosenFog;
        size_t on = 0;
        world.World().each([&](flecs::entity entity, const HeightFog& fog) {
            if (!fog.enabled || !fog.present || !world.InCurrentStage(entity) || !SceneWorld::ActiveInHierarchy(entity))
                return;
            ++on;
            if (chosen == 0 || entity.id() < chosen)
            {
                chosen = entity.id();
                chosenFog = fog;
            }
        });
        if (count)
            *count = on;
        if (chosenOut && chosen)
            *chosenOut = chosenFog;
        shader::FogConstants constants = chosen ? FogConstantsFrom(chosenFog, global) : Zeroed<shader::FogConstants>();
        // The fog stops at an Ocean's surface (water W3): under water is water, not air.
        world.World().each([&](flecs::entity entity, const Water& water) {
            if (water.mode != Water::Mode::Ocean || !water.enabled || !water.present || !world.InCurrentStage(entity)
                || !SceneWorld::ActiveInHierarchy(entity))
                return;
            if (const WorldTransform* transform = entity.try_get<WorldTransform>())
            {
                constants.floorHeight = constants.hasFloor ? std::min(constants.floorHeight, transform->value.m_translation.y)
                                                           : transform->value.m_translation.y;
                constants.hasFloor = 1u;
            }
        });
        return constants;
    }
}
