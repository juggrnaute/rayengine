// RayEngine - prefabs and a scene in the ECS, and back to files.
//
// Prefabs (step 7: children, nesting, variants; decision 0003):
// - A prefab file is "expanded" into a list of prefab entities: its root, its children, and
//   everything the prefabs it nests bring in (a Wall's torch, and the torch's flame), each with
//   its components fully worked out: the inner prefab's values, then each outer level's changes
//   on top, in the spec's order (the Torch's value, then the Wall's override, ...). Each prefab
//   entity has an address in the prefab ("5e7a91c0/c93d0a5f" is the flame of the Wall's torch).
//   A variant's root is an instance of its base, so it expands the same way.
// - Those become flecs prefab entities, one per address, holding the components (MeshAsset,
//   MaterialSlots, Name) with the Inherit trait: every instance reads them from there, so editing
//   a prefab is a few writes whatever the instance count. Editing an inner prefab (Torch) rebuilds
//   every prefab that nests it (Wall, Torch Blue) the same way.
// - A placed instance (a scene line) is an entity that IsA its prefab's root, with its own
//   Transform and an InstanceInfo. Its "parts" (the wall's torch and flame) are child entities
//   (non-fragmenting Parent) that IsA the matching prefab entities, each with its own Transform.
//   100,000 walls with a torch share a handful of storage tables.
// - What an instance changes is stored once, on its scene line (InstanceDetails): per-field
//   overrides, components it adds, components of its prefab it removes, each by address. An entity
//   that changes anything owns a copy of that component: the prefab's values with the changes on
//   top. When a prefab changes, those copies are rebuilt, so the other fields still follow it.
// - Changes that point at something the prefab no longer has are dropped with a warning (spec
//   cases F and G). Components or fields this engine doesn't know are kept as they are.
// - Scene lines can be parented under another line, or under a part of one ("parent" in the
//   scene file): the scene's own hierarchy, as Unity's. Built-in prefabs (Group) have no file.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "scene/PrefabEditing.h"
#include "scene/SceneFiles.h"
#include "scene/SceneWorld.h"

#include <functional>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ray
{
    class SceneDocument
    {
    public:
        // Nesting deeper than this gives a warning (plan decision 2: no limit, a warning past 8).
        static constexpr size_t kDeepNesting = 8;

        explicit SceneDocument(SceneWorld& world);

        // Prefab edit mode's document: every entity it makes is tagged Stage (shown only in that
        // mode). Set before anything is added.
        void TagAsStage() { m_stage = true; }
        // Removes everything this document made: its instances and its prefab entities (leaving
        // prefab edit mode; the scene's own document is replaced instead).
        void Clear();

        // ---- Prefabs ------------------------------------------------------------------------

        // Creates the prefab, or updates it in place, then every prefab that nests it and every
        // instance of any of them (they follow without being recreated, unless their prefab gained
        // or lost children). `path` is the prefab's Assets-relative path, used for messages and
        // written as prefabPath. The prefab's name (which its instances show) is the file's name,
        // as in Unity.
        flecs::entity SetPrefab(const Guid& guid, const std::string& path, const PrefabFileData& data);
        // Several at once (loading a project): read all first, then built, so a Wall read before
        // its Torch doesn't warn about a missing Torch.
        struct PrefabSource
        {
            Guid guid;
            std::string path;
            PrefabFileData data;
        };
        void SetPrefabs(const std::vector<PrefabSource>& prefabs);
        // A prefab's root prefab entity (what its instances IsA).
        [[nodiscard]] flecs::entity Prefab(const Guid& guid) const;
        // The prefabs the scene names besides those it places (2026-11-05: a game loads only
        // "prefabs in them or referenced in them inside a component"): every prefab a field of the
        // scene's instances or of their prefabs chooses (a Prefab field of the project's components,
        // a Particle Emitter's, a terrain's grass), and in turn what those prefabs name, all the way
        // down. Found by their IDs in the files' fields (any text that is a prefab's ID).
        [[nodiscard]] std::unordered_set<Guid> ReferencedPrefabs() const;
        // A drawn mesh of a prefab: its mesh, its Materials, and where it sits from the prefab's root.
        struct PrefabMeshPart
        {
            Guid mesh;
            std::map<std::string, Guid> slots;
            Transform local;
        };
        // Every drawn mesh in a prefab (nested prefabs too; switched-off entities and meshes without
        // Materials left out), for things the engine places itself (a terrain's grass, decision 0009).
        // Placements compose as position, rotation and scale (shear from a non-uniform parent dropped).
        [[nodiscard]] std::vector<PrefabMeshPart> PrefabMeshParts(const Guid& guid) const;
        // A Collider of a prefab (physics PH3b: a tree type's), where it sits from the prefab's root,
        // and the mesh a Mesh one takes its shape from (its Collision Mesh, else its Static Mesh).
        struct PrefabColliderPart
        {
            Collider collider;
            Guid mesh;
            Transform local;
        };
        // Every Collider in a prefab, as PrefabMeshParts (switched-off entities and removed Colliders
        // left out).
        [[nodiscard]] std::vector<PrefabColliderPart> PrefabColliders(const Guid& guid) const;
        // The name instances of a prefab show: its file's name, or a built-in prefab's name.
        [[nodiscard]] std::string PrefabName(const Guid& guid) const;
        // The prefab nested at `key` in `prefab` as the prefab itself has it (before any instance
        // swaps it); null if that entity isn't a nested prefab.
        [[nodiscard]] Guid NestedPrefabAt(const Guid& prefab, const std::string& key) const;
        // Whether `outer` contains `inner` at any depth (or is it): swapping `inner`'s copy for
        // `outer` inside `outer` would make a prefab contain itself.
        [[nodiscard]] bool PrefabContains(const Guid& outer, const Guid& inner) const;

        // ---- The scene ----------------------------------------------------------------------

        // Replaces the current instances with the scene's. Instances whose prefab isn't known are
        // kept as placeholders (nothing drawn) and saved back unchanged, with a warning.
        void LoadScene(const SceneFileData& data);
        [[nodiscard]] SceneFileData SaveScene() const;

        // Adds one instance at the end of the scene, with a new ID; under `parent` (an address,
        // see Find) if given, its placement then relative to it; named `name` if given.
        flecs::entity AddInstance(const Guid& prefab, const donut::math::float3& position,
            const donut::math::float3& rotationDegrees = { 0.f, 0.f, 0.f }, const donut::math::float3& scale = { 1.f, 1.f, 1.f },
            const std::string& parent = "", const std::string& name = "");

        // A scene line by its ID.
        [[nodiscard]] flecs::entity FindInstance(const std::string& id) const;
        // Anything the editor can select, by address: a scene line ("a91f03c7"), or a part of one
        // ("a91f03c7/5e7a91c0": the torch of that wall; "a91f03c7/5e7a91c0/c93d0a5f": its flame).
        [[nodiscard]] flecs::entity Find(const std::string& address) const;
        [[nodiscard]] std::string AddressOf(flecs::entity entity) const;
        // An object field's value (UI U3b): how `from` (the object the field is on) refers to
        // `target`. Inside the same instance (a prefab's part pointing at another part of it, or at
        // the instance itself): "~/<part key>" (or "~"), so each copy of the prefab points at its own
        // part; else the target's address ("" if it has none: an object made while playing).
        [[nodiscard]] std::string ReferenceTo(flecs::entity from, flecs::entity target) const;
        // The object an object field's value names, seen from `from` (null if it's gone, or "").
        [[nodiscard]] flecs::entity Referenced(flecs::entity from, const std::string& reference) const;
        // The scene line an entity belongs to (itself, for a scene line).
        [[nodiscard]] static flecs::entity OwnerOf(flecs::entity entity);
        [[nodiscard]] static bool IsPart(flecs::entity entity) { return entity.has<PartOf>(); }
        // A part's address inside its scene line's prefab ("" for a scene line).
        [[nodiscard]] static std::string PartKey(flecs::entity entity);
        // The parts directly under an entity (a scene line or a part), in the prefab's order.
        [[nodiscard]] std::vector<flecs::entity> ChildParts(flecs::entity entity) const;
        // The scene lines parented directly under an entity (a line or a part), in file order.
        [[nodiscard]] std::vector<flecs::entity> ChildInstances(flecs::entity entity) const;
        // Every scene line below a line (through its parts too), parents before their children.
        [[nodiscard]] std::vector<flecs::entity> Descendants(flecs::entity line) const;
        // Where a scene line hangs: "" at the top level, else its parent's address.
        [[nodiscard]] std::string ParentAddress(flecs::entity line) const;
        // Puts a scene line under `parent` (an address; "" = the top level). With `keepWorld`, its
        // placement changes so it stays where it is in the world (as Unity's reparenting); without,
        // its placement is kept as it is (now relative to the new parent). Refuses a parent that
        // doesn't exist or is the line itself or below it (`why` says which).
        bool SetParent(flecs::entity line, const std::string& parent, bool keepWorld, std::string* why = nullptr);
        // An entity's transform in the world, worked out from its placement and its parents' (not
        // from WorldTransform, which waits for SceneWorld::UpdateTransforms).
        [[nodiscard]] donut::math::affine3 WorldOf(flecs::entity entity) const;
        [[nodiscard]] donut::math::affine3 ParentWorld(flecs::entity entity) const;

        // Deleting and restoring (the editor's delete, and its undo). A snapshot is everything the
        // scene file holds about one scene line (ID, prefab, parent, name, placement, changes,
        // unknown fields) plus its place in the file, so restoring it brings back exactly what was
        // there, in the same place in the Hierarchy.
        struct Snapshot
        {
            InstanceData data;
            uint32_t order = 0;
        };
        [[nodiscard]] Snapshot TakeSnapshot(flecs::entity instance) const;
        // Removes a scene line, and the scene lines below it (take their snapshots first).
        void RemoveInstance(flecs::entity instance);
        // Fails (returns no entity) if an instance with the snapshot's ID exists already. A parent
        // that no longer exists puts it at the top level, with a warning.
        flecs::entity RestoreInstance(const Snapshot& snapshot);
        // Swapping an instance's prefab (the Inspector's Prefab field): its overrides of the root's
        // components, carried over to the other prefab by component type ("MaterialSlots#c77e" on
        // Rock becomes "MaterialSlots#91aa" on Boulder), since each prefab gives its components
        // IDs of their own. Changes the other prefab has nowhere to put are left out and counted.
        [[nodiscard]] std::map<std::string, Json::Value> CarryOverrides(const Guid& from, const Guid& to,
            const std::map<std::string, Json::Value>& overrides, size_t& dropped) const;
        // A prefab made from a scene line and everything placed inside it (dragging its Hierarchy row
        // into the Explorer, 2026-10-12): a Group becomes an original prefab whose root has the
        // Group's added components; an instance of a prefab becomes a variant of that prefab with the
        // instance's changes. The scene lines inside become its children (nested prefab entities,
        // keeping their IDs, placements, names, active state and changes). An instance of the result
        // placed where the line is looks the same and changes nothing. Fails (with `error`) on a
        // part, or when a prefab involved is missing.
        bool MakePrefabFrom(flecs::entity line, const std::string& name, PrefabFileData& out, std::string& error) const;

        // Prefab edit mode (step 8a): the prefab is shown as one instance (`line`, of the prefab
        // whose file holds `prefab`), edited with the ordinary tools; this folds what the instance
        // changes into the prefab's file. Changes to the prefab's own entities become their values
        // (a component's field, a child's placement, a component added or removed); changes inside a
        // nested prefab become the prefab's overrides on it (as on a scene line); a nested prefab
        // swapped becomes the entity's new prefab (its old overrides go, as spec case G); instances
        // placed inside become the prefab's children (a Group: an ordinary empty child). The root's
        // own placement and name aren't the prefab's (they are each instance's) and are left out.
        bool FoldIntoPrefab(flecs::entity line, const PrefabFileData& prefab, PrefabFileData& out, std::string& error) const;

        // How many changes in `edits` (a scene line's, or a nested prefab entity's in another
        // prefab), made on an instance of `outer`, point at what `deletion` takes from `prefab`
        // wherever `prefab` sits inside `outer` (itself, a variant of it, or nested at any depth).
        // `parents`: addresses scene lines (or a prefab's entities) hang under, relative to that
        // instance, counted too when they point inside something deleted.
        [[nodiscard]] size_t CountDeletedReferences(const Guid& prefab, const PrefabDeletion& deletion, const Guid& outer,
            const InstanceEdits& edits, const std::vector<std::string>& parents = {}) const;
        // For copies (Ctrl+D): an ID no instance has, and the end of the file.
        [[nodiscard]] std::string NewInstanceId() const;
        [[nodiscard]] uint32_t NextOrder() const { return m_nextOrder; }
        // Moves an instance to another place in the file (reordering in the Hierarchy).
        void SetOrder(flecs::entity instance, uint32_t order);

        // A placement as the files hold it: position, rotation as authored (Euler degrees in
        // Unity's order) and scale, relative to the parent.
        struct Placement
        {
            donut::math::float3 position = { 0.f, 0.f, 0.f };
            donut::math::float3 rotationDegrees = { 0.f, 0.f, 0.f };
            donut::math::float3 scale = { 1.f, 1.f, 1.f };
            friend bool operator==(const Placement& a, const Placement& b)
            {
                return all(a.position == b.position) && all(a.rotationDegrees == b.rotationDegrees) && all(a.scale == b.scale);
            }
        };
        // Scene lines and parts alike: a part's placement is its prefab's, unless the instance
        // overrides it (setting it records an override on the scene line).
        [[nodiscard]] Placement GetPlacement(flecs::entity entity) const;
        void SetPlacement(flecs::entity entity, const Placement& placement);
        // Switched on or off (Unity's SetActive): an inactive instance is kept and saved, not drawn,
        // and neither is anything under it. On a part it is an override.
        void SetActive(flecs::entity entity, bool active);
        [[nodiscard]] static bool IsActive(flecs::entity entity) { return !entity.has<Inactive>(); }
        // The name shown: its own, or its prefab's. Setting "" goes back to the prefab's. On a part
        // it is an override.
        [[nodiscard]] static std::string NameOf(flecs::entity entity);
        void SetName(flecs::entity entity, const std::string& name);
        [[nodiscard]] size_t InstanceCount() const { return m_instances.size(); }
        // Every scene line, in the scene file's order.
        [[nodiscard]] std::vector<flecs::entity> InstancesInOrder() const;
        // Changes whenever scene lines or parts come or go, or are reparented, so lists of them
        // know when to rebuild.
        [[nodiscard]] uint64_t StructureVersion() const { return m_structureVersion; }
        // Changes whenever an instance's changes alter what it looks like (meshes, materials), so
        // the viewer knows to work out the render meshes again.
        [[nodiscard]] uint64_t LookVersion() const { return m_lookVersion; }
        // Changes whenever a value component's settings (Height Fog) may have changed, or an
        // instance's components were added, removed or restored, so views of them (the Inspector)
        // know to read them again. (Overrides of them change neither the structure nor the look.)
        [[nodiscard]] uint64_t ValuesVersion() const { return m_valuesVersion; }

        // ---- What an instance changes -------------------------------------------------------

        // Everything a scene line changes in its prefab, as the file holds it (for undo).
        [[nodiscard]] InstanceEdits GetEdits(flecs::entity line) const;
        void SetEdits(flecs::entity line, const InstanceEdits& edits);

        // Overrides one field of a component of a scene line or part. `componentId` is the
        // prefab's ("MaterialSlots#c77e"), or one the instance added (then the added component's
        // value changes). Fails with a reason if there's no such component, it is removed, or the
        // value has the wrong type.
        bool SetOverride(flecs::entity entity, const std::string& componentId, const std::string& field,
            const Json::Value& value, std::string& error);
        // Removes one overridden field: the prefab's value again. (On an added component: clears it.)
        void RevertOverride(flecs::entity entity, const std::string& componentId, const std::string& field);
        // One field's override: its value, or null if the field isn't overridden.
        [[nodiscard]] static Json::Value OverrideOf(flecs::entity entity, const std::string& componentId, const std::string& field);
        // The address an override of this component has on the scene line ("5e7a91c0/MaterialSlots#88c0").
        [[nodiscard]] static std::string ComponentAddress(flecs::entity entity, const std::string& componentId);

        // Add Component on an instance (Static Mesh or Materials, the types that exist): a new
        // component the prefab doesn't have, with a new ID. "" (and `error`) if it can't.
        std::string AddComponent(flecs::entity entity, const std::string& type, std::string& error);
        // Remove Component: an added one goes; a prefab's is marked removed and the overrides on it
        // are erased (spec case F, on one instance). Returns how many overridden fields went.
        size_t RemoveComponent(flecs::entity entity, const std::string& componentId);
        // Restore a removed prefab component (its prefab's values again).
        bool RestoreComponent(flecs::entity entity, const std::string& componentId);
        [[nodiscard]] static bool IsRemoved(flecs::entity entity, const std::string& componentId);
        // The components the instance added on this entity: ID -> fields.
        [[nodiscard]] static std::map<std::string, Json::Value> AddedComponents(flecs::entity entity);
        // Their IDs in the order the Inspector lists them, a prefab's default: Static Mesh, Materials,
        // then the rest by ID (2026-11-18: an Empty listed Collider first, and showed its icon).
        [[nodiscard]] static std::vector<std::string> AddedComponentOrder(const std::map<std::string, Json::Value>& added);

        // Rebuilds what a scene line and its parts own (components, the parts' placements) from the
        // document: after play mode, which changes only the ECS (gameplay G2, play/GameRuntime).
        void ReapplyInstance(flecs::entity line) { ApplyOverrides(line); }
        // Every prefab built again from the files it was given (no disk read) and every scene line's
        // components applied again: after the project's code is rebuilt (gameplay G4), when its
        // components' layouts may have changed and the ECS has dropped their values. What the files
        // and overrides say is kept; components the code no longer has become unknown (kept).
        void RebuildAll();
        // Every component with fields linked to a Theme given its values again: after a Theme changed
        // (ForgetTheme first, so it's read again). Only those with links are touched.
        void ReapplyThemes();

        // Problems found since the last call (each names the prefab or instance). Repeats of the
        // same problem on many instances come as one message with a count.
        std::vector<std::string> TakeWarnings();

    private:
        // Each switched-on entity of a prefab (nested ones too), parents first, with where it sits
        // from the prefab's root (for PrefabMeshParts and PrefabColliders).
        void ForEachPrefabPart(const Guid& guid, const std::function<void(flecs::entity, const Transform&)>& visit) const;
        struct PrefabFile
        {
            std::string path;
            PrefabFileData data;
        };
        struct Node
        {
            std::string key;
            std::string parentKey;
            flecs::entity_t entity = 0;
        };
        // A prefab expanded into prefab entities.
        struct PrefabTree
        {
            std::vector<Node> nodes;                                    // root first, parents before children
            std::unordered_map<std::string, size_t> byKey;
            std::map<std::pair<std::string, std::string>, size_t> byComponent;   // (boundary, component ID) -> node
            std::set<std::string> rootAliases;                          // the root's IDs in the files (a variant chain)
            std::set<Guid> uses;                                        // prefabs it nests, at any depth
        };
        struct Expansion;
        struct BuildResult
        {
            bool structural = false;                                    // entities came, went or moved
            std::vector<flecs::entity_t> movedNodes;                    // placement or active changed
            std::vector<flecs::entity_t> retired;                       // to delete once no part uses them
        };

        // `swaps`: nested prefabs swapped for others, by their key in the expansion ("5e7a91c0" ->
        // Lantern): from a scene line, and from each level's own overrides (outer levels win).
        std::set<std::string> Expand(Expansion& out, const Guid& prefab, const std::string& boundary, const std::string& rootKey,
            const std::string& parentKey, std::vector<Guid>& stack, size_t depth, std::map<std::string, Guid>& swaps) const;
        BuildResult BuildPrefab(const Guid& guid);
        // Expands `guid` (with `swaps`) into `tree`'s prefab entities, reusing them by key.
        BuildResult BuildTree(const Guid& guid, const std::map<std::string, Guid>& swaps, const std::string& swapKey, PrefabTree& tree);
        // The nested prefabs a scene line swaps (an entity override with "prefab"), by address.
        [[nodiscard]] static std::map<std::string, Guid> SwapsOf(const std::map<std::string, Json::Value>& overrides);
        // The prefab entity an instance with these swaps IsA: the prefab's own root without swaps,
        // else the root of a copy of the prefab with them (made once, shared by every instance
        // swapping the same way). None if the prefab is missing.
        flecs::entity RootFor(const Guid& prefab, const std::map<std::string, Guid>& swaps);
        // Makes a scene line inherit from the prefab copy its swaps call for, and its parts follow.
        void RetargetTree(flecs::entity line);
        void UpdatePrefabs(const std::vector<Guid>& changed);
        [[nodiscard]] const PrefabTree* TreeOf(flecs::entity line) const;
        [[nodiscard]] std::unordered_map<std::string, flecs::entity> PartsByKey(flecs::entity line) const;
        // Makes a scene line's parts match its prefab's entities (creating, moving, deleting).
        void SyncParts(flecs::entity line);
        // Creates a scene line from what a scene file holds about it.
        flecs::entity CreateInstanceFrom(const InstanceData& source, uint32_t order, bool attachToParent);
        void AttachToParent(flecs::entity line, const std::string& parent);
        [[nodiscard]] InstanceData DataOf(flecs::entity instance) const;
        // Rebuilds the components a scene line and its parts own from their prefab entities plus
        // the line's changes.
        void ApplyOverrides(flecs::entity line);
        // The key under which `added` holds components for this entity (the root's file ID for
        // the root, else the part's address).
        [[nodiscard]] static std::string AddedKey(flecs::entity entity);
        // Whether an address in "added" names this entity.
        [[nodiscard]] static bool AddedKeyMatches(flecs::entity entity, const std::string& address);
        // Resolves an entity address of `added` or an entity override to a prefab entity's key.
        [[nodiscard]] std::optional<std::string> ResolveEntityKey(const PrefabTree& tree, const std::string& address) const;
        // Scene lines (inside `top`, parents first) as prefab entities: their IDs kept (or new ones
        // where taken), parents translated by `parentOf` (a line's parent address -> the file's), a
        // Group as an ordinary entity with what it added as its own components.
        void LinesToEntities(const std::vector<flecs::entity>& lines, const std::string& topId, const std::string& topEntity,
            std::set<std::string>& taken, std::vector<PrefabEntityData>& out) const;
        // Where `prefab` sits inside an instance of `outer`: "" for itself or a variant of it, the
        // keys of nested entities holding it (or a variant of it).
        [[nodiscard]] std::vector<std::string> PlacesOf(const Guid& outer, const Guid& prefab) const;
        [[nodiscard]] bool IsOrVariantOf(const Guid& guid, const Guid& base) const;
        void Warn(std::string message) { m_warnings.push_back(std::move(message)); }
        void WarnCounted(const std::string& message) { ++m_counted[message]; }

        SceneWorld& m_world;
        std::unordered_map<Guid, PrefabFile> m_files;
        std::unordered_map<Guid, PrefabTree> m_trees;
        // Prefabs as some instances see them, with nested prefabs swapped (key: the prefab's GUID
        // and the swaps). Made on demand; dropped when a scene loads.
        struct SwapTree
        {
            Guid prefab;
            std::map<std::string, Guid> swaps;
            PrefabTree tree;
        };
        std::unordered_map<std::string, SwapTree> m_swapTrees;
        std::unordered_map<Guid, flecs::entity_t> m_prefabs;
        std::unordered_map<std::string, flecs::entity_t> m_instances;
        uint32_t m_nextOrder = 0;
        bool m_stage = false;
        uint64_t m_structureVersion = 1;
        uint64_t m_lookVersion = 1;
        uint64_t m_valuesVersion = 1;
        std::vector<std::string> m_warnings;
        std::map<std::string, size_t> m_counted;
    };
}
