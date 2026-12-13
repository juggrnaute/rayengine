// RayEngine - the scene's decals as the renderer takes them (SceneDecals.h).

#include "render/SceneDecals.h"

#include "scene/Components.h"

#include <algorithm>
#include <cstring>

using namespace donut::math;

namespace ray
{
    std::vector<DecalSeen> SceneDecals(SceneWorld& world)
    {
        std::vector<DecalSeen> found;
        world.World().each([&](flecs::entity entity, const Decal& decal) {
            if (!decal.present || decal.material.IsNull() || !(decal.opacity > 0.f) || !world.InCurrentStage(entity)
                || !SceneWorld::ActiveInHierarchy(entity))
                return;
            const WorldTransform* transform = entity.try_get<WorldTransform>();
            if (!transform)
                return;
            DecalSeen seen;
            seen.entity = entity.id();
            seen.boxToWorld = scaling(decal.size) * transform->value;
            seen.material = decal.material;
            const DecalFade* fade = entity.try_get<DecalFade>();   // (one a game placed, fading out)
            seen.opacity = decal.opacity * (fade ? std::clamp(fade->share, 0.f, 1.f) : 1.f);
            if (!(seen.opacity > 0.f))
                return;
            seen.angleFade = decal.angleFade;
            seen.priority = decal.priority;
            found.push_back(seen);
        });
        return found;
    }

    uint64_t DecalsStamp(const std::vector<DecalSeen>& decals)
    {
        // FNV-1a over what the grid and the records are made from.
        uint64_t hash = 1469598103934665603ull;
        auto add = [&](const void* data, size_t size) {
            const unsigned char* bytes = static_cast<const unsigned char*>(data);
            for (size_t i = 0; i < size; ++i)
                hash = (hash ^ bytes[i]) * 1099511628211ull;
        };
        const uint64_t count = decals.size();
        add(&count, sizeof(count));
        for (const DecalSeen& decal : decals)
        {
            add(&decal.entity, sizeof(decal.entity));
            add(&decal.boxToWorld.m_linear, sizeof(decal.boxToWorld.m_linear));
            add(&decal.boxToWorld.m_translation, sizeof(decal.boxToWorld.m_translation));
            const std::string material = decal.material.ToString();
            add(material.data(), material.size());
            add(&decal.opacity, sizeof(decal.opacity));
            add(&decal.angleFade, sizeof(decal.angleFade));
            add(&decal.priority, sizeof(decal.priority));
        }
        return hash;
    }
}
