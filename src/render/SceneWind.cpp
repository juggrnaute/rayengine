// RayEngine - the scene's wind.
// Copyright (c) 2026 RayEngine contributors.

#include "render/SceneWind.h"

#include <algorithm>
#include <cmath>

using namespace donut::math;

namespace ray
{
    void SceneWind(SceneWorld& world, shader::EngineBlock& block, size_t* count, float* swayDistance)
    {
        flecs::entity_t chosen = 0;
        size_t on = 0;
        Wind wind;
        world.World().each([&](flecs::entity entity, const Wind& component) {
            if (!component.enabled || !component.present || !world.InCurrentStage(entity) || !SceneWorld::ActiveInHierarchy(entity))
                return;
            ++on;
            if (chosen == 0 || entity.id() < chosen)
            {
                chosen = entity.id();
                wind = component;
            }
        });
        if (count)
            *count = on;
        if (swayDistance)
            *swayDistance = chosen ? std::max(wind.swayDistance, 0.f) : 0.f;
        if (!chosen)
        {
            block.windDirection = float3(0.f);
            block.windStrength = block.gustStrength = block.turbulence = 0.f;
            block.gustSize = 1.f;
            block.gustSpeed = 0.f;
            return;
        }
        const float radians = wind.direction * 3.14159265f / 180.f;
        block.windDirection = float3(std::sin(radians), 0.f, std::cos(radians));
        block.windStrength = std::max(wind.strength, 0.f);
        block.gustStrength = std::max(wind.gustStrength, 0.f);
        block.gustSize = std::max(wind.gustSize, 0.5f);
        block.gustSpeed = std::max(wind.gustSpeed, 0.f);
        block.turbulence = std::clamp(wind.turbulence, 0.f, 1.f);
    }
}
