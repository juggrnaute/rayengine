// RayEngine - which render meshes the prefabs and instances need. A render mesh is a mesh asset
// with a particular set of materials ("variant"): every rock sharing the prefab's materials draws
// the same one; a rock with a material override needs another. Variants scale with distinct
// combinations, not with instance count.
//
// Collect() lists the variants; the renderer uploads them; Apply() writes each entity's StaticMesh
// (the render mesh index). Prefabs get it once and their instances inherit it; only instances
// that override the mesh or its materials get their own. Only prefabs the scene uses are collected
// (SetAllPrefabs): the rest would hold meshes and textures on the graphics card for nothing.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "scene/SceneWorld.h"

#include <functional>
#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ray
{
    struct RenderVariant
    {
        Guid mesh;
        std::map<std::string, Guid> slots;   // material slots set on the prefab or instance
        // Animation A3: a skinned mesh's Animated (on: moved by its Animator, a copy per placement), and
        // for one that isn't, the pose it's bent into (HeldPose's key; "": its rest pose).
        bool animated = true;
        std::string pose;

        friend bool operator==(const RenderVariant&, const RenderVariant&) = default;
        friend auto operator<=>(const RenderVariant&, const RenderVariant&) = default;
    };

    class RenderVariants
    {
    public:
        // Finds every distinct variant used by a prefab or by an instance that overrides its
        // mesh or materials. Entities without a mesh asset are skipped.
        // `heldPose` (animation A3) gives a Static Mesh that isn't Animated the pose it's bent into (a
        // key, "" for its rest pose): entities whose pose differs from their prefab's get a variant of
        // their own. Without it, every pose is the rest pose.
        using HeldPose = std::function<std::string(flecs::entity entity)>;
        void Collect(SceneWorld& world, const HeldPose& heldPose = {});
        // Only prefabs the scene uses get a render mesh (2026-11-04/05: memory follows the
        // scene, in the editor and in a built game alike): a prefab nothing places or names costs
        // nothing, and the viewer collects again when one comes into use (Covers).
        // Prefabs the scene names without placing them (SceneDocument::ReferencedPrefabs, as root
        // prefab entities): counted as used, so a game's code spawning one doesn't wait for it.
        void SetReferencedPrefabs(std::vector<flecs::entity_t> roots) { m_referenced = std::move(roots); }
        // The prefab entities the world's entities are instances of, and those they in turn are
        // variants of (an instance draws its prefab's mesh, or the one its prefab inherits); with
        // `referenced`'s whole prefabs (each root and every prefab entity under it).
        [[nodiscard]] static std::unordered_set<flecs::entity_t> UsedPrefabs(SceneWorld& world,
            const std::vector<flecs::entity_t>& referenced = {});
        // Whether the last Collect gave a render mesh to every prefab in `used` that has a mesh.
        [[nodiscard]] bool Covers(const std::unordered_set<flecs::entity_t>& used) const { return Uncovered(used).empty(); }
        // Those it didn't (prefab entities).
        [[nodiscard]] std::vector<flecs::entity_t> Uncovered(const std::unordered_set<flecs::entity_t>& used) const;
        [[nodiscard]] const std::vector<RenderVariant>& List() const { return m_variants; }

        // Gives each collected entity its render mesh: meshIndex[i] is the MeshTable index of
        // List()[i] (UINT32_MAX if it couldn't be loaded: nothing is drawn).
        void Apply(SceneWorld& world, const std::vector<uint32_t>& meshIndex) const;

        // The variant an entity draws (its own, or the prefab entity's it inherits from), or
        // UINT32_MAX (nothing). Valid after Collect.
        [[nodiscard]] uint32_t VariantOf(flecs::entity entity) const;

        // How many active instances and parts draw each variant (List()'s order), for Deform D5's Per
        // Instance copies. Valid after Collect.
        [[nodiscard]] std::vector<uint32_t> CountDrawn(SceneWorld& world) const;

    private:
        std::vector<RenderVariant> m_variants;
        std::vector<std::pair<flecs::entity_t, uint32_t>> m_assignments;   // entity -> variant
        std::unordered_map<flecs::entity_t, uint32_t> m_byEntity;            // the same, to look up
        std::unordered_set<flecs::entity_t> m_skippedPrefabs;                // prefabs with a mesh nothing used (no render mesh)
        std::vector<flecs::entity_t> m_referenced;
    };
}
