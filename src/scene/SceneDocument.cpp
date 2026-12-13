// RayEngine - prefabs and scenes in the ECS.
// Copyright (c) 2026 RayEngine contributors.

#include "scene/SceneDocument.h"

#include "project/AssetMeta.h"
#include "scene/Theme.h"
#include "scene/ValueComponents.h"

#include <algorithm>
#include <functional>
#include <unordered_map>
#include <unordered_set>

using namespace donut::math;

namespace ray
{
    namespace
    {
        // A value component's values given to `set`, its fields linked to a Theme given the Theme's
        // values (game UI U4b, scene/Theme.h); an entity with links marked, for ReapplyThemes.
        void SetValues(const ValueType& type, flecs::entity entity, const Json::Value& fields, bool present)
        {
            bool linked = false;
            const std::optional<Json::Value> themed = WithThemeValues(type, fields, &linked);
            if (linked)
            {
                flecs::world world = entity.world();
                const flecs::entity tag = world.component<UsesTheme>();
                if (!tag.has(flecs::OnInstantiate, flecs::DontInherit))
                    tag.add(flecs::OnInstantiate, flecs::DontInherit);
                entity.add<UsesTheme>();
            }
            type.set(entity, themed ? *themed : fields, present);
        }
    }

    namespace
    {
        const char* kStaticMesh = "StaticMesh";
        const char* kMaterialSlots = "MaterialSlots";

        bool KnownType(const std::string& type) { return type == kStaticMesh || type == kMaterialSlots || FindValueType(type); }

        std::optional<Guid> GuidField(const Json::Value& value)
        {
            if (!value.isString())
                return std::nullopt;
            if (value.asString().empty())
                return Guid();
            return Guid::Parse(value.asString());
        }

        // A material slot map from a JSON object; "" entries mean "no material set here".
        bool ReadSlots(const Json::Value& fields, std::map<std::string, Guid>& slots, std::string& bad)
        {
            for (const std::string& slot : fields.getMemberNames())
            {
                const std::optional<Guid> guid = GuidField(fields[slot]);
                if (!guid)
                {
                    bad = slot;
                    return false;
                }
                if (!guid->IsNull())
                    slots[slot] = *guid;
            }
            return true;
        }

        // Splits "a/b/c" into its first part and the rest.
        std::pair<std::string, std::string> SplitFirst(const std::string& address)
        {
            const size_t slash = address.find('/');
            return slash == std::string::npos ? std::make_pair(address, std::string())
                                              : std::make_pair(address.substr(0, slash), address.substr(slash + 1));
        }

        bool ReadFloat3(const Json::Value& value, float3& out, bool allowScalar)
        {
            if (allowScalar && value.isNumeric())
            {
                out = float3(value.asFloat());
                return true;
            }
            if (!value.isArray() || value.size() != 3 || !value[0].isNumeric() || !value[1].isNumeric() || !value[2].isNumeric())
                return false;
            out = float3(value[0].asFloat(), value[1].asFloat(), value[2].asFloat());
            return true;
        }

        Json::Value Float3Json(const float3& v)
        {
            Json::Value array(Json::arrayValue);
            array.append(v.x);
            array.append(v.y);
            array.append(v.z);
            return array;
        }

        Json::Value ScaleJson(const float3& s)
        {
            return s.x == s.y && s.y == s.z ? Json::Value(s.x) : Float3Json(s);
        }

        // An entity's own fields from an override ({ "position" : [...], "active" : false, ... }).
        void ApplyEntityFields(const Json::Value& fields, float3& position, float3& rotation, float3& scale, bool& active,
            std::string* name)
        {
            float3 v;
            if (fields.isMember("position") && ReadFloat3(fields["position"], v, false))
                position = v;
            if (fields.isMember("rotation") && ReadFloat3(fields["rotation"], v, false))
                rotation = v;
            if (fields.isMember("scale") && ReadFloat3(fields["scale"], v, true))
                scale = v;
            if (fields["active"].isBool())
                active = fields["active"].asBool();
            if (name && fields["name"].isString())
                *name = fields["name"].asString();
        }

        Transform MakeTransform(const float3& position, const float3& rotationDegrees, const float3& scale)
        {
            Transform t;
            t.position = position;
            t.rotation = RotationFromEulerDegrees(rotationDegrees);
            t.scale = scale;
            return t;
        }

        bool SameTransform(const Transform& a, const Transform& b)
        {
            return all(a.position == b.position) && all(a.scale == b.scale) && a.rotation.x == b.rotation.x && a.rotation.y == b.rotation.y
                && a.rotation.z == b.rotation.z && a.rotation.w == b.rotation.w;
        }

        ComponentData* FindComponent(std::vector<ComponentData>& components, const std::string& id)
        {
            for (ComponentData& component : components)
                if (component.id == id)
                    return &component;
            return nullptr;
        }
    }

    // ---- Expanding a prefab -----------------------------------------------------------------------

    namespace
    {
        // A level's swaps (entity overrides with "prefab"), relative to `boundary`, added to `swaps`
        // unless an outer level already swapped the same entity (the outer level wins).
        void AddSwaps(const std::map<std::string, Json::Value>& overrides, const std::string& boundary,
            const std::set<std::string>& aliases, std::map<std::string, Guid>& swaps)
        {
            for (const auto& [address, fields] : overrides)
            {
                if (IsComponentAddress(address) || !fields.isObject() || !fields["prefab"].isString())
                    continue;
                const std::optional<Guid> guid = ParsePrefabReference(fields["prefab"].asString());
                if (!guid || guid->IsNull())
                    continue;
                const auto [first, rest] = SplitFirst(address);
                const std::string key = aliases.count(first) ? JoinAddress(boundary, rest) : JoinAddress(boundary, address);
                if (!key.empty())
                    swaps.try_emplace(key, *guid);
            }
        }
    }

    // One entity of an expanded prefab, with every level's changes applied.
    struct SceneDocument::Expansion
    {
        struct NodeSpec
        {
            std::string key;
            std::string boundary;
            std::string parentKey;
            std::string fileEntityId;
            std::string name;
            std::string sourcePath;
            Guid nestedPrefab;
            float3 position = float3(0.f);
            float3 rotation = float3(0.f);
            float3 scale = float3(1.f);
            bool active = true;
            std::vector<ComponentData> components;
            std::map<std::string, std::string> origins;
        };

        std::vector<NodeSpec> nodes;
        std::unordered_map<std::string, size_t> byKey;
        std::map<std::pair<std::string, std::string>, size_t> byComponent;
        std::set<Guid> uses;
        std::vector<std::string> warnings;
        bool warnedDepth = false;

        void Add(NodeSpec node)
        {
            const size_t index = nodes.size();
            byKey[node.key] = index;
            for (const ComponentData& component : node.components)
                byComponent[{ node.boundary, component.id }] = index;
            nodes.push_back(std::move(node));
        }

        // Applies one level's changes (a nested prefab entity's, or a variant root's) to what it
        // holds: the expansion of a prefab whose content sits at `boundary` with its root at
        // `rootKey`, its root known in the files by `aliases`. `level` names the level, for
        // "set in Wall" and warnings.
        void ApplyEdits(const InstanceEdits& edits, const std::string& boundary, const std::string& rootKey,
            const std::set<std::string>& aliases, const std::string& level)
        {
            auto entityKey = [&](const std::string& address) -> std::string {
                if (aliases.count(address))
                    return rootKey;
                const auto [first, rest] = SplitFirst(address);
                if (aliases.count(first))
                    return JoinAddress(boundary, rest);
                return JoinAddress(boundary, address);
            };
            auto componentNode = [&](const std::string& address) -> std::optional<size_t> {
                const std::string head = AddressHead(address);
                std::string at = boundary;
                if (!head.empty())
                {
                    const auto [first, rest] = SplitFirst(head);
                    at = aliases.count(first) ? JoinAddress(boundary, rest) : JoinAddress(boundary, head);
                }
                const auto it = byComponent.find({ at, AddressLast(address) });
                return it != byComponent.end() ? std::optional<size_t>(it->second) : std::nullopt;
            };

            for (const auto& [address, fields] : edits.overrides)
            {
                if (IsComponentAddress(address))
                {
                    const std::optional<size_t> index = componentNode(address);
                    ComponentData* component = index ? FindComponent(nodes[*index].components, AddressLast(address)) : nullptr;
                    if (!component)
                    {
                        warnings.push_back(level + ": an override points at " + address + ", which the prefab it nests no longer has; ignored.");
                        continue;
                    }
                    for (const std::string& field : fields.getMemberNames())
                    {
                        component->fields[field] = fields[field];
                        nodes[*index].origins[component->id + "/" + field] = level;
                    }
                }
                else
                {
                    const auto it = byKey.find(entityKey(address));
                    if (it == byKey.end())
                    {
                        warnings.push_back(level + ": an override points at " + address + ", which the prefab it nests no longer has; ignored.");
                        continue;
                    }
                    NodeSpec& node = nodes[it->second];
                    ApplyEntityFields(fields, node.position, node.rotation, node.scale, node.active, &node.name);
                }
            }
            for (const std::string& address : edits.removed)
            {
                const std::optional<size_t> index = componentNode(address);
                if (!index)
                {
                    warnings.push_back(level + ": removes " + address + ", which the prefab it nests no longer has; ignored.");
                    continue;
                }
                NodeSpec& node = nodes[*index];
                const std::string id = AddressLast(address);
                std::erase_if(node.components, [&](const ComponentData& c) { return c.id == id; });
                std::erase_if(node.origins, [&](const auto& origin) { return origin.first.rfind(id + "/", 0) == 0; });
                byComponent.erase({ node.boundary, id });
            }
            for (const auto& [address, components] : edits.added)
            {
                const auto it = byKey.find(entityKey(address));
                if (it == byKey.end())
                {
                    warnings.push_back(level + ": adds components to " + address + ", which the prefab it nests no longer has; ignored.");
                    continue;
                }
                NodeSpec& node = nodes[it->second];
                for (const std::string& id : components.getMemberNames())
                {
                    if (FindComponent(node.components, id))
                        continue;
                    node.components.push_back({ id, components[id] });
                    byComponent[{ node.boundary, id }] = it->second;
                    for (const std::string& field : components[id].getMemberNames())
                        node.origins[id + "/" + field] = level;
                }
            }
        }
    };

    std::set<std::string> SceneDocument::Expand(Expansion& out, const Guid& prefab, const std::string& boundary,
        const std::string& rootKey, const std::string& parentKey, std::vector<Guid>& stack, size_t depth,
        std::map<std::string, Guid>& swaps) const
    {
        out.uses.insert(prefab);   // even when missing: it is rebuilt when the prefab appears
        const auto file = m_files.find(prefab);
        const bool cycle = std::find(stack.begin(), stack.end(), prefab) != stack.end();
        if (file == m_files.end() || cycle)
        {
            // Kept as an empty entity, so what hangs under it keeps its place.
            Expansion::NodeSpec node;
            node.key = rootKey;
            node.boundary = boundary;
            node.parentKey = parentKey;
            node.nestedPrefab = prefab;
            std::string chain;
            for (const Guid& guid : stack)
                chain += (m_files.count(guid) ? m_files.at(guid).path : guid.ToString()) + " > ";
            if (cycle)
            {
                node.name = "(contains itself)";
                out.warnings.push_back("A prefab contains itself: " + chain + m_files.at(prefab).path
                    + ". The inner copy is left empty; remove it from the prefab.");
            }
            else
            {
                node.name = "(missing prefab)";
                out.warnings.push_back(chain + "nests a prefab that isn't in the project (GUID " + prefab.ToString()
                    + "); kept as an empty entity until it appears.");
            }
            out.Add(std::move(node));
            return {};
        }
        if (depth > kDeepNesting && !out.warnedDepth)
        {
            out.warnedDepth = true;
            out.warnings.push_back(m_files.at(stack.front()).path + " nests prefabs more than " + std::to_string(kDeepNesting)
                + " levels deep (" + file->second.path + " is at level " + std::to_string(depth)
                + "). It works, but that's hard to follow; consider flattening it.");
        }
        stack.push_back(prefab);
        const PrefabFileData& data = file->second.data;
        const std::string level = PrefabName(prefab);
        const PrefabEntityData* root = data.Root();

        std::set<std::string> aliases;
        if (root->IsNested())
        {
            // A variant: its root is an instance of its base, adding no step to addresses. Nested
            // prefabs it swaps in its base are swapped while the base is expanded.
            AddSwaps(root->edits.overrides, boundary, { root->id }, swaps);
            aliases = Expand(out, root->prefab, boundary, rootKey, parentKey, stack, depth + 1, swaps);
            Expansion::NodeSpec& node = out.nodes[out.byKey.at(rootKey)];
            node.fileEntityId = root->id;
            if (!root->name.empty())
                node.name = root->name;
            out.ApplyEdits(root->edits, boundary, rootKey, aliases, level);
        }
        else
        {
            Expansion::NodeSpec node;
            node.key = rootKey;
            node.boundary = boundary;
            node.parentKey = parentKey;
            node.fileEntityId = root->id;
            node.name = root->name;
            node.sourcePath = file->second.path;
            node.components = root->components;
            out.Add(std::move(node));
        }
        aliases.insert(root->id);

        // The other entities, each once its parent exists (a child may come before its parent in
        // the file, or hang under something a nested prefab brings).
        auto resolveParent = [&](const std::string& address) {
            const auto [first, rest] = SplitFirst(address);
            if (aliases.count(first))
                return rest.empty() ? rootKey : JoinAddress(boundary, rest);
            return JoinAddress(boundary, address);
        };
        auto addEntity = [&](const PrefabEntityData& entity, const std::string& parent) {
            const std::string key = JoinAddress(boundary, entity.id);
            if (out.byKey.count(key))
            {
                out.warnings.push_back(file->second.path + ": entity " + entity.id + " appears twice; the second is left out.");
                return;
            }
            if (entity.IsNested())
            {
                // Swapped by an outer level (a scene line, or a prefab nesting this one): the other
                // prefab, placed where this one is; this level's name and changes for the old one
                // don't apply to it (as spec case G).
                const auto swap = swaps.find(key);
                const bool swapped = swap != swaps.end() && swap->second != entity.prefab;
                const Guid nested = swapped ? swap->second : entity.prefab;
                if (!swapped)
                    AddSwaps(entity.edits.overrides, key, {}, swaps);
                const std::set<std::string> inner = Expand(out, nested, key, key, parent, stack, depth + 1, swaps);
                Expansion::NodeSpec& node = out.nodes[out.byKey.at(key)];
                node.fileEntityId = entity.id;
                node.nestedPrefab = nested;
                if (!entity.name.empty() && !swapped)
                    node.name = entity.name;
                node.position = entity.position;
                node.rotation = entity.rotation;
                node.scale = entity.scale;
                node.active = entity.active;
                if (!swapped)
                    out.ApplyEdits(entity.edits, key, key, inner, level);
                return;
            }
            if (swaps.count(key))
                out.warnings.push_back(file->second.path + ": entity " + entity.id
                    + " is part of the prefab, not a nested prefab, so it can't be swapped for another; the swap is ignored.");
            Expansion::NodeSpec node;
            node.key = key;
            node.boundary = boundary;
            node.parentKey = parent;
            node.fileEntityId = entity.id;
            node.name = entity.name;
            node.sourcePath = file->second.path;
            node.position = entity.position;
            node.rotation = entity.rotation;
            node.scale = entity.scale;
            node.active = entity.active;
            node.components = entity.components;
            out.Add(std::move(node));
        };
        std::vector<const PrefabEntityData*> pending;
        for (const PrefabEntityData& entity : data.entities)
            if (&entity != root)
                pending.push_back(&entity);
        while (!pending.empty())
        {
            bool progress = false;
            for (auto it = pending.begin(); it != pending.end();)
            {
                const std::string parent = resolveParent((*it)->parent);
                if (!out.byKey.count(parent))
                {
                    ++it;
                    continue;
                }
                addEntity(**it, parent);
                it = pending.erase(it);
                progress = true;
            }
            if (!progress)
            {
                // Parents that don't exist (a typo, or something a nested prefab no longer has):
                // hung under the root instead, so nothing is lost.
                for (const PrefabEntityData* entity : pending)
                {
                    out.warnings.push_back(file->second.path + ": entity " + entity->id + "'s parent \"" + entity->parent
                        + "\" isn't in the prefab; it is shown under the root.");
                    addEntity(*entity, rootKey);
                }
                pending.clear();
            }
        }
        stack.pop_back();
        return aliases;
    }

    // ---- Prefabs in the ECS -------------------------------------------------------------------------

    SceneDocument::SceneDocument(SceneWorld& world) : m_world(world)
    {
        // Built-in prefabs: defined here, not in Assets/ (decision 0003). Group: one entity with no
        // components, for organising a scene as Unity's empty GameObjects do.
        PrefabFileData group;
        PrefabEntityData root;
        root.id = "00000000";
        root.name = kGroupPrefab;
        group.entities.push_back(root);
        const Guid guid = BuiltinPrefabGuid(kGroupPrefab);
        m_files[guid] = { kBuiltinPrefix + std::string(kGroupPrefab), group };
        BuildPrefab(guid);
    }

    void SceneDocument::Clear()
    {
        for (const auto& [id, entityId] : m_instances)
            if (flecs::entity line(m_world.World(), entityId); line.is_alive())
                m_world.DestroyEntity(line);
        m_instances.clear();
        auto destroyTree = [&](const PrefabTree& tree) {
            for (const Node& node : tree.nodes)
                if (flecs::entity entity(m_world.World(), node.entity); entity.is_alive())
                    entity.destruct();
        };
        for (const auto& [guid, tree] : m_trees)
            destroyTree(tree);
        for (const auto& [key, swapTree] : m_swapTrees)
            destroyTree(swapTree.tree);
        m_trees.clear();
        m_swapTrees.clear();
        m_prefabs.clear();
        m_files.clear();
        ++m_structureVersion;
        ++m_lookVersion;
        m_world.MarkRenderDirty();
    }

    std::string SceneDocument::PrefabName(const Guid& guid) const
    {
        const std::string builtin = BuiltinPrefabName(guid);
        if (!builtin.empty())
            return builtin;
        const auto file = m_files.find(guid);
        if (file == m_files.end())
            return {};
        const std::string stem = ToUtf8(FromUtf8(file->second.path).stem());
        const PrefabEntityData* root = file->second.data.Root();
        return !stem.empty() ? stem : root ? root->name : std::string();
    }

    Guid SceneDocument::NestedPrefabAt(const Guid& prefab, const std::string& key) const
    {
        const auto tree = m_trees.find(prefab);
        if (tree == m_trees.end())
            return {};
        const auto node = tree->second.byKey.find(key);
        if (node == tree->second.byKey.end())
            return {};
        const PrefabInfo* info = flecs::entity(m_world.World(), tree->second.nodes[node->second].entity).try_get<PrefabInfo>();
        return info ? info->nestedPrefab : Guid();
    }

    bool SceneDocument::PrefabContains(const Guid& outer, const Guid& inner) const
    {
        if (outer == inner)
            return true;
        const auto tree = m_trees.find(outer);
        return tree != m_trees.end() && tree->second.uses.count(inner) != 0;
    }

    SceneDocument::BuildResult SceneDocument::BuildPrefab(const Guid& guid)
    {
        BuildResult result = BuildTree(guid, {}, "", m_trees[guid]);
        m_prefabs[guid] = m_trees[guid].nodes.front().entity;
        return result;
    }

    SceneDocument::BuildResult SceneDocument::BuildTree(const Guid& guid, const std::map<std::string, Guid>& swaps,
        const std::string& swapKey, PrefabTree& tree)
    {
        BuildResult result;
        flecs::world& world = m_world.World();
        Expansion expansion;
        std::vector<Guid> stack;
        std::map<std::string, Guid> allSwaps = swaps;
        const std::set<std::string> aliases = Expand(expansion, guid, "", "", "", stack, 1, allSwaps);
        for (std::string& warning : expansion.warnings)
            Warn(std::move(warning));
        // The prefab's name is its file's name, as in Unity (the file's root "name" can be stale
        // after a rename outside the editor).
        expansion.nodes.front().name = PrefabName(guid);
        const std::string path = m_files.at(guid).path;

        std::unordered_map<std::string, flecs::entity_t> old;
        for (const Node& node : tree.nodes)
            old[node.key] = node.entity;
        std::vector<std::pair<std::string, std::string>> oldShape;
        for (const Node& node : tree.nodes)
            oldShape.push_back({ node.key, node.parentKey });

        PrefabTree next;
        next.rootAliases = aliases;
        next.uses = expansion.uses;
        next.uses.erase(guid);
        std::vector<std::pair<std::string, std::string>> newShape;
        for (const Expansion::NodeSpec& spec : expansion.nodes)
        {
            flecs::entity entity;
            bool fresh = false;
            if (const auto it = old.find(spec.key); it != old.end())
            {
                entity = flecs::entity(world, it->second);
                old.erase(it);
            }
            else
            {
                entity = world.prefab();
                fresh = true;
            }

            PrefabInfo info;
            info.guid = guid;
            info.path = path;
            info.entityId = spec.fileEntityId;
            info.key = spec.key;
            info.boundary = spec.boundary;
            info.sourcePath = spec.sourcePath;
            info.nestedPrefab = spec.nestedPrefab;
            info.position = spec.position;
            info.rotationDegrees = spec.rotation;
            info.scale = spec.scale;
            info.active = spec.active;
            info.origins = spec.origins;
            info.swapKey = swapKey;
            if (spec.key.empty())
                info.rootAliases.assign(aliases.begin(), aliases.end());
            const std::string where = spec.key.empty() ? path : path + " (" + spec.name + ")";
            bool hasMesh = false;
            bool hasSlots = false;
            for (const ComponentData& component : spec.components)
            {
                const std::string type = component.Type();
                if (!KnownType(type))
                {
                    info.unknownComponents[component.id] = component.fields;
                    continue;
                }
                if (info.componentIds.count(type))
                {
                    Warn(where + ": two " + type + " components on one entity; using " + info.componentIds[type] + ".");
                    continue;
                }
                info.componentIds[type] = component.id;
                info.componentOrder.push_back(component.id);
                if (const ValueType* value = FindValueType(type))
                {
                    // A value component (Height Fog): its fields, every one filled in.
                    for (const std::string& name : component.fields.getMemberNames())
                    {
                        std::string bad;
                        if (FindValueField(*value, name) && !CheckValueField(*value, name, component.fields[name], bad))
                            Warn(where + ": " + component.id + ": " + bad + "; using its default.");
                    }
                    info.values[type] = WithDefaults(*value, component.fields);
                    SetValues(*value, entity, info.values[type], true);
                }
                else if (type == kStaticMesh)
                {
                    const std::optional<Guid> mesh = GuidField(component.fields["mesh"]);
                    if (!mesh || mesh->IsNull())
                        Warn(where + ": " + component.id + " needs \"mesh\" : \"<the mesh's GUID from its .meta file>\".");
                    const Json::Value& animated = component.fields["animated"];
                    if (!animated.isNull() && !animated.isBool())
                        Warn(where + ": " + component.id + ": \"animated\" is true or false; using true.");
                    entity.set<MeshAsset>({ mesh ? *mesh : Guid(), animated.isBool() ? animated.asBool() : true });
                    hasMesh = true;
                }
                else
                {
                    MaterialSlots slots;
                    std::string bad;
                    if (!ReadSlots(component.fields, slots.slots, bad))
                        Warn(where + ": " + component.id + ", slot \"" + bad + "\" should be a material's GUID or \"\".");
                    entity.set<MaterialSlots>(slots);
                    hasSlots = true;
                }
            }
            // A Static Mesh without Materials isn't drawn (an invisible mesh, for an invisible wall
            // once colliders exist). Prefabs made before Create Prefab added Materials have none.
            if (hasMesh && !hasSlots && spec.sourcePath == path)   // (nested ones: said by their own prefab)
                Warn(where + ": has a Static Mesh but no Materials, so it isn't drawn (an invisible mesh). "
                    "To show it, add a Materials component to the prefab (\"MaterialSlots#<tag>\" : {}).");
            // A component taken out of the prefab is gone from every instance too.
            if (!hasMesh && entity.owns<MeshAsset>())
                entity.remove<MeshAsset>();
            if (!hasSlots && entity.owns<MaterialSlots>())
                entity.remove<MaterialSlots>();
            if (!hasMesh && entity.owns<StaticMesh>())
                entity.remove<StaticMesh>();   // nothing to draw here any more
            for (const ValueType& value : ValueTypes())
                if (!info.values.count(value.type) && value.owns(entity))
                    value.remove(entity);
            entity.set<Name>({ spec.name });

            if (!fresh)
            {
                const PrefabInfo& before = entity.get<PrefabInfo>();
                if (!all(before.position == info.position) || !all(before.rotationDegrees == info.rotationDegrees)
                    || !all(before.scale == info.scale) || before.active != info.active)
                    result.movedNodes.push_back(entity.id());
            }
            entity.set<PrefabInfo>(std::move(info));

            const size_t index = next.nodes.size();
            next.nodes.push_back({ spec.key, spec.parentKey, entity.id() });
            next.byKey[spec.key] = index;
            for (const ComponentData& component : spec.components)
                next.byComponent[{ spec.boundary, component.id }] = index;
            newShape.push_back({ spec.key, spec.parentKey });
        }
        for (const auto& [key, entity] : old)
            result.retired.push_back(entity);
        result.structural = newShape != oldShape;
        tree = std::move(next);
        return result;
    }

    std::map<std::string, Guid> SceneDocument::SwapsOf(const std::map<std::string, Json::Value>& overrides)
    {
        std::map<std::string, Guid> swaps;
        AddSwaps(overrides, "", {}, swaps);
        return swaps;
    }

    flecs::entity SceneDocument::RootFor(const Guid& prefab, const std::map<std::string, Guid>& swaps)
    {
        const flecs::entity plain = Prefab(prefab);
        if (!plain || swaps.empty() || !m_files.count(prefab))
            return plain;
        std::string key = prefab.ToString();
        for (const auto& [address, guid] : swaps)
            key += "|" + address + "=" + guid.ToString();
        auto it = m_swapTrees.find(key);
        if (it == m_swapTrees.end())
        {
            SwapTree& swapTree = m_swapTrees[key];
            swapTree.prefab = prefab;
            swapTree.swaps = swaps;
            BuildTree(prefab, swaps, key, swapTree.tree);
            it = m_swapTrees.find(key);
        }
        return flecs::entity(m_world.World(), it->second.tree.nodes.front().entity);
    }

    void SceneDocument::RetargetTree(flecs::entity line)
    {
        if (line.has<PrefabMissing>())
            return;
        const InstanceDetails* details = line.try_get<InstanceDetails>();
        const flecs::entity want = RootFor(line.get<InstanceInfo>().prefab,
            details ? SwapsOf(details->overrides) : std::map<std::string, Guid>());
        const flecs::entity now = line.target(flecs::IsA);
        if (!want || want == now)
            return;
        if (now)
            line.remove(flecs::IsA, now);
        line.is_a(want);
        SyncParts(line);
        ++m_structureVersion;
        ++m_lookVersion;
        m_world.MarkRenderDirty();
    }

    flecs::entity SceneDocument::SetPrefab(const Guid& guid, const std::string& path, const PrefabFileData& data)
    {
        SetPrefabs({ { guid, path, data } });
        return Prefab(guid);
    }

    void SceneDocument::SetPrefabs(const std::vector<PrefabSource>& prefabs)
    {
        std::vector<Guid> changed;
        for (const PrefabSource& prefab : prefabs)
        {
            if (!prefab.data.Root())
                continue;
            m_files[prefab.guid] = { prefab.path, prefab.data };
            changed.push_back(prefab.guid);
        }
        UpdatePrefabs(changed);
    }

    void SceneDocument::UpdatePrefabs(const std::vector<Guid>& changed)
    {
        ++m_valuesVersion;   // their value components may have changed (the Inspector reads them again)
        // Every prefab that nests a changed one (at any depth) is rebuilt too: their prefab
        // entities hold the nested values worked out. (Built from the files, so in any order.)
        std::set<Guid> affected(changed.begin(), changed.end());
        for (const auto& [guid, tree] : m_trees)
            for (const Guid& c : changed)
                if (tree.uses.count(c))
                    affected.insert(guid);

        // Results by the rebuilt tree's root entity (what its instances IsA): the prefabs' own
        // trees, and the copies with swapped nested prefabs that use a changed prefab.
        std::unordered_map<flecs::entity_t, BuildResult> results;
        for (const Guid& guid : affected)
            if (m_files.count(guid))
            {
                BuildResult result = BuildPrefab(guid);
                results[m_prefabs.at(guid)] = std::move(result);
            }
        for (auto& [key, swapTree] : m_swapTrees)
        {
            bool uses = affected.count(swapTree.prefab) != 0;
            for (const Guid& c : changed)
                uses = uses || swapTree.tree.uses.count(c) != 0;
            if (!uses || !m_files.count(swapTree.prefab))
                continue;
            BuildResult result = BuildTree(swapTree.prefab, swapTree.swaps, key, swapTree.tree);
            results[swapTree.tree.nodes.front().entity] = std::move(result);
        }

        flecs::world& world = m_world.World();
        // Placeholders waiting for one of these prefabs connect to it; instances of a prefab whose
        // entities came or went get their parts made again; instances that own copies (because they
        // change something) rebuild them. The other instances inherit and need nothing.
        bool anyStructural = false;
        for (const auto& [root, result] : results)
            anyStructural = anyStructural || result.structural;
        auto lineAffected = [&](flecs::entity line, const InstanceInfo& info) {
            // The world may hold another document's instances (prefab edit mode's stage): not ours.
            if (const auto mine = m_instances.find(info.id); mine == m_instances.end() || mine->second != line.id())
                return false;
            if (line.has<PrefabMissing>())
                return affected.count(info.prefab) != 0;
            const flecs::entity root = line.target(flecs::IsA);
            return root && results.count(root.id()) != 0;
        };
        std::vector<flecs::entity> lines;
        if (anyStructural)
        {
            for (const auto& [id, entityId] : m_instances)
            {
                flecs::entity line(world, entityId);
                if (lineAffected(line, line.get<InstanceInfo>()))
                    lines.push_back(line);
            }
        }
        else
            world.query_builder<const InstanceInfo>().with<InstanceDetails>().or_().with<PrefabMissing>().build()
                .each([&](flecs::entity line, const InstanceInfo& info) {
                    if (lineAffected(line, info))
                        lines.push_back(line);
                });
        for (flecs::entity line : lines)
        {
            const Guid prefab = line.get<InstanceInfo>().prefab;
            if (line.has<PrefabMissing>())
            {
                const InstanceDetails* details = line.try_get<InstanceDetails>();
                const flecs::entity root = RootFor(prefab, details ? SwapsOf(details->overrides) : std::map<std::string, Guid>());
                if (!root)
                    continue;
                line.is_a(root);
                line.remove<PrefabMissing>();
                if (InstanceDetails* d = line.try_get_mut<InstanceDetails>())
                    d->prefabPath.clear();   // the prefab's own path is written on save now
                SyncParts(line);
            }
            else if (const auto result = results.find(line.target(flecs::IsA).id()); result != results.end() && result->second.structural)
                SyncParts(line);
            if (line.has<InstanceDetails>())
                ApplyOverrides(line);
        }
        // Parts of prefab entities that moved (or were switched on or off) follow, unless their
        // instance overrides that.
        for (const auto& [root, result] : results)
            for (flecs::entity_t nodeId : result.movedNodes)
            {
                const flecs::entity node(world, nodeId);
                const PrefabInfo& info = node.get<PrefabInfo>();
                const Transform transform = MakeTransform(info.position, info.rotationDegrees, info.scale);
                std::vector<flecs::entity> parts;
                world.query_builder<>().with(flecs::IsA, node).self().with<PartOf>().build().each([&](flecs::entity part) {
                    parts.push_back(part);
                });
                std::set<flecs::entity_t> owners;
                for (flecs::entity part : parts)
                {
                    const flecs::entity owner(world, part.get<PartOf>().owner);
                    if (owner.has<InstanceDetails>())
                    {
                        owners.insert(owner.id());
                        continue;
                    }
                    m_world.SetTransform(part, transform);
                    if (info.active == part.has<Inactive>())
                    {
                        if (info.active)
                            part.remove<Inactive>();
                        else
                            part.add<Inactive>();
                        m_world.MarkRenderDirty();
                    }
                }
                for (flecs::entity_t owner : owners)
                    ApplyOverrides(flecs::entity(world, owner));
            }
        // Prefab entities no part uses any more.
        for (const auto& [root, result] : results)
            for (flecs::entity_t retired : result.retired)
                flecs::entity(world, retired).destruct();
        if (anyStructural)
            ++m_structureVersion;
        ++m_lookVersion;
        m_world.MarkRenderDirty();
    }

    flecs::entity SceneDocument::Prefab(const Guid& guid) const
    {
        auto it = m_prefabs.find(guid);
        return it != m_prefabs.end() ? flecs::entity(m_world.World(), it->second) : flecs::entity();
    }

    std::unordered_set<Guid> SceneDocument::ReferencedPrefabs() const
    {
        std::unordered_set<Guid> found;
        std::vector<Guid> toRead;
        auto note = [&](const Guid& guid) {
            if (!guid.IsNull() && m_files.count(guid) && found.insert(guid).second)
                toRead.push_back(guid);
        };
        // Any text in the fields that is a prefab's ID (lists, project components, overrides alike).
        std::function<void(const Json::Value&)> scan = [&](const Json::Value& value) {
            if (value.isString())
            {
                const std::string text = value.asString();
                if (text.size() >= 32)
                    if (const std::optional<Guid> guid = ParsePrefabReference(text))
                        note(*guid);
            }
            else if (value.isObject() || value.isArray())
                for (const Json::Value& inner : value)
                    scan(inner);
        };
        // The scene's lines: what they place (their prefabs are read in turn) and what their overrides
        // and added components name.
        for (const auto& [id, entityId] : m_instances)
        {
            const flecs::entity instance(m_world.World(), entityId);
            if (!instance.is_alive())
                continue;
            if (const InstanceInfo* info = instance.try_get<InstanceInfo>())
                if (!info->prefab.IsNull() && m_files.count(info->prefab) && !found.count(info->prefab))
                    toRead.push_back(info->prefab);   // (placed: read, not counted as named)
            if (const InstanceDetails* details = instance.try_get<InstanceDetails>())
            {
                for (const auto& [address, fields] : details->overrides)
                    scan(fields);
                for (const auto& [address, components] : details->added)
                    scan(components);
            }
        }
        // Each prefab read: its entities' fields and nested prefabs.
        std::unordered_set<Guid> read;
        while (!toRead.empty())
        {
            const Guid guid = toRead.back();
            toRead.pop_back();
            if (!read.insert(guid).second)
                continue;
            const auto file = m_files.find(guid);
            if (file == m_files.end())
                continue;
            for (const PrefabEntityData& entity : file->second.data.entities)
            {
                if (!entity.prefab.IsNull() && m_files.count(entity.prefab) && !read.count(entity.prefab))
                    toRead.push_back(entity.prefab);   // (nested: part of what places it)
                for (const ComponentData& component : entity.components)
                    scan(component.fields);
                for (const auto& [address, fields] : entity.edits.overrides)
                    scan(fields);
                for (const auto& [address, components] : entity.edits.added)
                    scan(components);
                scan(entity.extra);
            }
        }
        return found;
    }

    void SceneDocument::ForEachPrefabPart(const Guid& guid, const std::function<void(flecs::entity, const Transform&)>& visit) const
    {
        const auto tree = m_trees.find(guid);
        if (tree == m_trees.end())
            return;
        // Parents come before children: each node's placement from the root, worked out in order.
        std::unordered_map<std::string, Transform> placed;
        std::unordered_set<std::string> off;
        for (size_t n = 0; n < tree->second.nodes.size(); ++n)
        {
            const Node& node = tree->second.nodes[n];
            const flecs::entity entity(m_world.World(), node.entity);
            const PrefabInfo* info = entity.try_get<PrefabInfo>();
            if (!info)
                continue;
            if (n > 0 && (!info->active || off.count(node.parentKey)))
            {
                off.insert(node.key);
                continue;
            }
            Transform local;
            if (n > 0)   // (the root's own placement is each instance's)
            {
                const auto parent = placed.find(node.parentKey);
                const Transform up = parent != placed.end() ? parent->second : Transform();
                const quat rotation = RotationFromEulerDegrees(info->rotationDegrees);
                local.position = up.position + applyQuat(up.rotation, up.scale * info->position);
                local.rotation = up.rotation * rotation;
                local.scale = up.scale * info->scale;
            }
            placed[node.key] = local;
            visit(entity, local);
        }
    }

    std::vector<SceneDocument::PrefabMeshPart> SceneDocument::PrefabMeshParts(const Guid& guid) const
    {
        std::vector<PrefabMeshPart> parts;
        ForEachPrefabPart(guid, [&](flecs::entity entity, const Transform& local) {
            const MeshAsset* mesh = entity.try_get<MeshAsset>();
            const MaterialSlots* slots = entity.try_get<MaterialSlots>();
            if (mesh && !mesh->mesh.IsNull() && slots && slots->present)
                parts.push_back({ mesh->mesh, slots->slots, local });
        });
        return parts;
    }

    std::vector<SceneDocument::PrefabColliderPart> SceneDocument::PrefabColliders(const Guid& guid) const
    {
        std::vector<PrefabColliderPart> parts;
        ForEachPrefabPart(guid, [&](flecs::entity entity, const Transform& local) {
            const Collider* collider = entity.try_get<Collider>();
            if (!collider || !collider->present)
                return;
            const MeshAsset* mesh = entity.try_get<MeshAsset>();
            parts.push_back({ *collider, !collider->mesh.IsNull() ? collider->mesh : mesh ? mesh->mesh : Guid(), local });
        });
        return parts;
    }

    const SceneDocument::PrefabTree* SceneDocument::TreeOf(flecs::entity line) const
    {
        const InstanceInfo* info = line.try_get<InstanceInfo>();
        if (!info || line.has<PrefabMissing>())
            return nullptr;
        // The prefab's own tree, or the swapped copy the instance inherits from.
        const flecs::entity root = line.target(flecs::IsA);
        if (const PrefabInfo* rootInfo = root ? root.try_get<PrefabInfo>() : nullptr; rootInfo && !rootInfo->swapKey.empty())
        {
            const auto swapped = m_swapTrees.find(rootInfo->swapKey);
            return swapped != m_swapTrees.end() ? &swapped->second.tree : nullptr;
        }
        const auto it = m_trees.find(info->prefab);
        return it != m_trees.end() ? &it->second : nullptr;
    }

    // ---- Parts --------------------------------------------------------------------------------------

    std::string SceneDocument::PartKey(flecs::entity entity)
    {
        if (!entity.has<PartOf>())
            return {};
        const flecs::entity node = entity.target(flecs::IsA);
        const PrefabInfo* info = node ? node.try_get<PrefabInfo>() : nullptr;
        return info ? info->key : std::string();
    }

    std::unordered_map<std::string, flecs::entity> SceneDocument::PartsByKey(flecs::entity line) const
    {
        std::unordered_map<std::string, flecs::entity> parts;
        parts[""] = line;
        if (const Parts* list = line.try_get<Parts>())
            for (flecs::entity_t id : list->list)
            {
                const flecs::entity part(m_world.World(), id);
                if (part.is_alive())
                    parts[PartKey(part)] = part;
            }
        return parts;
    }

    void SceneDocument::SyncParts(flecs::entity line)
    {
        flecs::world& world = m_world.World();
        std::unordered_map<std::string, flecs::entity> existing = PartsByKey(line);
        existing.erase("");
        const PrefabTree* tree = TreeOf(line);
        std::unordered_map<std::string, flecs::entity> made;
        made[""] = line;
        std::vector<flecs::entity_t> order;   // the line's Parts list afterwards, in the prefab's order
        bool changed = false;
        if (tree)
            for (size_t i = 1; i < tree->nodes.size(); ++i)
            {
                const Node& node = tree->nodes[i];
                const flecs::entity parent = made.count(node.parentKey) ? made[node.parentKey] : line;
                const flecs::entity prefabEntity(world, node.entity);
                if (const auto it = existing.find(node.key); it != existing.end())
                {
                    // The instance moved to another copy of its prefab (a nested prefab swapped):
                    // the same part inherits from that copy's entity now.
                    if (const flecs::entity was = it->second.target(flecs::IsA); was != prefabEntity)
                    {
                        if (was)
                            it->second.remove(flecs::IsA, was);
                        it->second.is_a(prefabEntity);
                        const PrefabInfo& info = prefabEntity.get<PrefabInfo>();
                        m_world.SetTransform(it->second, MakeTransform(info.position, info.rotationDegrees, info.scale));
                        if (info.active)
                            it->second.remove<Inactive>();
                        else
                            it->second.add<Inactive>();
                        changed = true;
                    }
                    m_world.SetPartParent(it->second, parent);   // a restructured prefab (spec case E)
                    made[node.key] = it->second;
                    order.push_back(it->second.id());
                    existing.erase(it);
                    continue;
                }
                const PrefabInfo& info = prefabEntity.get<PrefabInfo>();
                flecs::entity part = m_world.CreatePart(prefabEntity, parent, line.id(),
                    MakeTransform(info.position, info.rotationDegrees, info.scale));
                if (!info.active)
                    part.add<Inactive>();
                if (m_stage)
                    part.add<Stage>();
                made[node.key] = part;
                order.push_back(part.id());
                changed = true;
            }
        // Parts the prefab no longer has: scene lines hung under them go to the top level, keeping
        // their place in the world; then the parts go.
        for (const auto& [key, part] : existing)
            for (flecs::entity child : ChildInstances(part))
            {
                Warn("Instance " + child.get<InstanceInfo>().id + " hung under " + line.get<InstanceInfo>().id + "/" + key
                    + ", which its prefab no longer has; it is now at the top level, where it was.");
                SetParent(child, "", true);
            }
        for (const auto& [key, part] : existing)
            if (part.is_alive())
            {
                m_world.DestroyEntity(part);
                changed = true;
            }
        SceneWorld::SetPartOrder(line, std::move(order));
        if (changed)
            ++m_structureVersion;
    }

    flecs::entity SceneDocument::FindInstance(const std::string& id) const
    {
        auto it = m_instances.find(id);
        return it != m_instances.end() ? flecs::entity(m_world.World(), it->second) : flecs::entity();
    }

    flecs::entity SceneDocument::Find(const std::string& address) const
    {
        if (address.find('/') == std::string::npos)
            return FindInstance(address);   // a scene line: no copies (100,000 selected, every frame of a drag)
        const auto [id, key] = SplitFirst(address);
        const flecs::entity line = FindInstance(id);
        if (!line || key.empty())
            return line;
        // Its parts are listed on it (a few per instance).
        if (const Parts* parts = line.try_get<Parts>())
            for (flecs::entity_t id : parts->list)
            {
                const flecs::entity part(m_world.World(), id);
                if (part.is_alive() && PartKey(part) == key)
                    return part;
            }
        return {};
    }

    std::string SceneDocument::AddressOf(flecs::entity entity) const
    {
        if (const InstanceInfo* info = entity.try_get<InstanceInfo>())
            return info->id;
        if (const PartOf* part = entity.try_get<PartOf>())
        {
            const flecs::entity owner(m_world.World(), part->owner);
            if (const InstanceInfo* info = owner.try_get<InstanceInfo>())
                return JoinAddress(info->id, PartKey(entity));
        }
        return {};
    }

    std::string SceneDocument::ReferenceTo(flecs::entity from, flecs::entity target) const
    {
        if (!target || !target.is_alive())
            return {};
        const flecs::entity root = OwnerOf(target);
        if (from && from.is_alive() && OwnerOf(from) == root)
            return target == root ? std::string("~") : "~/" + PartKey(target);
        return AddressOf(target);
    }

    flecs::entity SceneDocument::Referenced(flecs::entity from, const std::string& reference) const
    {
        if (reference.empty())
            return {};
        if (reference[0] != '~')
            return Find(reference);
        if (!from || !from.is_alive())
            return {};
        const flecs::entity root = OwnerOf(from);
        if (reference.size() <= 2)
            return root;
        const std::string key = reference.substr(2);
        if (const Parts* parts = root.try_get<Parts>())
            for (flecs::entity_t id : parts->list)
            {
                const flecs::entity part(m_world.World(), id);
                if (part.is_alive() && PartKey(part) == key)
                    return part;
            }
        return {};
    }

    flecs::entity SceneDocument::OwnerOf(flecs::entity entity)
    {
        if (const PartOf* part = entity.try_get<PartOf>())
            return flecs::entity(entity.world(), part->owner);
        return entity;
    }

    std::vector<flecs::entity> SceneDocument::ChildParts(flecs::entity entity) const
    {
        const flecs::entity owner = OwnerOf(entity);
        const PrefabTree* tree = TreeOf(owner);
        std::vector<std::pair<size_t, flecs::entity>> parts;
        SceneWorld::ForEachChild(entity, [&](flecs::entity child) {
            const PartOf* part = child.try_get<PartOf>();
            if (!part || part->owner != owner.id())
                return;
            size_t index = SIZE_MAX;
            if (tree)
                if (const auto it = tree->byKey.find(PartKey(child)); it != tree->byKey.end())
                    index = it->second;
            parts.push_back({ index, child });
        });
        std::sort(parts.begin(), parts.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        std::vector<flecs::entity> result;
        for (const auto& [index, part] : parts)
            result.push_back(part);
        return result;
    }

    std::vector<flecs::entity> SceneDocument::ChildInstances(flecs::entity entity) const
    {
        std::vector<flecs::entity> lines;
        entity.children([&](flecs::entity child) {
            if (child.has<InstanceInfo>())
                lines.push_back(child);
        });
        std::sort(lines.begin(), lines.end(),
            [](flecs::entity a, flecs::entity b) { return a.get<InstanceInfo>().order < b.get<InstanceInfo>().order; });
        return lines;
    }

    std::vector<flecs::entity> SceneDocument::Descendants(flecs::entity line) const
    {
        // Breadth first through lines and parts: parents always come before their children.
        std::vector<flecs::entity> result;
        std::vector<flecs::entity> frontier = { line };
        while (!frontier.empty())
        {
            std::vector<flecs::entity> next;
            for (flecs::entity entity : frontier)
                SceneWorld::ForEachChild(entity, [&](flecs::entity child) {
                    if (child.has<InstanceInfo>())
                        result.push_back(child);
                    if (child.has<InstanceInfo>() || child.has<PartOf>())
                        next.push_back(child);
                });
            frontier = std::move(next);
        }
        return result;
    }

    std::string SceneDocument::ParentAddress(flecs::entity line) const
    {
        const flecs::Parent* parent = line.try_get<flecs::Parent>();
        return parent && parent->value ? AddressOf(flecs::entity(m_world.World(), parent->value)) : std::string();
    }

    affine3 SceneDocument::WorldOf(flecs::entity entity) const
    {
        affine3 world = affine3::identity();
        for (flecs::entity e = entity; e; e = SceneWorld::ParentOf(e))
            if (const Transform* t = e.try_get<Transform>())
            {
                world = world * ToAffine(*t);
                if (const BoneAttachment* bone = e.try_get<BoneAttachment>())   // (a socket: its bone, animation A4)
                    world = world * bone->value;
            }
        return world;
    }

    affine3 SceneDocument::ParentWorld(flecs::entity entity) const
    {
        // (What the entity's Transform is relative to: a socket's bone, then its parent.)
        const flecs::entity parent = SceneWorld::ParentOf(entity);
        affine3 world = parent ? WorldOf(parent) : affine3::identity();
        if (const BoneAttachment* bone = entity.try_get<BoneAttachment>())
            world = bone->value * world;
        return world;
    }

    bool SceneDocument::SetParent(flecs::entity line, const std::string& parentAddress, bool keepWorld, std::string* why)
    {
        flecs::entity parent;
        if (!parentAddress.empty())
        {
            parent = Find(parentAddress);
            if (!parent)
            {
                if (why)
                    *why = "there's nothing at " + parentAddress;
                return false;
            }
            for (flecs::entity e = parent; e; e = SceneWorld::ParentOf(e))
                if (e == line)
                {
                    if (why)
                        *why = "it can't go inside itself";
                    return false;
                }
        }
        const flecs::Parent* current = line.try_get<flecs::Parent>();
        if ((current ? current->value : 0) == (parent ? parent.id() : 0))
            return true;
        if (keepWorld)
        {
            // Stays where it is in the world: its new placement is its world transform seen from
            // the new parent.
            const affine3 world = WorldOf(line);
            const affine3 local = parent ? world * inverse(WorldOf(parent)) : world;
            Placement placement;
            DecomposeTransform(local, line.get<InstanceInfo>().rotationDegrees, placement.position, placement.rotationDegrees,
                placement.scale);
            // Keep the numbers people typed when nothing really changed (no float noise).
            const Placement before = GetPlacement(line);
            for (int i = 0; i < 3; ++i)
            {
                if (std::abs(placement.position[i] - before.position[i]) < 1e-5f)
                    placement.position[i] = before.position[i];
                if (std::abs(placement.rotationDegrees[i] - before.rotationDegrees[i]) < 1e-3f)
                    placement.rotationDegrees[i] = before.rotationDegrees[i];
                if (std::abs(placement.scale[i] - before.scale[i]) < 1e-5f)
                    placement.scale[i] = before.scale[i];
            }
            SetPlacement(line, placement);
        }
        m_world.SetParent(line, parent);
        ++m_structureVersion;
        return true;
    }

    // ---- Scene lines --------------------------------------------------------------------------------

    void SceneDocument::LoadScene(const SceneFileData& data)
    {
        for (const auto& [id, entityId] : m_instances)
        {
            flecs::entity line(m_world.World(), entityId);
            if (line.is_alive())
                m_world.DestroyEntity(line);
        }
        m_instances.clear();
        m_nextOrder = 0;
        ++m_structureVersion;
        // Copies of prefabs with swapped nested prefabs: no instance uses them now.
        for (const auto& [key, swapTree] : m_swapTrees)
            for (const Node& node : swapTree.tree.nodes)
                if (flecs::entity entity(m_world.World(), node.entity); entity.is_alive())
                    entity.destruct();
        m_swapTrees.clear();

        for (const InstanceData& source : data.instances)
            CreateInstanceFrom(source, m_nextOrder++, false);
        // Parents once every line exists (a child line may come before its parent in the file).
        for (const InstanceData& source : data.instances)
            if (!source.parent.empty())
                AttachToParent(FindInstance(source.id), source.parent);
        // Storage grows in steps while instances are added; give back what's left over.
        m_world.World().shrink();
    }

    void SceneDocument::AttachToParent(flecs::entity line, const std::string& parent)
    {
        std::string why;
        if (!SetParent(line, parent, false, &why))
            Warn("Instance " + line.get<InstanceInfo>().id + ": its parent " + parent + " can't be used (" + why
                + "); it is at the top level instead.");
    }

    flecs::entity SceneDocument::CreateInstanceFrom(const InstanceData& source, uint32_t order, bool attachToParent)
    {
        flecs::entity prefab = RootFor(source.prefab, SwapsOf(source.overrides));
        if (!prefab)
            Warn("Instance " + source.id + ": no prefab has " + (BuiltinPrefabName(source.prefab).empty() ? "GUID " : "the name ")
                + PrefabReference(source.prefab) + (source.prefabPath.empty() ? "" : " (was " + source.prefabPath + ")")
                + "; kept in the scene but not drawn.");

        flecs::entity instance = m_world.CreateInstance(prefab, MakeTransform(source.position, source.rotation, source.scale));

        InstanceInfo info;
        info.id = source.id;
        info.prefab = source.prefab;
        info.order = order;
        info.rotationDegrees = source.rotation;
        instance.set<InstanceInfo>(std::move(info));
        if (m_stage)
            instance.add<Stage>();
        if (!source.name.empty())
            instance.set<Name>({ source.name });

        InstanceDetails details;
        details.overrides = source.overrides;
        details.added = source.added;
        details.removed = source.removed;
        if (!prefab)
            details.prefabPath = source.prefabPath;
        if (!source.extra.empty())
            details.extra = source.extra;
        if (!details.Empty())
            instance.set<InstanceDetails>(std::move(details));
        if (!prefab)
            instance.add<PrefabMissing>();
        if (!source.active)
            instance.add<Inactive>();
        m_instances[source.id] = instance.id();
        if (prefab)
        {
            // Most prefabs are one entity: then there are no parts to make.
            if (const PrefabTree* tree = TreeOf(instance); tree && tree->nodes.size() > 1)
                SyncParts(instance);
            if (instance.has<InstanceDetails>())
                ApplyOverrides(instance);
        }
        if (attachToParent && !source.parent.empty())
            AttachToParent(instance, source.parent);
        return instance;
    }

    std::vector<flecs::entity> SceneDocument::InstancesInOrder() const
    {
        std::vector<std::pair<uint32_t, flecs::entity>> ordered;
        ordered.reserve(m_instances.size());
        for (const auto& [id, entityId] : m_instances)
        {
            flecs::entity instance(m_world.World(), entityId);
            ordered.push_back({ instance.get<InstanceInfo>().order, instance });
        }
        std::sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        std::vector<flecs::entity> instances;
        instances.reserve(ordered.size());
        for (const auto& [order, instance] : ordered)
            instances.push_back(instance);
        return instances;
    }

    SceneFileData SceneDocument::SaveScene() const
    {
        SceneFileData data;
        for (flecs::entity instance : InstancesInOrder())
            data.instances.push_back(DataOf(instance));
        return data;
    }

    InstanceData SceneDocument::DataOf(flecs::entity instance) const
    {
        const InstanceInfo& info = instance.get<InstanceInfo>();
        const InstanceDetails* details = instance.try_get<InstanceDetails>();
        const Transform& transform = instance.get<Transform>();
        InstanceData out;
        out.id = info.id;
        out.prefab = info.prefab;
        if (!BuiltinPrefabName(info.prefab).empty())
            out.prefabPath.clear();   // built-ins have no file
        else if (flecs::entity prefab = Prefab(info.prefab))
            out.prefabPath = prefab.get<PrefabInfo>().path;   // the reading aid catches up on save
        else if (details)
            out.prefabPath = details->prefabPath;
        out.parent = ParentAddress(instance);
        if (instance.owns<Name>())
            out.name = instance.get<Name>().value;
        out.active = !instance.has<Inactive>();
        out.position = transform.position;
        out.rotation = info.rotationDegrees;
        out.scale = transform.scale;
        if (details)
        {
            out.overrides = details->overrides;
            // A swapped nested prefab's path is a reading aid, as on the line itself: caught up on save.
            for (auto& [address, fields] : out.overrides)
                if (!IsComponentAddress(address) && fields.isObject() && fields.isMember("prefab") && fields["prefab"].isString())
                    if (const std::optional<Guid> guid = ParsePrefabReference(fields["prefab"].asString()))
                        if (const auto file = m_files.find(*guid); file != m_files.end() && BuiltinPrefabName(*guid).empty())
                            fields["prefabPath"] = file->second.path;
            out.added = details->added;
            out.removed = details->removed;
            if (!details->extra.isNull())
                out.extra = details->extra;
        }
        return out;
    }

    SceneDocument::Snapshot SceneDocument::TakeSnapshot(flecs::entity instance) const
    {
        return { DataOf(instance), instance.get<InstanceInfo>().order };
    }

    void SceneDocument::RemoveInstance(flecs::entity instance)
    {
        bool hasChildren = instance.has<Parts>();
        if (!hasChildren)
            instance.children([&](flecs::entity) { hasChildren = true; });
        for (flecs::entity line : hasChildren ? Descendants(instance) : std::vector<flecs::entity>())
            m_instances.erase(line.get<InstanceInfo>().id);
        m_instances.erase(instance.get<InstanceInfo>().id);
        m_world.DestroyEntity(instance);   // its parts and the lines below it go with it
        ++m_structureVersion;
        // Not the look version: nothing left needs a render mesh worked out. An instance with its
        // own look (a material of its own) used to bump it, so the viewer worked out every render
        // mesh again to drop the unused one: about a second in the forest each time the game
        // destroyed a coin (2026-10-21). The unused mesh goes at the next rebuild.
    }

    flecs::entity SceneDocument::RestoreInstance(const Snapshot& snapshot)
    {
        if (m_instances.count(snapshot.data.id))
            return {};
        flecs::entity instance = CreateInstanceFrom(snapshot.data, snapshot.order, true);
        m_nextOrder = std::max(m_nextOrder, snapshot.order + 1);
        ++m_structureVersion;
        return instance;
    }

    std::map<std::string, Json::Value> SceneDocument::CarryOverrides(const Guid& from, const Guid& to,
        const std::map<std::string, Json::Value>& overrides, size_t& dropped) const
    {
        dropped = 0;
        std::map<std::string, Json::Value> carried;
        const flecs::entity oldPrefab = Prefab(from);
        const flecs::entity newPrefab = Prefab(to);
        const PrefabInfo* oldInfo = oldPrefab ? oldPrefab.try_get<PrefabInfo>() : nullptr;
        const PrefabInfo* newInfo = newPrefab ? newPrefab.try_get<PrefabInfo>() : nullptr;
        for (const auto& [componentId, fields] : overrides)
        {
            std::string target;
            if (oldInfo && newInfo)
                for (const auto& [type, id] : oldInfo->componentIds)
                    if (id == componentId)
                        if (const auto match = newInfo->componentIds.find(type); match != newInfo->componentIds.end())
                            target = match->second;
            // A component neither engine part knows: kept only if the other prefab has the same ID.
            if (target.empty() && newInfo && newInfo->unknownComponents.isMember(componentId))
                target = componentId;
            if (target.empty())
            {
                ++dropped;   // includes overrides of parts and of the root's own fields
                continue;
            }
            Json::Value& merged = carried[target];
            for (const std::string& field : fields.getMemberNames())
                merged[field] = fields[field];
        }
        return carried;
    }

    bool SceneDocument::MakePrefabFrom(flecs::entity line, const std::string& name, PrefabFileData& out, std::string& error) const
    {
        out = PrefabFileData();
        if (!line || !line.has<InstanceInfo>())
        {
            error = "only an instance placed in the scene can become a prefab (not a part of one)";
            return false;
        }
        const std::vector<flecs::entity> below = Descendants(line);
        auto missing = [&](flecs::entity e) {
            if (!e.has<PrefabMissing>())
                return false;
            error = "instance " + e.get<InstanceInfo>().id + "'s prefab is missing";
            return true;
        };
        if (missing(line))
            return false;
        for (flecs::entity e : below)
            if (missing(e))
                return false;

        const InstanceData data = DataOf(line);
        std::set<std::string> lineIds;
        for (flecs::entity e : below)
            lineIds.insert(e.get<InstanceInfo>().id);
        std::set<std::string> taken;
        PrefabEntityData root;
        do
            root.id = NewEntityId();
        while (lineIds.count(root.id));
        root.name = name;
        if (data.prefab == BuiltinPrefabGuid(kGroupPrefab))
        {
            // A Group: an original prefab; what the Group had added becomes the root's own components.
            const PrefabTree* tree = TreeOf(line);
            for (const auto& [address, components] : data.added)
                if (tree && ResolveEntityKey(*tree, address) == std::optional<std::string>(""))
                    for (const std::string& id : components.getMemberNames())
                        root.components.push_back({ id, components[id] });
        }
        else
        {
            // An instance of a prefab: a variant of it, its changes as the variant's.
            root.prefab = data.prefab;
            root.prefabPath = data.prefabPath;
            root.edits.overrides = data.overrides;
            root.edits.added = data.added;
            root.edits.removed = data.removed;
        }
        out.entities.push_back(root);

        // The lines inside become its children.
        const std::string rootId = out.entities.front().id;
        taken.insert(rootId);
        for (const ComponentData& component : out.entities.front().components)
            taken.insert(component.id);
        LinesToEntities(below, data.id, rootId, taken, out.entities);
        return true;
    }

    bool SceneDocument::FoldIntoPrefab(flecs::entity line, const PrefabFileData& prefab, PrefabFileData& out, std::string& error) const
    {
        out = prefab;
        const PrefabTree* tree = line ? TreeOf(line) : nullptr;
        if (!tree || !line.has<InstanceInfo>())
        {
            error = "there is no instance of the prefab to take the changes from";
            return false;
        }
        const int rootIndex = FindPrefabEntity(out, "");
        if (rootIndex < 0)
        {
            error = "the prefab has no root";
            return false;
        }
        const InstanceData data = DataOf(line);
        auto rootEntity = [&]() -> PrefabEntityData& { return out.entities[size_t(FindPrefabEntity(out, ""))]; };
        // Which of the file's entities an entity address of the instance belongs to, and the rest
        // of the address inside it: one of the prefab's own entities by its ID, else the root (a
        // variant's root holds what its base brings, whose keys are the base's IDs).
        auto resolve = [&](const std::string& key) -> std::pair<int, std::string> {
            if (key.empty() || tree->rootAliases.count(key))
                return { FindPrefabEntity(out, ""), std::string() };
            const auto [first, rest] = SplitFirst(key);
            const int index = FindPrefabEntity(out, first);
            if (index >= 0 && index != FindPrefabEntity(out, ""))
                return { index, rest };
            if (tree->rootAliases.count(first))
                return { FindPrefabEntity(out, ""), rest };
            return { FindPrefabEntity(out, ""), key };
        };
        // The entity of the file owning one of its own components (none: it isn't one of the file's).
        auto owner = [&](const std::string& componentId) -> int {
            for (size_t i = 0; i < out.entities.size(); ++i)
                for (const ComponentData& c : out.entities[i].components)
                    if (c.id == componentId)
                        return int(i);
            return -1;
        };
        auto mergeInto = [](Json::Value& into, const Json::Value& fields) {
            if (!into.isObject())
                into = Json::Value(Json::objectValue);
            for (const std::string& field : fields.getMemberNames())
                into[field] = fields[field];
        };
        auto unresolved = [&](const std::string& what) { error = "couldn't place the change to " + what + " in the prefab"; };

        // Overrides.
        for (const auto& [address, fields] : data.overrides)
        {
            if (IsComponentAddress(address))
            {
                const std::string head = AddressHead(address), id = AddressLast(address);
                if (head.empty())
                {
                    if (const int index = owner(id); index >= 0)
                    {
                        for (ComponentData& c : out.entities[size_t(index)].components)
                            if (c.id == id)
                                mergeInto(c.fields, fields);   // one of the prefab's own components: its value
                        continue;
                    }
                    PrefabEntityData& root = rootEntity();
                    if (!root.IsNested())
                        return unresolved(address), false;
                    mergeInto(root.edits.overrides[address], fields);   // the variant's base's
                    continue;
                }
                const auto [index, rest] = resolve(head);
                PrefabEntityData& entity = out.entities[size_t(index)];
                if (!entity.IsNested())
                    return unresolved(address), false;
                mergeInto(entity.edits.overrides[JoinAddress(rest, id)], fields);   // inside a nested prefab
                continue;
            }
            const auto [index, rest] = resolve(address);
            PrefabEntityData& entity = out.entities[size_t(index)];
            const bool isRoot = index == FindPrefabEntity(out, "");
            if (!rest.empty())
            {
                if (!entity.IsNested())
                    return unresolved(address), false;
                mergeInto(entity.edits.overrides[rest], fields);
                continue;
            }
            if (isRoot)
                continue;   // the root's placement and name are each instance's own
            // One of the prefab's own entities: its placement, active state and name.
            if (fields.isMember("position") && fields["position"].isArray() && fields["position"].size() == 3)
                entity.position = float3(fields["position"][0].asFloat(), fields["position"][1].asFloat(), fields["position"][2].asFloat());
            if (fields.isMember("rotation") && fields["rotation"].isArray() && fields["rotation"].size() == 3)
                entity.rotation = float3(fields["rotation"][0].asFloat(), fields["rotation"][1].asFloat(), fields["rotation"][2].asFloat());
            if (fields.isMember("scale"))
            {
                const Json::Value& s = fields["scale"];
                if (s.isNumeric())
                    entity.scale = float3(s.asFloat());
                else if (s.isArray() && s.size() == 3)
                    entity.scale = float3(s[0].asFloat(), s[1].asFloat(), s[2].asFloat());
            }
            if (fields.isMember("active") && fields["active"].isBool())
                entity.active = fields["active"].asBool();
            if (fields.isMember("name") && fields["name"].isString())
                entity.name = fields["name"].asString();
            if (fields.isMember("prefab") && fields["prefab"].isString() && entity.IsNested())
                if (const std::optional<Guid> swap = ParsePrefabReference(fields["prefab"].asString()); swap && *swap != entity.prefab)
                {
                    entity.prefab = *swap;   // the nested prefab swapped: what was changed in the old one goes (case G)
                    entity.prefabPath = fields.isMember("prefabPath") && fields["prefabPath"].isString() ? fields["prefabPath"].asString() : "";
                    entity.edits = InstanceEdits();
                }
        }
        // Components removed.
        for (const std::string& address : data.removed)
        {
            const std::string head = AddressHead(address), id = AddressLast(address);
            if (head.empty())
            {
                if (const int index = owner(id); index >= 0)
                {
                    std::erase_if(out.entities[size_t(index)].components, [&](const ComponentData& c) { return c.id == id; });
                    continue;
                }
                PrefabEntityData& root = rootEntity();
                if (!root.IsNested())
                    return unresolved(address), false;
                root.edits.removed.push_back(address);
                continue;
            }
            const auto [index, rest] = resolve(head);
            PrefabEntityData& entity = out.entities[size_t(index)];
            if (!entity.IsNested())
                return unresolved(address), false;
            entity.edits.removed.push_back(JoinAddress(rest, id));
        }
        for (PrefabEntityData& entity : out.entities)
        {
            std::sort(entity.edits.removed.begin(), entity.edits.removed.end());
            entity.edits.removed.erase(std::unique(entity.edits.removed.begin(), entity.edits.removed.end()), entity.edits.removed.end());
        }
        // Components added.
        for (const auto& [key, components] : data.added)
        {
            const auto [index, rest] = resolve(key);
            PrefabEntityData& entity = out.entities[size_t(index)];
            if (rest.empty() && !entity.IsNested())
            {
                for (const std::string& id : components.getMemberNames())
                    entity.components.push_back({ id, components[id] });   // after its own, in the Inspector too
                continue;
            }
            if (!entity.IsNested())
                return unresolved(key), false;
            Json::Value& into = entity.edits.added[rest];
            for (const std::string& id : components.getMemberNames())
                into[id] = components[id];
        }
        // Instances placed inside: the prefab's children.
        std::set<std::string> taken;
        for (const PrefabEntityData& entity : out.entities)
        {
            taken.insert(entity.id);
            for (const ComponentData& c : entity.components)
                taken.insert(c.id);
        }
        const std::string rootId = rootEntity().id;   // a copy: the list grows below
        LinesToEntities(Descendants(line), data.id, rootId, taken, out.entities);
        return true;
    }

    bool SceneDocument::IsOrVariantOf(const Guid& guid, const Guid& base) const
    {
        Guid current = guid;
        for (int depth = 0; depth < 64 && !current.IsNull(); ++depth)
        {
            if (current == base)
                return true;
            const auto file = m_files.find(current);
            const PrefabEntityData* root = file != m_files.end() ? file->second.data.Root() : nullptr;
            current = root && root->IsNested() ? root->prefab : Guid();
        }
        return false;
    }

    std::vector<std::string> SceneDocument::PlacesOf(const Guid& outer, const Guid& prefab) const
    {
        std::vector<std::string> places;
        if (IsOrVariantOf(outer, prefab))
            places.push_back("");
        if (const auto tree = m_trees.find(outer); tree != m_trees.end())
            for (const Node& node : tree->second.nodes)
                if (!node.key.empty())
                    if (const PrefabInfo* info = flecs::entity(m_world.World(), node.entity).try_get<PrefabInfo>();
                        info && !info->nestedPrefab.IsNull() && IsOrVariantOf(info->nestedPrefab, prefab))
                        places.push_back(node.key);
        return places;
    }

    size_t SceneDocument::CountDeletedReferences(const Guid& prefab, const PrefabDeletion& deletion, const Guid& outer,
        const InstanceEdits& edits, const std::vector<std::string>& parents) const
    {
        if (deletion.Empty())
            return 0;
        const std::vector<std::string> places = PlacesOf(outer, prefab);
        if (places.empty())
            return 0;
        // Something at or inside one of the deleted entities (or inside a swapped one), wherever the
        // prefab sits: `place`/<entity>[/...].
        auto inEntity = [&](const std::string& key) {
            for (const std::string& place : places)
            {
                for (const std::string& id : deletion.entities)
                {
                    const std::string at = JoinAddress(place, id);
                    if (key == at || key.rfind(at + "/", 0) == 0)
                        return true;
                }
                for (const std::string& id : deletion.swapped)
                    if (key.rfind(JoinAddress(place, id) + "/", 0) == 0)
                        return true;
            }
            return false;
        };
        auto component = [&](const std::string& address) {
            const std::string head = AddressHead(address);
            for (const std::string& place : places)
                if (head == place && deletion.components.count(AddressLast(address)))
                    return true;
            return !head.empty() && inEntity(head);
        };
        size_t count = 0;
        for (const auto& [address, fields] : edits.overrides)
            if (IsComponentAddress(address) ? component(address) : inEntity(address))
                count += std::max<size_t>(1, fields.isObject() ? fields.size() : 1);
        for (const std::string& address : edits.removed)
            count += component(address) ? 1 : 0;
        for (const auto& [key, components] : edits.added)
            if (inEntity(key))
                count += components.size();
        for (const std::string& parent : parents)
            count += inEntity(parent) ? 1 : 0;
        return count;
    }

    void SceneDocument::LinesToEntities(const std::vector<flecs::entity>& lines, const std::string& topId, const std::string& topEntity,
        std::set<std::string>& taken, std::vector<PrefabEntityData>& out) const
    {
        // Their parents' addresses translated: the top line is `topEntity`, another line inside is the
        // entity with its ID (the rest of an address steps into its parts, as the file format
        // allows). An ID the file already uses gets a new one (and what hangs under it follows).
        std::map<std::string, std::string> renamed;
        const Guid group = BuiltinPrefabGuid(kGroupPrefab);
        for (flecs::entity e : lines)
        {
            const InstanceData d = DataOf(e);
            PrefabEntityData entity;
            entity.id = d.id;
            if (taken.count(entity.id))
            {
                do
                    entity.id = NewEntityId();
                while (taken.count(entity.id));
                renamed[d.id] = entity.id;
            }
            taken.insert(entity.id);
            entity.name = d.name;
            const auto [first, rest] = SplitFirst(d.parent);
            const std::string parent = first == topId ? (rest.empty() ? topEntity : rest)
                : JoinAddress(renamed.count(first) ? renamed[first] : first, rest);
            entity.parent = parent;
            entity.position = d.position;
            entity.rotation = d.rotation;
            entity.scale = d.scale;
            entity.active = d.active;
            if (d.prefab == group)
            {
                // A Group inside a prefab is an ordinary entity (Unity's empty GameObject), with what
                // it added as its own components.
                if (entity.name.empty())
                    entity.name = kGroupPrefab;
                const PrefabTree* tree = TreeOf(e);
                for (const auto& [address, components] : d.added)
                    if (tree && ResolveEntityKey(*tree, address) == std::optional<std::string>(""))
                        for (const std::string& id : components.getMemberNames())
                        {
                            std::string componentId = id;
                            while (taken.count(componentId))
                                componentId = NewComponentId(ComponentData{ id }.Type());
                            taken.insert(componentId);
                            entity.components.push_back({ componentId, components[id] });
                        }
            }
            else
            {
                entity.prefab = d.prefab;
                entity.prefabPath = d.prefabPath;
                entity.edits.overrides = d.overrides;
                entity.edits.added = d.added;
                entity.edits.removed = d.removed;
            }
            if (d.extra.isObject())
                entity.extra = d.extra;   // fields this engine doesn't know: kept, as everywhere
            out.push_back(std::move(entity));
        }
    }

    void SceneDocument::SetOrder(flecs::entity instance, uint32_t order)
    {
        instance.get_mut<InstanceInfo>().order = order;
        m_nextOrder = std::max(m_nextOrder, order + 1);
        ++m_structureVersion;   // the Hierarchy's list changes
    }

    std::string SceneDocument::NewInstanceId() const
    {
        std::string id;
        do
            id = NewEntityId();
        while (m_instances.count(id));
        return id;
    }

    flecs::entity SceneDocument::AddInstance(const Guid& prefabGuid, const float3& position, const float3& rotationDegrees,
        const float3& scale, const std::string& parent, const std::string& name)
    {
        InstanceData data;
        data.id = NewInstanceId();
        data.prefab = prefabGuid;
        data.position = position;
        data.rotation = rotationDegrees;
        data.scale = scale;
        data.parent = parent;
        data.name = name;
        flecs::entity instance = CreateInstanceFrom(data, m_nextOrder++, true);
        ++m_structureVersion;
        return instance;
    }

    // ---- Placement, active, name --------------------------------------------------------------------

    SceneDocument::Placement SceneDocument::GetPlacement(flecs::entity entity) const
    {
        if (entity.has<PartOf>())
        {
            const PrefabInfo& node = entity.target(flecs::IsA).get<PrefabInfo>();
            Placement placement{ node.position, node.rotationDegrees, node.scale };
            bool active = true;
            const flecs::entity owner = OwnerOf(entity);
            if (const InstanceDetails* details = owner.try_get<InstanceDetails>())
                if (const auto it = details->overrides.find(node.key); it != details->overrides.end())
                    ApplyEntityFields(it->second, placement.position, placement.rotationDegrees, placement.scale, active, nullptr);
            return placement;
        }
        const Transform& transform = entity.get<Transform>();
        return { transform.position, entity.get<InstanceInfo>().rotationDegrees, transform.scale };
    }

    void SceneDocument::SetPlacement(flecs::entity entity, const Placement& placement)
    {
        if (entity.has<PartOf>())
        {
            // An override on the scene line: only what differs from the prefab.
            const PrefabInfo& node = entity.target(flecs::IsA).get<PrefabInfo>();
            const flecs::entity owner = OwnerOf(entity);
            InstanceDetails& details = owner.ensure<InstanceDetails>();
            Json::Value& fields = details.overrides[node.key];
            fields.removeMember("position");
            fields.removeMember("rotation");
            fields.removeMember("scale");
            if (!all(placement.position == node.position))
                fields["position"] = Float3Json(placement.position);
            if (!all(placement.rotationDegrees == node.rotationDegrees))
                fields["rotation"] = Float3Json(placement.rotationDegrees);
            if (!all(placement.scale == node.scale))
                fields["scale"] = ScaleJson(placement.scale);
            if (fields.empty())
                details.overrides.erase(node.key);
            owner.modified<InstanceDetails>();
            ApplyOverrides(owner);
            return;
        }
        InstanceInfo& info = entity.get_mut<InstanceInfo>();
        Transform transform;
        transform.position = placement.position;
        transform.scale = placement.scale;
        // A move keeps the rotation: no need to work it out from the angles again.
        transform.rotation = all(info.rotationDegrees == placement.rotationDegrees) ? entity.get<Transform>().rotation
                                                                                     : RotationFromEulerDegrees(placement.rotationDegrees);
        info.rotationDegrees = placement.rotationDegrees;
        m_world.SetTransform(entity, transform);
    }

    void SceneDocument::SetActive(flecs::entity entity, bool active)
    {
        if (active == IsActive(entity))
            return;
        if (entity.has<PartOf>())
        {
            const PrefabInfo& node = entity.target(flecs::IsA).get<PrefabInfo>();
            const flecs::entity owner = OwnerOf(entity);
            InstanceDetails& details = owner.ensure<InstanceDetails>();
            Json::Value& fields = details.overrides[node.key];
            if (active == node.active)
                fields.removeMember("active");
            else
                fields["active"] = active;
            if (fields.empty())
                details.overrides.erase(node.key);
            ApplyOverrides(owner);
            return;
        }
        if (active)
            entity.remove<Inactive>();
        else
            entity.add<Inactive>();
        m_world.MarkRenderDirty();   // the GPU instance list leaves it out (or takes it back)
    }

    std::string SceneDocument::NameOf(flecs::entity entity)
    {
        const Name* name = entity.try_get<Name>();   // its own, or its prefab's
        return name ? name->value : std::string();
    }

    void SceneDocument::SetName(flecs::entity entity, const std::string& name)
    {
        if (entity.has<PartOf>())
        {
            const flecs::entity node = entity.target(flecs::IsA);
            const PrefabInfo& info = node.get<PrefabInfo>();
            const flecs::entity owner = OwnerOf(entity);
            InstanceDetails& details = owner.ensure<InstanceDetails>();
            Json::Value& fields = details.overrides[info.key];
            const Name* prefabName = node.try_get<Name>();
            if (name.empty() || (prefabName && prefabName->value == name))
                fields.removeMember("name");
            else
                fields["name"] = name;
            if (fields.empty())
                details.overrides.erase(info.key);
            ApplyOverrides(owner);
            ++m_structureVersion;   // the Hierarchy shows names
            return;
        }
        const flecs::entity prefab = entity.target(flecs::IsA);
        const Name* prefabName = prefab ? prefab.try_get<Name>() : nullptr;
        if (name.empty() || (prefabName && prefabName->value == name))
        {
            if (entity.owns<Name>())
                entity.remove<Name>();
        }
        else
            entity.set<Name>({ name });
        ++m_structureVersion;
    }

    // ---- What an instance changes -------------------------------------------------------------------

    InstanceEdits SceneDocument::GetEdits(flecs::entity line) const
    {
        InstanceEdits edits;
        if (const InstanceDetails* details = line.try_get<InstanceDetails>())
        {
            edits.overrides = details->overrides;
            edits.added = details->added;
            edits.removed = details->removed;
        }
        return edits;
    }

    void SceneDocument::SetEdits(flecs::entity line, const InstanceEdits& edits)
    {
        InstanceDetails& details = line.ensure<InstanceDetails>();
        details.overrides = edits.overrides;
        details.added = edits.added;
        details.removed = edits.removed;
        line.modified<InstanceDetails>();
        RetargetTree(line);   // a nested prefab swapped, or swapped back
        ApplyOverrides(line);
        ++m_structureVersion;   // names and switched-off parts show in the Hierarchy
    }

    std::string SceneDocument::ComponentAddress(flecs::entity entity, const std::string& componentId)
    {
        const flecs::entity node = entity.target(flecs::IsA);
        const PrefabInfo* info = node ? node.try_get<PrefabInfo>() : nullptr;
        return JoinAddress(info ? info->boundary : std::string(), componentId);
    }

    std::string SceneDocument::AddedKey(flecs::entity entity)
    {
        if (entity.has<PartOf>())
            return PartKey(entity);
        const flecs::entity node = entity.target(flecs::IsA);
        const PrefabInfo* info = node ? node.try_get<PrefabInfo>() : nullptr;
        return info ? info->entityId : std::string();
    }

    bool SceneDocument::AddedKeyMatches(flecs::entity entity, const std::string& address)
    {
        if (entity.has<PartOf>())
            return address == PartKey(entity);
        if (address.empty())
            return true;
        const flecs::entity node = entity.target(flecs::IsA);
        const PrefabInfo* info = node ? node.try_get<PrefabInfo>() : nullptr;
        return info && std::find(info->rootAliases.begin(), info->rootAliases.end(), address) != info->rootAliases.end();
    }

    std::optional<std::string> SceneDocument::ResolveEntityKey(const PrefabTree& tree, const std::string& address) const
    {
        if (address.empty() || tree.rootAliases.count(address))
            return std::string();
        if (tree.byKey.count(address))
            return address;
        return std::nullopt;
    }

    std::map<std::string, Json::Value> SceneDocument::AddedComponents(flecs::entity entity)
    {
        std::map<std::string, Json::Value> result;
        const InstanceDetails* details = OwnerOf(entity).try_get<InstanceDetails>();
        if (!details)
            return result;
        for (const auto& [address, components] : details->added)
            if (AddedKeyMatches(entity, address))
                for (const std::string& id : components.getMemberNames())
                    result[id] = components[id];
        return result;
    }

    std::vector<std::string> SceneDocument::AddedComponentOrder(const std::map<std::string, Json::Value>& added)
    {
        std::vector<ComponentData> components;
        for (const auto& [id, fields] : added)
            components.push_back(ComponentData{ id });
        return DefaultComponentOrder(components);
    }

    bool SceneDocument::IsRemoved(flecs::entity entity, const std::string& componentId)
    {
        const InstanceDetails* details = OwnerOf(entity).try_get<InstanceDetails>();
        return details && std::binary_search(details->removed.begin(), details->removed.end(), ComponentAddress(entity, componentId));
    }

    Json::Value SceneDocument::OverrideOf(flecs::entity entity, const std::string& componentId, const std::string& field)
    {
        const InstanceDetails* details = OwnerOf(entity).try_get<InstanceDetails>();
        if (!details)
            return Json::Value();
        const auto fields = details->overrides.find(ComponentAddress(entity, componentId));
        if (fields == details->overrides.end() || !fields->second.isMember(field))
            return Json::Value();
        return fields->second[field];
    }

    static bool CheckValue(const std::string& type, const std::string& field, const Json::Value& value, std::string& error)
    {
        // A mesh of None is allowed (the Inspector's Delete clears a field): nothing is drawn.
        if (type == "StaticMesh" && field == "animated")
        {
            if (value.isBool())
                return true;
            error = "StaticMesh's \"animated\" is true or false";
            return false;
        }
        if (type == "StaticMesh" && (field != "mesh" || !GuidField(value)))
        {
            error = "StaticMesh can override \"mesh\", with a mesh's GUID, and \"animated\", true or false";
            return false;
        }
        if (type == "MaterialSlots" && !GuidField(value))
        {
            error = "a material slot holds a material's GUID or \"\"";
            return false;
        }
        if (const ValueType* valueType = FindValueType(type))
            return CheckValueField(*valueType, field, value, error);
        return true;
    }

    bool SceneDocument::SetOverride(flecs::entity entity, const std::string& componentId, const std::string& field,
        const Json::Value& value, std::string& error)
    {
        const flecs::entity node = entity.target(flecs::IsA);
        if (!node)
        {
            error = "the instance's prefab is missing";
            return false;
        }
        const flecs::entity owner = OwnerOf(entity);
        // A component the instance added: its own value changes.
        if (InstanceDetails* details = owner.try_get_mut<InstanceDetails>())
        {
            for (auto& [address, components] : details->added)
                if (AddedKeyMatches(entity, address) && components.isMember(componentId))
                {
                    const std::string type = ComponentData{ componentId }.Type();
                    if (!CheckValue(type, field, value, error))
                        return false;
                    components[componentId][field] = value;
                    owner.modified<InstanceDetails>();
                    ApplyOverrides(owner);
                    return true;
                }
        }
        const PrefabInfo& prefabInfo = node.get<PrefabInfo>();
        std::string type;
        for (const auto& [t, id] : prefabInfo.componentIds)
            if (id == componentId)
                type = t;
        if (type.empty() && !prefabInfo.unknownComponents.isMember(componentId))
        {
            error = prefabInfo.path + " has no component " + componentId;
            return false;
        }
        if (IsRemoved(entity, componentId))
        {
            error = componentId + " is removed on this instance; restore it first";
            return false;
        }
        if (!CheckValue(type, field, value, error))
            return false;

        InstanceDetails& details = owner.ensure<InstanceDetails>();
        details.overrides[ComponentAddress(entity, componentId)][field] = value;
        owner.modified<InstanceDetails>();
        ApplyOverrides(owner);
        return true;
    }

    void SceneDocument::RevertOverride(flecs::entity entity, const std::string& componentId, const std::string& field)
    {
        const flecs::entity owner = OwnerOf(entity);
        InstanceDetails* details = owner.try_get_mut<InstanceDetails>();
        if (!details)
            return;
        for (auto& [address, components] : details->added)
            if (AddedKeyMatches(entity, address) && components.isMember(componentId))
                {
                    // An added component has no prefab value: clearing a field takes it out.
                    components[componentId].removeMember(field);
                    if (ComponentData{ componentId }.Type() == kStaticMesh)
                        components[componentId]["mesh"] = "";
                    ApplyOverrides(owner);
                    return;
                }
        auto it = details->overrides.find(ComponentAddress(entity, componentId));
        if (it == details->overrides.end())
            return;
        it->second.removeMember(field);
        if (it->second.empty())
            details->overrides.erase(it);
        ApplyOverrides(owner);
    }

    std::string SceneDocument::AddComponent(flecs::entity entity, const std::string& type, std::string& error)
    {
        const flecs::entity node = entity.target(flecs::IsA);
        if (!node)
        {
            error = "the instance's prefab is missing";
            return {};
        }
        if (!KnownType(type))
        {
            error = "there's no component called " + type;
            return {};
        }
        const PrefabInfo& info = node.get<PrefabInfo>();
        if (const auto it = info.componentIds.find(type); it != info.componentIds.end())
        {
            error = IsRemoved(entity, it->second) ? "its prefab's " + type + " is removed here: restore it instead"
                                                   : "it already has " + type;
            return {};
        }
        const std::map<std::string, Json::Value> added = AddedComponents(entity);
        for (const auto& [id, fields] : added)
            if (ComponentData{ id }.Type() == type)
            {
                error = "it already has " + type;
                return {};
            }
        // A new ID no component of this instance's prefab (at any depth) or its additions uses.
        const flecs::entity owner = OwnerOf(entity);
        const PrefabTree* tree = TreeOf(owner);
        std::string id;
        do
            id = NewComponentId(type);
        while (tree && tree->byComponent.count({ info.boundary, id }));

        Json::Value fields(Json::objectValue);
        if (type == kStaticMesh)
            fields["mesh"] = "";
        if (const ValueType* value = FindValueType(type))
            fields = WithDefaults(*value, Json::Value(Json::objectValue));   // every field, written out
        InstanceDetails& details = owner.ensure<InstanceDetails>();
        details.added[AddedKey(entity)][id] = fields;
        owner.modified<InstanceDetails>();
        ApplyOverrides(owner);
        ++m_valuesVersion;   // (the Inspector shows the component list again)
        ++m_structureVersion;   // (the Hierarchy's icon shows its components)
        return id;
    }

    size_t SceneDocument::RemoveComponent(flecs::entity entity, const std::string& componentId)
    {
        const flecs::entity owner = OwnerOf(entity);
        InstanceDetails* details = owner.try_get_mut<InstanceDetails>();
        if (details)
            for (auto it = details->added.begin(); it != details->added.end(); ++it)
                if (AddedKeyMatches(entity, it->first) && it->second.isMember(componentId))
                    {
                        it->second.removeMember(componentId);
                        if (it->second.empty())
                            details->added.erase(it);
                        ApplyOverrides(owner);
                        ++m_valuesVersion;   // (the Inspector shows the component list again)
                        ++m_structureVersion;   // (the Hierarchy's icon shows its components)
                        return 0;
                    }
        const flecs::entity node = entity.target(flecs::IsA);
        const PrefabInfo* info = node ? node.try_get<PrefabInfo>() : nullptr;
        bool known = false;
        if (info)
            for (const auto& [type, id] : info->componentIds)
                known = known || id == componentId;
        if (!known)
            return 0;
        InstanceDetails& d = owner.ensure<InstanceDetails>();
        const std::string address = ComponentAddress(entity, componentId);
        size_t erased = 0;
        if (const auto it = d.overrides.find(address); it != d.overrides.end())
        {
            erased = it->second.size();
            d.overrides.erase(it);
        }
        if (!std::binary_search(d.removed.begin(), d.removed.end(), address))
            d.removed.insert(std::upper_bound(d.removed.begin(), d.removed.end(), address), address);
        owner.modified<InstanceDetails>();
        ApplyOverrides(owner);
        ++m_valuesVersion;
        ++m_structureVersion;   // (the Hierarchy's icon shows its components)
        return erased;
    }

    bool SceneDocument::RestoreComponent(flecs::entity entity, const std::string& componentId)
    {
        const flecs::entity owner = OwnerOf(entity);
        InstanceDetails* details = owner.try_get_mut<InstanceDetails>();
        if (!details)
            return false;
        const std::string address = ComponentAddress(entity, componentId);
        const auto it = std::lower_bound(details->removed.begin(), details->removed.end(), address);
        if (it == details->removed.end() || *it != address)
            return false;
        details->removed.erase(it);
        ApplyOverrides(owner);
        ++m_valuesVersion;
        ++m_structureVersion;   // (the Hierarchy's icon shows its components)
        return true;
    }

    void SceneDocument::ApplyOverrides(flecs::entity line)
    {
        const flecs::entity prefab = line.target(flecs::IsA);
        const PrefabTree* tree = TreeOf(line);
        if (!prefab || !tree)
            return;   // placeholder: its changes are kept as they are until the prefab appears
        const std::string& prefabPath = prefab.get<PrefabInfo>().path;
        InstanceDetails* details = line.try_get_mut<InstanceDetails>();

        // What each entity of the instance changes, by its key in the prefab.
        struct Changes
        {
            std::map<std::string, Json::Value> fields;      // component ID -> overridden fields
            std::set<std::string> removed;
            std::map<std::string, Json::Value> added;       // component ID -> fields
            Json::Value own;                                // its own placement, active, name
        };
        std::unordered_map<std::string, Changes> changes;
        auto componentKey = [&](const std::string& address) -> std::optional<std::string> {
            const auto it = tree->byComponent.find({ AddressHead(address), AddressLast(address) });
            if (it == tree->byComponent.end())
                return std::nullopt;
            return tree->nodes[it->second].key;
        };
        if (details)
        {
            for (auto it = details->overrides.begin(); it != details->overrides.end();)
            {
                const std::string& address = it->first;
                if (IsComponentAddress(address))
                {
                    if (const std::optional<std::string> key = componentKey(address))
                    {
                        changes[*key].fields[AddressLast(address)] = it->second;
                        ++it;
                        continue;
                    }
                }
                else if (const std::optional<std::string> key = ResolveEntityKey(*tree, address); key && !key->empty())
                {
                    changes[*key].own = it->second;
                    ++it;
                    continue;
                }
                // Spec cases F and G: the prefab no longer has it, so the override goes.
                WarnCounted(prefabPath + " no longer has " + address + "; overrides of it on instances were removed");
                it = details->overrides.erase(it);
            }
            for (auto it = details->removed.begin(); it != details->removed.end();)
            {
                if (const std::optional<std::string> key = componentKey(*it))
                {
                    changes[*key].removed.insert(AddressLast(*it));
                    ++it;
                    continue;
                }
                WarnCounted(prefabPath + " no longer has " + *it + "; instances that removed it no longer list it");
                it = details->removed.erase(it);
            }
            for (auto it = details->added.begin(); it != details->added.end();)
            {
                if (const std::optional<std::string> key = ResolveEntityKey(*tree, it->first))
                {
                    for (const std::string& id : it->second.getMemberNames())
                        changes[*key].added[id] = it->second[id];
                    ++it;
                    continue;
                }
                WarnCounted(prefabPath + " no longer has " + it->first + "; components instances added to it were removed");
                it = details->added.erase(it);
            }
        }

        // Nothing left to keep (the last change reverted or dropped): the instance is plain again.
        // (Decided here: giving entities components below moves their data, so `details` would
        // no longer point at it.)
        if (details && details->Empty())
            line.remove<InstanceDetails>();
        else if (details)
            line.modified<InstanceDetails>();
        details = nullptr;

        bool lookChanged = false;
        bool shownChanged = false;
        bool valuesTouched = false;
        for (const auto& [key, entity] : PartsByKey(line))
        {
            const flecs::entity node = entity.target(flecs::IsA);
            if (!node)
                continue;
            const PrefabInfo& info = node.get<PrefabInfo>();
            const auto found = changes.find(key);
            static const Changes none;
            const Changes& c = found != changes.end() ? found->second : none;

            // Static Mesh: removed, overridden, or added.
            std::optional<MeshAsset> mesh;
            const auto meshId = info.componentIds.find(kStaticMesh);
            const bool meshRemoved = meshId != info.componentIds.end() && c.removed.count(meshId->second);
            if (meshRemoved)
                mesh = MeshAsset{ Guid() };   // drawn with nothing
            else if (meshId != info.componentIds.end())
            {
                // (Its mesh, its Animated, or both: the rest as the prefab has it.)
                if (const auto f = c.fields.find(meshId->second); f != c.fields.end())
                {
                    const MeshAsset* prefabs = node.try_get<MeshAsset>();
                    MeshAsset own = prefabs ? *prefabs : MeshAsset{};
                    bool set = false;
                    if (f->second.isMember("mesh"))
                        if (const auto guid = GuidField(f->second["mesh"]))
                        {
                            own.mesh = *guid;   // None too: the instance draws nothing
                            set = true;
                        }
                    if (f->second.isMember("animated") && f->second["animated"].isBool())
                    {
                        own.animated = f->second["animated"].asBool();
                        set = true;
                    }
                    if (set)
                        mesh = own;
                }
            }
            if (meshId == info.componentIds.end() || meshRemoved)
                for (const auto& [id, fields] : c.added)
                    if (ComponentData{ id }.Type() == kStaticMesh)
                    {
                        const auto guid = GuidField(fields["mesh"]);
                        mesh = MeshAsset{ guid ? *guid : Guid(), fields["animated"].isBool() ? fields["animated"].asBool() : true };
                    }

            // Materials: the prefab's, with overrides or additions on top; removed: none of them.
            std::optional<MaterialSlots> slots;
            const auto slotsId = info.componentIds.find(kMaterialSlots);
            const bool slotsRemoved = slotsId != info.componentIds.end() && c.removed.count(slotsId->second);
            auto merge = [](MaterialSlots& into, const Json::Value& fields) {
                for (const std::string& slot : fields.getMemberNames())
                {
                    const auto guid = GuidField(fields[slot]);
                    if (!guid)
                        continue;
                    if (guid->IsNull())
                        into.slots.erase(slot);   // explicitly back to the mesh's own assignment
                    else
                        into.slots[slot] = *guid;
                }
            };
            if (slotsRemoved)
                slots = MaterialSlots{ {}, false };   // hides the prefab's: not drawn
            else if (slotsId != info.componentIds.end())
                if (const auto f = c.fields.find(slotsId->second); f != c.fields.end())
                {
                    MaterialSlots merged;
                    if (const MaterialSlots* base = node.try_get<MaterialSlots>())
                        merged = *base;
                    merge(merged, f->second);
                    slots = merged;
                }
            if (slotsId == info.componentIds.end() || slotsRemoved)
                for (const auto& [id, fields] : c.added)
                    if (ComponentData{ id }.Type() == kMaterialSlots)
                    {
                        MaterialSlots merged;
                        merge(merged, fields);
                        slots = merged;
                    }

            // Value components (Height Fog): the prefab's fields with the instance's on top, an added
            // one's own, or (removed) the prefab's marked as not there. Otherwise the prefab's is
            // inherited as it is.
            for (const ValueType& value : ValueTypes())
            {
                const auto id = info.componentIds.find(value.type);
                const bool removed = id != info.componentIds.end() && c.removed.count(id->second);
                bool set = false;
                if (removed)
                {
                    SetValues(value, entity, info.values.at(value.type), false);
                    set = true;
                }
                else if (id != info.componentIds.end())
                {
                    if (const auto f = c.fields.find(id->second); f != c.fields.end())
                    {
                        Json::Value merged = info.values.at(value.type);
                        for (const std::string& name : f->second.getMemberNames())
                            merged[name] = f->second[name];
                        SetValues(value, entity, WithDefaults(value, merged), true);
                        set = true;
                    }
                }
                if (id == info.componentIds.end() || removed)
                    for (const auto& [addedId, fields] : c.added)
                        if (ComponentData{ addedId }.Type() == value.type)
                        {
                            SetValues(value, entity, WithDefaults(value, fields), true);
                            set = true;
                        }
                // Owned but not set this time: an added one since removed is taken off (2026-10-16, the
                // Inspector kept showing it until reselected). But one the prefab has, on a type each
                // instance keeps its own copy of (a Particle Emitter: its own playing state), goes back
                // to the prefab's values: taking it off lost a placed flame's fire when its light was
                // overridden (found 2026-11-09, with the game UI's components).
                bool dropped = false;
                if (!set && value.owns(entity))
                {
                    flecs::world world = entity.world();
                    const flecs::entity_t component = EngineComponentId(world, value);
                    const bool inherits = component && ecs_has_pair(world.c_ptr(), component, EcsOnInstantiate, EcsInherit);
                    if (id != info.componentIds.end() && component && !inherits)   // (a project's components are shared)
                    {
                        SetValues(value, entity, info.values.at(value.type), true);
                        set = true;
                    }
                    else
                    {
                        value.remove(entity);
                        dropped = true;
                    }
                }
                valuesTouched = valuesTouched || set || dropped || id != info.componentIds.end();
            }

            if (mesh)
            {
                if (!entity.owns<MeshAsset>() || !(entity.get<MeshAsset>().mesh == mesh->mesh) || entity.get<MeshAsset>().animated != mesh->animated)
                    lookChanged = true;
                entity.set<MeshAsset>(*mesh);
            }
            else if (entity.owns<MeshAsset>())
            {
                entity.remove<MeshAsset>();
                lookChanged = true;
            }
            if (slots)
            {
                if (!entity.owns<MaterialSlots>() || entity.get<MaterialSlots>().slots != slots->slots
                    || entity.get<MaterialSlots>().present != slots->present)
                    lookChanged = true;
                entity.set<MaterialSlots>(*slots);
            }
            else if (entity.owns<MaterialSlots>())
            {
                entity.remove<MaterialSlots>();
                lookChanged = true;
            }

            // A part's own fields: placement, active, name (a scene line's are its own anyway).
            if (key.empty())
                continue;
            float3 position = info.position, rotation = info.rotationDegrees, scale = info.scale;
            bool active = info.active;
            std::string name;
            if (!c.own.isNull())
                ApplyEntityFields(c.own, position, rotation, scale, active, &name);
            const Transform transform = MakeTransform(position, rotation, scale);
            if (!SameTransform(entity.get<Transform>(), transform))
                m_world.SetTransform(entity, transform);
            if (active == entity.has<Inactive>())
            {
                if (active)
                    entity.remove<Inactive>();
                else
                    entity.add<Inactive>();
                shownChanged = true;
            }
            if (!name.empty())
            {
                if (!entity.owns<Name>() || entity.get<Name>().value != name)
                    shownChanged = true;
                entity.set<Name>({ name });
            }
            else if (entity.owns<Name>())
            {
                entity.remove<Name>();
                shownChanged = true;
            }
        }
        if (shownChanged)
            ++m_structureVersion;
        // A changed look means new render meshes (the viewer works them out again); switching
        // parts on or off changes what's drawn. Moving a part alone needs neither.
        if (lookChanged || shownChanged)
            m_world.MarkRenderDirty();
        if (lookChanged)
            ++m_lookVersion;
        if (valuesTouched)
            ++m_valuesVersion;
    }

    void SceneDocument::RebuildAll()
    {
        std::vector<Guid> all;
        all.reserve(m_files.size());
        for (const auto& [guid, file] : m_files)
            all.push_back(guid);
        UpdatePrefabs(all);
        // (Every line, built-in prefabs' too: a Group's added components aren't in any file.)
        for (const auto& [id, entity] : m_instances)
        {
            const flecs::entity line(m_world.World(), entity);
            if (line.is_alive())
                ApplyOverrides(line);
        }
        ++m_valuesVersion;
    }

    void SceneDocument::ReapplyThemes()
    {
        // Prefabs' own entities (matched with prefabs and switched-off ones), then the scene's lines
        // whose components have links (theirs or their prefab's, merged with an override).
        flecs::world& world = m_world.World();
        std::vector<flecs::entity> marked;
        world.query_builder<>().with<UsesTheme>().query_flags(EcsQueryMatchPrefab | EcsQueryMatchDisabled).build().run([&](flecs::iter& it) {
            while (it.next())
                for (const auto i : it)
                    marked.push_back(it.entity(i));
        });
        std::unordered_set<flecs::entity_t> mine, lines;
        for (const auto& [id, entity] : m_instances)
            mine.insert(entity);
        for (const flecs::entity entity : marked)
        {
            if (entity.has(flecs::Prefab))
            {
                if (const PrefabInfo* info = entity.try_get<PrefabInfo>())
                    for (const auto& [type, fields] : info->values)
                        if (const ValueType* value = FindValueType(type); value && ThemableType(*value))
                            SetValues(*value, entity, fields, true);
                continue;
            }
            const flecs::entity line = OwnerOf(entity);
            if (line && mine.count(line.id()) && lines.insert(line.id()).second)
                ApplyOverrides(line);
        }
        // (Lines that only inherit their prefab's linked values follow it as they share them.)
        m_world.MarkRenderDirty();
        ++m_valuesVersion;
    }

    std::vector<std::string> SceneDocument::TakeWarnings()
    {
        for (const auto& [message, count] : m_counted)
            m_warnings.push_back(message + (count > 1 ? " (" + std::to_string(count) + " times)." : "."));
        m_counted.clear();
        return std::exchange(m_warnings, {});
    }
}
