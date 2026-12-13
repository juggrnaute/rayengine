// RayEngine - the scene: a flecs world holding every entity, plus the bookkeeping that keeps
// derived data (world transforms) up to date when something changes.
//
// Hierarchy uses flecs's non-fragmenting Parent storage: children of different parents share
// storage tables, so 100,000 walls each with a torch don't create 100,000 tables
// (see "Risk: archetype fragmentation" in docs/spec/01-data-model-and-prefabs.md).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "scene/Components.h"

#include "scene/Flecs.h"
#include <cstdint>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ray
{
    class SceneWorld
    {
    public:
        SceneWorld();

        flecs::world& World() { return m_world; }
        const flecs::world& World() const { return m_world; }

        // Creates an entity with a name and a transform, optionally under a parent.
        flecs::entity CreateEntity(const std::string& name, const Transform& transform, flecs::entity parent = {});

        // Places an instance of a prefab (a flecs prefab entity, or none for a placeholder whose
        // prefab is missing). It inherits the prefab's components (see SceneDocument).
        flecs::entity CreateInstance(flecs::entity prefab, const Transform& transform);

        // One of an instance's parts (the torch of a placed wall): under `parent` (the instance or
        // another part), inheriting from the prefab entity `node`, added at the end of the owner's
        // Parts list. Linked by PartOf, not flecs's Parent (see PartOf), so it costs no more than a
        // plain instance and 100,000 walls with a torch share a few storage tables.
        flecs::entity CreatePart(flecs::entity node, flecs::entity parent, flecs::entity_t owner, const Transform& transform);
        // Moves a part under another entity of the same instance (a restructured prefab, spec case E).
        void SetPartParent(flecs::entity part, flecs::entity parent);
        // Puts an instance's parts in this order (parents before children); parts not listed are
        // forgotten (destroy them first).
        static void SetPartOrder(flecs::entity owner, std::vector<flecs::entity_t> parts);

        // What an entity hangs under: a part's parent (PartOf), else its flecs Parent; none at the
        // top level.
        [[nodiscard]] static flecs::entity ParentOf(flecs::entity entity);
        // Everything directly under an entity: its parts first (for an instance or a part), then the
        // entities parented under it with flecs's Parent (scene-level children).
        template <typename F>
        static void ForEachChild(flecs::entity entity, F&& f)
        {
            const flecs::entity owner = OwnerEntity(entity);
            if (const Parts* parts = owner ? owner.try_get<Parts>() : nullptr)
            {
                const std::vector<flecs::entity_t> list = parts->list;   // f may change the world
                for (flecs::entity_t id : list)
                {
                    const flecs::entity part(entity.world(), id);
                    if (part.is_alive() && part.get<PartOf>().parent == entity.id())
                        f(part);
                }
            }
            if (entity.has<SceneParent>())
                entity.children([&](flecs::entity child) { f(child); });
        }
        // The instance an entity belongs to: itself, or a part's owner.
        [[nodiscard]] static flecs::entity OwnerEntity(flecs::entity entity)
        {
            if (const PartOf* part = entity.try_get<PartOf>())
                return flecs::entity(entity.world(), part->owner);
            return entity;
        }

        // Moves an entity under another one (or to the top level, with no parent). Its Transform
        // stays as it is, so it is now relative to the new parent; callers that want it to keep
        // its place in the world set the Transform too.
        void SetParent(flecs::entity entity, flecs::entity parent);

        // Removes an entity and everything under it: its parts, the entities parented under it, and
        // theirs.
        void DestroyEntity(flecs::entity entity);

        // Changes an entity's local transform; its world transform (and its children's) is
        // recomputed by the next UpdateTransforms.
        // `teleport`: a jump, not motion (no motion vectors, so the denoisers keep their history).
        void SetTransform(flecs::entity entity, const Transform& transform, bool teleport = false);
        // An entity's Transform was changed in place (a game's system wrote it, gameplay G2): its
        // world transform (and its children's) is recomputed by the next UpdateTransforms.
        void MarkMoved(flecs::entity entity)
        {
            m_dirty.push_back(entity.id());
            ++m_renderVersion;
        }

        // Animation A4: puts a socket on its bone (BoneAttachment: from its parent's space to the bone's),
        // or takes it off (null); its world transform (and its children's) follows at the next
        // UpdateTransforms. Nothing happens if it's already there.
        void SetAttachment(flecs::entity entity, const donut::math::affine3* boneToParent);

        // Gives an entity a mesh to draw (or replaces it). Use this rather than setting StaticMesh
        // directly, so the renderer notices.
        void SetMesh(flecs::entity entity, uint32_t mesh);

        // Removes every entity and prefab (used when the whole scene is rebuilt, e.g. after a re-import).
        void Clear();

        // Prefab edit mode: only entities tagged Stage are drawn (the GPU instance list skips the
        // rest), so the open scene stays loaded but out of sight.
        void SetStageMode(bool on)
        {
            if (m_stageMode != on)
            {
                m_stageMode = on;
                MarkRenderDirty();
            }
        }
        [[nodiscard]] bool StageMode() const { return m_stageMode; }
        // Whether the GPU draws this entity in the current mode (stage or scene).
        [[nodiscard]] bool InCurrentStage(flecs::entity entity) const { return entity.has<Stage>() == m_stageMode; }
        // Calls fn(entity, worldTransform) for every entity tagged Stage. Stage is a tag (no data),
        // so it goes in the query as a filter: asking flecs for a tag's value reads a bad pointer.
        template <typename Fn> void ForEachStaged(Fn&& fn)
        {
            m_world.query_builder<const WorldTransform>().with<Stage>().build().each(
                [&](flecs::entity entity, const WorldTransform& world) { fn(entity, world); });
        }

        // Switched on, and so is everything above it (a switched-off Group hides what's in it, as
        // in Unity). Top-level entities cost one check.
        [[nodiscard]] static bool ActiveInHierarchy(flecs::entity entity);

        // Recomputes world transforms for everything changed since the last call. Static
        // objects are resolved once and then cost nothing.
        void UpdateTransforms();

        // Bumped whenever something the renderer draws changes (transforms, meshes, entities),
        // so the GPU scene knows when to update.
        [[nodiscard]] uint64_t RenderVersion() const { return m_renderVersion; }
        // Bumped when what is drawn changes, not just where: entities added or removed, meshes
        // changed. The GPU scene then rebuilds its instance list; for moves alone it updates only
        // the instances that moved (TakeMoved).
        [[nodiscard]] uint64_t StructureVersion() const { return m_structureVersion; }
        // Something drawn was added, removed or given another mesh.
        void MarkRenderDirty()
        {
            ++m_renderVersion;
            ++m_structureVersion;
        }

        // The entities whose world transform UpdateTransforms recomputed since the last call (a
        // moved entity and everything under it), for the GPU scene to update. May hold entities
        // that draw nothing, or that were removed since.
        std::vector<flecs::entity_t> TakeMoved() { return std::exchange(m_moved, {}); }

        // Diagnostics, shown in the window title and the stats panel.
        [[nodiscard]] uint32_t EntityCount() const;     // entities with a Transform
        [[nodiscard]] uint32_t TableCount() const;      // storage tables (archetypes) holding scene
                                                        // entities and prefabs, not flecs's own

        // One storage table: its components (flecs's notation), how many entities it holds, and
        // the size of one entity's components in it (not counting what they point to, such as
        // long strings, nor flecs's own bookkeeping).
        struct TableInfo
        {
            std::string type;
            uint32_t entities = 0;
            uint32_t bytesPerEntity = 0;
        };
        // The tables holding scene entities and prefabs, fullest first.
        [[nodiscard]] std::vector<TableInfo> Tables() const;

    private:
        void Resolve(flecs::entity entity, const donut::math::affine3& parentWorld);

        flecs::world m_world;
        std::vector<flecs::entity_t> m_dirty;   // changed since the last UpdateTransforms (may repeat)
        std::vector<flecs::entity_t> m_moved;
        bool m_stageMode = false;
        uint64_t m_renderVersion = 1;
        uint64_t m_structureVersion = 1;
    };
}
