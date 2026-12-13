// RayEngine - edits of a prefab file's own structure, for prefab edit mode (Milestone 1, step 8a):
// deleting, moving and duplicating the prefab's own entities, and reordering an entity's
// components. Plain data in, plain data out (no ECS); SceneDocument::FoldIntoPrefab handles the
// edits made by working on an instance of the prefab.
//
// "The prefab's own entities" are the entries of its file: the root, ordinary children, and nested
// prefab instances (a Wall's Torch). What a nested prefab brings (the Torch's Flame) isn't the
// Wall's to delete or move; it is changed through overrides, as on any instance.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "scene/SceneFiles.h"

#include <set>
#include <string>

namespace ray
{
    // What an edit of a prefab takes away, for counting the overrides that pointed at it across the
    // project (spec 01: "removes 37 overrides in 12 scenes and prefabs").
    struct PrefabDeletion
    {
        std::set<std::string> components;   // IDs of the prefab's own components removed
        std::set<std::string> entities;     // IDs of the prefab's own entities removed
        std::set<std::string> swapped;      // nested prefab entities now holding another prefab: what pointed inside them goes (case G)

        [[nodiscard]] bool Empty() const { return components.empty() && entities.empty() && swapped.empty(); }
    };

    // What `after` lacks that `before` had.
    PrefabDeletion DiffPrefabs(const PrefabFileData& before, const PrefabFileData& after);

    // The index of the entity with this ID (-1 if none); the root's index for "".
    int FindPrefabEntity(const PrefabFileData& prefab, const std::string& id);

    // Deletes one of the prefab's own entities and everything parented under it. Not the root.
    bool DeletePrefabEntity(PrefabFileData& prefab, const std::string& id, std::string& error);

    // Moves one of the prefab's own entities under `parent` (an address in the file: an entity ID,
    // or a nested prefab's part, "5e7a91c0/c93d0a5f"; "" = the root), with this placement (relative
    // to the new parent). Refuses the root, and a parent that is the entity itself or under it.
    bool ReparentPrefabEntity(PrefabFileData& prefab, const std::string& id, const std::string& parent,
        const donut::math::float3& position, const donut::math::float3& rotation, const donut::math::float3& scale, std::string& error);

    // Copies one of the prefab's own entities with everything under it, beside it: new entity IDs,
    // new component IDs. Returns the copy's ID ("" and `error` if it can't: the root).
    std::string DuplicatePrefabEntity(PrefabFileData& prefab, const std::string& id, std::string& error);

    // Puts an ordinary entity's components in this order (their IDs).
    bool OrderPrefabComponents(PrefabFileData& prefab, const std::string& id, const std::vector<std::string>& order, std::string& error);
}
