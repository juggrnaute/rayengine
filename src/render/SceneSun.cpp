// RayEngine - the scene's sun.
// Copyright (c) 2026 RayEngine contributors.

#include "render/SceneSun.h"

#include "render/ColourTemperature.h"
#include "render/Zeroed.h"

#include "scene/Components.h"

using namespace donut::math;

namespace ray
{
    shader::SunConstants SceneSun(SceneWorld& world, size_t* count)
    {
        // The one with the lowest entity ID, so the choice doesn't change from frame to frame.
        flecs::entity_t chosen = 0;
        shader::SunConstants sun = Zeroed<shader::SunConstants>();
        size_t on = 0;
        world.World().each([&](flecs::entity entity, const DirectionalLight& light) {
            if (!light.enabled || !light.present || !world.InCurrentStage(entity) || !SceneWorld::ActiveInHierarchy(entity))
                return;
            ++on;
            if (chosen != 0 && entity.id() > chosen)
                return;
            chosen = entity.id();
            // It shines along its forward (+Z: decision 0017), so the sun is towards -Z.
            const WorldTransform* transform = entity.try_get<WorldTransform>();
            const float3 towardsSun = transform ? transform->value.transformVector(float3(0.f, 0.f, -1.f)) : float3(0.f, 0.f, -1.f);
            sun = shader::MakeSunConstants(towardsSun, light.colour * TemperatureColour(light.temperature), light.intensity, light.angularDiameter,
                light.shadowAngle > 0.f ? light.shadowAngle : -1.f);
        });
        if (count)
            *count = on;
        return sun;
    }
}
