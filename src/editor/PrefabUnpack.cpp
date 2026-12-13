// RayEngine - Unpack Prefab's new scene lines (PrefabUnpack.h).
// Copyright (c) 2026 RayEngine contributors.

#include "editor/PrefabUnpack.h"

#include <set>
#include <unordered_map>

namespace ray
{
    bool UnpackLines(const SceneDocument::Snapshot& was, const std::vector<SceneDocument::Snapshot>& inside, const PrefabFileData& folded,
        const std::string& name, uint32_t nextOrder, const std::function<std::string()>& newId, UnpackedLines& out, std::string& error)
    {
        // The root: the same line (its ID, place, parent and order), an Empty with its components, or
        // (a variant) an instance of its base with the variant's changes.
        const PrefabEntityData* root = nullptr;
        for (const PrefabEntityData& entity : folded.entities)
            if (entity.parent.empty())
                root = &entity;
        if (!root)
        {
            error = "its prefab's file has no root";
            return false;
        }
        SceneDocument::Snapshot& top = out.top;
        top = was;
        top.data.overrides.clear();
        top.data.added.clear();
        top.data.removed.clear();
        if (top.data.name.empty())
            top.data.name = name;
        if (root->IsNested())
        {
            top.data.prefab = root->prefab;
            top.data.prefabPath = std::string();
            top.data.overrides = root->edits.overrides;
            top.data.added = root->edits.added;
            top.data.removed = root->edits.removed;
        }
        else
        {
            top.data.prefab = BuiltinPrefabGuid(kGroupPrefab);
            top.data.prefabPath.clear();
            Json::Value components(Json::objectValue);
            for (const ComponentData& component : root->components)
                components[component.id] = component.fields;
            if (!components.empty())
                top.data.added["00000000"] = components;   // (the Empty's own entity)
        }

        // An address in the prefab's file ("<entity>[/...]") as a scene line's parent: its entity's new
        // line, or inside the root's base (a variant's) under the root line.
        std::unordered_map<std::string, std::string> lineOf = { { root->id, was.data.id } };
        auto parentOf = [&](const std::string& address) {
            const size_t slash = address.find('/');
            const std::string first = address.substr(0, slash), rest = slash == std::string::npos ? "" : address.substr(slash + 1);
            const auto found = lineOf.find(first);
            if (found == lineOf.end())
                return was.data.id + "/" + address;
            return rest.empty() ? found->second : found->second + "/" + rest;
        };

        // The prefab's other objects, as scene lines: parents first (a file lists them by ID).
        std::vector<SceneDocument::Snapshot>& lines = out.below;
        lines.clear();
        // (Folding takes in the lines placed inside the instance too, under their own IDs: they stay the
        // lines they are, below, not objects made again.)
        std::set<std::string> insideIds;
        for (const SceneDocument::Snapshot& line : inside)
            insideIds.insert(line.data.id);
        std::vector<const PrefabEntityData*> waiting;
        for (const PrefabEntityData& entity : folded.entities)
            if (&entity != root && !insideIds.count(entity.id))
            {
                waiting.push_back(&entity);
                lineOf[entity.id] = newId();
            }
        uint32_t order = nextOrder;
        std::set<std::string> placed = { root->id };
        while (!waiting.empty())
        {
            bool progressed = false;
            for (auto it = waiting.begin(); it != waiting.end();)
            {
                const PrefabEntityData& entity = **it;
                const std::string parentEntity = entity.parent.substr(0, entity.parent.find('/'));
                if (!placed.count(parentEntity) && lineOf.count(parentEntity))
                {
                    ++it;
                    continue;
                }
                SceneDocument::Snapshot made;
                made.order = order++;
                made.data.id = lineOf[entity.id];
                made.data.parent = parentOf(entity.parent);
                made.data.name = entity.name;
                made.data.active = entity.active;
                made.data.position = entity.position;
                made.data.rotation = entity.rotation;
                made.data.scale = entity.scale;
                if (entity.IsNested())
                {
                    made.data.prefab = entity.prefab;
                    made.data.prefabPath = std::string();
                    made.data.overrides = entity.edits.overrides;
                    made.data.added = entity.edits.added;
                    made.data.removed = entity.edits.removed;
                }
                else
                {
                    made.data.prefab = BuiltinPrefabGuid(kGroupPrefab);
                    Json::Value components(Json::objectValue);
                    for (const ComponentData& component : entity.components)
                        components[component.id] = component.fields;
                    if (!components.empty())
                        made.data.added["00000000"] = components;
                }
                lines.push_back(std::move(made));
                placed.insert(entity.id);
                it = waiting.erase(it);
                progressed = true;
            }
            if (!progressed)
            {
                error = "its prefab's objects hang from each other in a loop";
                return false;
            }
        }
        // What was placed inside the instance: where it was, its parent's address now pointing at the
        // line that object became.
        for (SceneDocument::Snapshot moved : inside)
        {
            const std::string& parent = moved.data.parent;
            if (parent.rfind(was.data.id + "/", 0) == 0)
                moved.data.parent = parentOf(parent.substr(was.data.id.size() + 1));
            lines.push_back(std::move(moved));
        }
        return true;
    }
}
