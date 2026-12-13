// RayEngine - prefab and scene files as plain data, and their exact text format
// (docs/decisions/0003-scene-and-prefab-files.md):
// - prefab files: one block per entity, one line per component, keyed by stable component IDs;
// - scene files: one line per instance, values at their default left out, overrides per field.
// Both start with "type" and "version". Anything not understood is kept and written back.
// No ECS or GPU types here; SceneDocument turns this data into entities.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "project/Guid.h"

#include <donut/core/math/math.h>
#include <json/json.h>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace ray
{
    inline constexpr const char* kPrefabExtension = ".prefab";
    inline constexpr const char* kSceneExtension = ".scene";
    // Files using anything from step 7 (children, nesting, variants, added or removed components,
    // parents, built-in prefabs) are written as version 2; files that don't stay version 1, byte
    // for byte as before, so an engine from before step 7 still reads them (decision 0003).
    inline constexpr int kPrefabVersion = 2;
    inline constexpr int kSceneVersion = 2;

    // ---- Addresses (decision 0003, "an address") ------------------------------------------------
    // Stable IDs joined with '/': every part but the last is a nested prefab instance to step
    // into; the last names a component ("Type#tag") or an entity (8 hex characters) inside the
    // innermost prefab file. "" is the instance's (or prefab's) root.
    std::string JoinAddress(const std::string& a, const std::string& b);
    // The part after the last '/', and everything before it ("" when there is no '/').
    std::string AddressLast(const std::string& address);
    std::string AddressHead(const std::string& address);
    // A component's ID has a '#'; an entity's doesn't.
    inline bool IsComponentAddress(const std::string& address) { return AddressLast(address).find('#') != std::string::npos; }

    // ---- Built-in prefabs ("prefab" : "builtin:Group") ---------------------------------------
    // Defined in the engine's code, not in Assets/, so they have no file and no GUID of their own.
    // Inside the engine each gets a fixed GUID made from its name (never written to files), so the
    // rest of the engine handles them like any prefab.
    inline constexpr const char* kBuiltinPrefix = "builtin:";
    inline constexpr const char* kGroupPrefab = "Group";
    // What the editor calls it (2026-10-18: "Rename Group to just Empty", Unity's Create
    // Empty). Files keep "builtin:Group", so scenes made before read the same.
    inline constexpr const char* kGroupDisplayName = "Empty";
    // A built-in prefab's name as the editor shows it (Group as Empty; others as they are).
    inline std::string BuiltinDisplayName(const std::string& name) { return name == kGroupPrefab ? kGroupDisplayName : name; }
    Guid BuiltinPrefabGuid(const std::string& name);
    // The name, if `guid` is a built-in prefab's ("" otherwise).
    std::string BuiltinPrefabName(const Guid& guid);
    // A "prefab" field's text: the GUID, or "builtin:<name>".
    std::string PrefabReference(const Guid& guid);
    // Reads a "prefab" field: a GUID, or "builtin:<name>". Fails on anything else.
    std::optional<Guid> ParsePrefabReference(const std::string& text);

    struct ComponentData
    {
        std::string id;     // "Type#tag", stable for the component's lifetime
        Json::Value fields = Json::Value(Json::objectValue);

        [[nodiscard]] std::string Type() const;   // the part before '#'
    };

    // What one level changes in a prefab instance it holds (a scene line, a nested prefab entity
    // in a prefab file, or a variant's root): per-field overrides, components it adds, and
    // components of the prefab it removes. Addresses are relative to that instance.
    struct InstanceEdits
    {
        std::map<std::string, Json::Value> overrides;   // address -> { field : value }
        std::map<std::string, Json::Value> added;       // entity address -> { "Type#tag" : { fields } }
        std::vector<std::string> removed;               // component addresses, sorted

        [[nodiscard]] bool Empty() const { return overrides.empty() && added.empty() && removed.empty(); }
        friend bool operator==(const InstanceEdits&, const InstanceEdits&) = default;
    };

    struct PrefabEntityData
    {
        std::string id;     // 8 hex characters, stable
        std::string name;   // for a nested prefab instance: "" = the nested prefab's name
        std::string parent; // an address in this file ("<entity id>[/...]"); "" for the root
        // A nested prefab instance (or, on the root, the base of a variant): its prefab, and what
        // this file changes in it. Null `prefab`: an ordinary entity with its own components.
        Guid prefab;
        std::string prefabPath;     // reading aid only, like a scene line's
        InstanceEdits edits;
        // Placement relative to the parent (not on the root), as on a scene line.
        donut::math::float3 position = { 0.f, 0.f, 0.f };
        donut::math::float3 rotation = { 0.f, 0.f, 0.f };   // degrees, Unity's order (Z, X, Y)
        donut::math::float3 scale = { 1.f, 1.f, 1.f };
        bool active = true;
        std::vector<ComponentData> components;
        Json::Value extra = Json::Value(Json::objectValue);

        [[nodiscard]] bool IsNested() const { return !prefab.IsNull(); }
    };

    struct PrefabFileData
    {
        std::vector<PrefabEntityData> entities;   // the first one without a parent is the root
        Json::Value extra = Json::Value(Json::objectValue);

        [[nodiscard]] const PrefabEntityData* Root() const;
    };

    struct InstanceData
    {
        std::string id;
        Guid prefab;                // a built-in prefab's is BuiltinPrefabGuid(name)
        std::string prefabPath;     // reading aid only; rewritten on save, ignored on load
        std::string parent;         // "" = top level; else "<instance id>[/<entity address>]"
        std::string name;           // "" = the prefab's name
        bool active = true;         // false: switched off (Unity's SetActive): kept, not drawn
        donut::math::float3 position = { 0.f, 0.f, 0.f };   // relative to the parent
        donut::math::float3 rotation = { 0.f, 0.f, 0.f };   // degrees, Unity's order (Z, X, Y)
        donut::math::float3 scale = { 1.f, 1.f, 1.f };
        std::map<std::string, Json::Value> overrides;      // address -> { field : value }
        std::map<std::string, Json::Value> added;          // entity address -> { "Type#tag" : { fields } }
        std::vector<std::string> removed;                   // component addresses
        Json::Value extra = Json::Value(Json::objectValue);
    };

    struct SceneFileData
    {
        std::vector<InstanceData> instances;
        Json::Value extra = Json::Value(Json::objectValue);
    };

    // Component order (2026-10-12: reordering components in prefab edit mode). An entity's
    // components are kept in the order the Inspector shows them. By default: Static Mesh, then
    // Materials, then others by ID. A file lists component lines sorted by ID (stable diffs) and,
    // only when the order differs from the default, "componentOrder" : [ ids ].
    std::vector<std::string> DefaultComponentOrder(const std::vector<ComponentData>& components);
    // Puts `components` in `order` (IDs not listed go after, in the default order).
    void OrderComponents(std::vector<ComponentData>& components, const std::vector<std::string>& order);

    // Parse failures say what and where (which instance or entity, which field).
    bool ParsePrefabFile(const std::string& text, PrefabFileData& prefab, std::string& error);
    bool ParseSceneFile(const std::string& text, SceneFileData& scene, std::string& error);
    std::string FormatPrefabFile(const PrefabFileData& prefab);
    std::string FormatSceneFile(const SceneFileData& scene);

    // New random IDs: "e1f04c2a" for entities and instances, "StaticMesh#5b1d" for components.
    std::string NewEntityId();
    std::string NewComponentId(const std::string& type);

    // One-line JSON in the files' style ({ "a" : 1, "b" : [ 1, 2 ] }), numbers with up to 6
    // significant digits. Exposed for tests.
    std::string FormatJsonLine(const Json::Value& value);
}
