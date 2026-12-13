// RayEngine - the scene's Point and Spot lights.
// Copyright (c) 2026 RayEngine contributors.

#include "render/SceneLights.h"

#include "render/ColourTemperature.h"

#include "scene/Components.h"

#include <algorithm>
#include <utility>

using namespace donut::math;

namespace ray
{
    SceneLightList SceneLights(SceneWorld& world)
    {
        std::vector<std::pair<uint64_t, shader::TriangleLight>> found;
        auto drawn = [&](flecs::entity entity) { return world.InCurrentStage(entity) && SceneWorld::ActiveInHierarchy(entity); };
        auto placed = [](flecs::entity entity, float3& position, float3& forward) {
            const WorldTransform* transform = entity.try_get<WorldTransform>();
            position = transform ? transform->value.m_translation : float3(0.f);
            forward = transform ? transform->value.transformVector(float3(0.f, 0.f, 1.f)) : float3(0.f, 0.f, 1.f);   // (+Z: decision 0017)
        };
        world.World().each([&](flecs::entity entity, const PointLight& light) {
            if (!light.enabled || !light.present || !drawn(entity))
                return;
            float3 position, forward;
            placed(entity, position, forward);
            const shader::TriangleLight record = shader::MakeSphereLight(position, light.colour * TemperatureColour(light.temperature), light.intensity, light.radius);
            if (record.pad0 == LIGHT_TYPE_SPHERE)
                found.push_back({ entity.id(), record });
        });
        world.World().each([&](flecs::entity entity, const SpotLight& light) {
            if (!light.enabled || !light.present || !drawn(entity))
                return;
            float3 position, forward;
            placed(entity, position, forward);
            const shader::TriangleLight record = shader::MakeSphereLight(position, light.colour * TemperatureColour(light.temperature), light.intensity, light.radius,
                forward, light.spotAngle, light.innerAngle);
            if (record.pad0 == LIGHT_TYPE_SPHERE)
                found.push_back({ entity.id(), record });
        });
        // By entity, so the order (and so the light numbers) doesn't change from frame to frame. (An
        // entity with both a Point and a Spot Light keeps them in that order: stable sort.)
        std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        SceneLightList list;
        for (const auto& [entity, light] : found)
        {
            list.entities.push_back(entity);
            list.lights.push_back(light);
        }
        return list;
    }
}
