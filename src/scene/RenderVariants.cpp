// RayEngine - render variants of prefab meshes.
// Copyright (c) 2026 RayEngine contributors.

#include "scene/RenderVariants.h"

#include <functional>

namespace ray
{
    void RenderVariants::Collect(SceneWorld& sceneWorld, const HeldPose& heldPose)
    {
        m_variants.clear();
        m_assignments.clear();
        std::map<RenderVariant, uint32_t> indices;
        flecs::world& world = sceneWorld.World();

        auto add = [&](flecs::entity entity, const MeshAsset& mesh, const MaterialSlots* slots) {
            // Nothing to draw: no mesh (removed, or added but not set yet), or no Materials
            // component (a Static Mesh alone is an invisible mesh, 2026-10-12). Given "no
            // render mesh" rather than skipped, so neither a prefab nor an instance keeps an old one.
            if (mesh.mesh.IsNull() || !slots || !slots->present)
            {
                m_assignments.push_back({ entity.id(), UINT32_MAX });
                return;
            }
            RenderVariant variant{ mesh.mesh, slots ? slots->slots : std::map<std::string, Guid>(), mesh.animated,
                !mesh.animated && heldPose ? heldPose(entity) : std::string() };
            auto [it, inserted] = indices.try_emplace(variant, uint32_t(m_variants.size()));
            if (inserted)
                m_variants.push_back(variant);
            m_assignments.push_back({ entity.id(), it->second });
        };

        // Prefabs: their own components (queries skip prefabs unless asked). Those nothing uses get
        // "no render mesh" (not an old one an instance placed later would inherit before the viewer
        // collects again).
        m_skippedPrefabs.clear();
        const std::unordered_set<flecs::entity_t> used = UsedPrefabs(sceneWorld, m_referenced);
        world.query_builder<const PrefabInfo>().with(flecs::Prefab).build().each([&](flecs::entity prefab, const PrefabInfo&) {
            const MeshAsset* mesh = prefab.try_get<MeshAsset>();
            if (!mesh)
                return;
            if (!used.count(prefab.id()))
            {
                m_assignments.push_back({ prefab.id(), UINT32_MAX });
                m_skippedPrefabs.insert(prefab.id());
                return;
            }
            add(prefab, *mesh, prefab.try_get<MaterialSlots>());
        });

        // Instances and their parts (a wall's torch) that own a mesh or materials of their own
        // (overrides, added or removed components). The rest inherit.
        std::unordered_map<flecs::entity_t, std::string> prefabPoses;   // (each prefab entity's held pose)
        for (const auto& [entity, variant] : m_assignments)
            if (variant < m_variants.size() && !m_variants[variant].animated)
                prefabPoses[entity] = m_variants[variant].pose;
        auto own = [&](flecs::entity entity) {
            const MeshAsset* mesh = entity.try_get<MeshAsset>();   // own or inherited
            if (!entity.owns<MeshAsset>() && !entity.owns<MaterialSlots>())
            {
                // (A still skinned mesh held in another pose than its prefab's: an Animator above
                // the instance, or one of its own with another Moment.)
                if (!mesh || mesh->animated || !heldPose)
                    return;
                const flecs::entity prefab = entity.target(flecs::IsA);
                const auto inherited = prefab ? prefabPoses.find(prefab.id()) : prefabPoses.end();
                if (inherited != prefabPoses.end() && inherited->second == heldPose(entity))
                    return;
            }
            if (mesh)
                add(entity, *mesh, entity.try_get<MaterialSlots>());
        };
        world.each([&](flecs::entity instance, const InstanceInfo&) { own(instance); });
        world.each([&](flecs::entity part, const PartOf&) { own(part); });
        m_byEntity.clear();
        for (const auto& [entity, variant] : m_assignments)
            m_byEntity[entity] = variant;
    }

    std::unordered_set<flecs::entity_t> RenderVariants::UsedPrefabs(SceneWorld& sceneWorld, const std::vector<flecs::entity_t>& referenced)
    {
        std::unordered_set<flecs::entity_t> used;
        flecs::world& world = sceneWorld.World();
        auto upChain = [&](flecs::entity prefab) {
            for (flecs::entity at = prefab; at && used.insert(at.id()).second;)
                at = at.target(flecs::IsA);
        };
        // A named prefab: its root and every prefab entity under it (its parts, nested prefabs').
        std::unordered_set<flecs::entity_t> visited;
        std::function<void(flecs::entity)> whole = [&](flecs::entity prefab) {
            if (!prefab.is_alive() || !visited.insert(prefab.id()).second)
                return;
            upChain(prefab);
            prefab.children([&](flecs::entity child) { whole(child); });
        };
        for (flecs::entity_t root : referenced)
            whole(flecs::entity(world, root));
        // Every entity that is an instance of something (prefab entities themselves aren't matched:
        // queries skip them), and up each prefab's own chain (a prefab variant of another).
        world.query_builder<>().with(flecs::IsA, flecs::Wildcard).build().each([&](flecs::entity entity) {
            entity.each(flecs::IsA, [&](flecs::entity prefab) { upChain(prefab); });
        });
        return used;
    }

    std::vector<flecs::entity_t> RenderVariants::Uncovered(const std::unordered_set<flecs::entity_t>& used) const
    {
        std::vector<flecs::entity_t> missing;
        for (flecs::entity_t prefab : used)
            if (m_skippedPrefabs.count(prefab))
                missing.push_back(prefab);
        return missing;
    }

    uint32_t RenderVariants::VariantOf(flecs::entity entity) const
    {
        if (const auto own = m_byEntity.find(entity.id()); own != m_byEntity.end())
            return own->second;
        if (const flecs::entity prefab = entity.target(flecs::IsA))
            if (const auto inherited = m_byEntity.find(prefab.id()); inherited != m_byEntity.end())
                return inherited->second;
        return UINT32_MAX;
    }

    std::vector<uint32_t> RenderVariants::CountDrawn(SceneWorld& sceneWorld) const
    {
        std::vector<uint32_t> counts(m_variants.size(), 0);
        auto count = [&](flecs::entity entity) {
            if (!SceneWorld::ActiveInHierarchy(entity))
                return;   // (switched off: not drawn)
            const uint32_t variant = VariantOf(entity);
            if (variant < counts.size())
                ++counts[variant];
        };
        sceneWorld.World().each([&](flecs::entity instance, const InstanceInfo&) { count(instance); });
        sceneWorld.World().each([&](flecs::entity part, const PartOf&) { count(part); });
        return counts;
    }

    void RenderVariants::Apply(SceneWorld& sceneWorld, const std::vector<uint32_t>& meshIndex) const
    {
        flecs::world& world = sceneWorld.World();
        // Instances that no longer override anything go back to inheriting the prefab's mesh.
        // (Collected first: changing an entity's components while iterating a query isn't safe.)
        std::vector<flecs::entity> stale;
        auto check = [&](flecs::entity entity) {
            if (entity.owns<StaticMesh>() && !entity.owns<MeshAsset>() && !entity.owns<MaterialSlots>())
                stale.push_back(entity);
        };
        world.each([&](flecs::entity instance, const InstanceInfo&) { check(instance); });
        world.each([&](flecs::entity part, const PartOf&) { check(part); });
        for (flecs::entity entity : stale)
            entity.remove<StaticMesh>();
        for (const auto& [entityId, variant] : m_assignments)
            flecs::entity(world, entityId).set<StaticMesh>({ variant < meshIndex.size() ? meshIndex[variant] : UINT32_MAX });
        // (An instance held in a pose of its own is listed without owning MeshAsset or MaterialSlots:
        // the stale check above took its StaticMesh off, and this gives it back.)
        sceneWorld.MarkRenderDirty();
    }
}
