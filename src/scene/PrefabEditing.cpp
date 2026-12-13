// RayEngine - edits of a prefab file's own structure (prefab edit mode).
// Copyright (c) 2026 RayEngine contributors.

#include "scene/PrefabEditing.h"

#include <algorithm>
#include <map>

using namespace donut::math;

namespace ray
{
    namespace
    {
        // The entity an address in the file hangs under: its first part ("5e7a91c0/c93d0a5f" hangs
        // under the nested entity 5e7a91c0).
        std::string FirstPart(const std::string& address)
        {
            const size_t slash = address.find('/');
            return slash == std::string::npos ? address : address.substr(0, slash);
        }

        // The entity and everything parented under it, parents first.
        std::vector<std::string> Subtree(const PrefabFileData& prefab, const std::string& id)
        {
            std::vector<std::string> ids = { id };
            for (size_t i = 0; i < ids.size(); ++i)
                for (const PrefabEntityData& entity : prefab.entities)
                    if (!entity.parent.empty() && FirstPart(entity.parent) == ids[i]
                        && std::find(ids.begin(), ids.end(), entity.id) == ids.end())
                        ids.push_back(entity.id);
            return ids;
        }

        std::set<std::string> AllIds(const PrefabFileData& prefab)
        {
            std::set<std::string> ids;
            for (const PrefabEntityData& entity : prefab.entities)
            {
                ids.insert(entity.id);
                for (const ComponentData& component : entity.components)
                    ids.insert(component.id);
            }
            return ids;
        }
    }

    PrefabDeletion DiffPrefabs(const PrefabFileData& before, const PrefabFileData& after)
    {
        PrefabDeletion deletion;
        std::map<std::string, const PrefabEntityData*> now;
        std::set<std::string> components;
        for (const PrefabEntityData& entity : after.entities)
        {
            now[entity.id] = &entity;
            for (const ComponentData& component : entity.components)
                components.insert(component.id);
        }
        for (const PrefabEntityData& entity : before.entities)
        {
            const auto still = now.find(entity.id);
            if (still == now.end())
                deletion.entities.insert(entity.id);
            else if (entity.IsNested() && still->second->prefab != entity.prefab)
                deletion.swapped.insert(entity.id);
            for (const ComponentData& component : entity.components)
                if (!components.count(component.id))
                    deletion.components.insert(component.id);
        }
        return deletion;
    }

    int FindPrefabEntity(const PrefabFileData& prefab, const std::string& id)
    {
        for (size_t i = 0; i < prefab.entities.size(); ++i)
            if (id.empty() ? &prefab.entities[i] == prefab.Root() : prefab.entities[i].id == id)
                return int(i);
        return -1;
    }

    bool DeletePrefabEntity(PrefabFileData& prefab, const std::string& id, std::string& error)
    {
        const int index = FindPrefabEntity(prefab, id);
        if (index < 0)
        {
            error = "the prefab has no entity " + id;
            return false;
        }
        if (&prefab.entities[size_t(index)] == prefab.Root())
        {
            error = "the root can't be deleted (delete the prefab in the Explorer instead)";
            return false;
        }
        const std::vector<std::string> gone = Subtree(prefab, id);
        std::erase_if(prefab.entities,
            [&](const PrefabEntityData& entity) { return std::find(gone.begin(), gone.end(), entity.id) != gone.end(); });
        return true;
    }

    bool ReparentPrefabEntity(PrefabFileData& prefab, const std::string& id, const std::string& parent, const float3& position,
        const float3& rotation, const float3& scale, std::string& error)
    {
        const int index = FindPrefabEntity(prefab, id);
        if (index < 0)
        {
            error = "the prefab has no entity " + id;
            return false;
        }
        const PrefabEntityData* root = prefab.Root();
        if (&prefab.entities[size_t(index)] == root)
        {
            error = "the root can't move inside the prefab";
            return false;
        }
        const std::string target = parent.empty() ? root->id : parent;
        const std::vector<std::string> under = Subtree(prefab, id);
        if (std::find(under.begin(), under.end(), FirstPart(target)) != under.end())
        {
            error = "it can't go inside itself";
            return false;
        }
        if (FindPrefabEntity(prefab, FirstPart(target)) < 0)
        {
            error = "the prefab has no entity " + FirstPart(target);
            return false;
        }
        PrefabEntityData& entity = prefab.entities[size_t(index)];
        entity.parent = target;
        entity.position = position;
        entity.rotation = rotation;
        entity.scale = scale;
        // Kept after its new parent in the file (parents before children reads naturally).
        PrefabEntityData moved = std::move(entity);
        prefab.entities.erase(prefab.entities.begin() + index);
        const int parentIndex = FindPrefabEntity(prefab, FirstPart(target));
        size_t at = size_t(parentIndex) + 1;
        const std::vector<std::string> siblingsAndBelow = Subtree(prefab, FirstPart(target));
        while (at < prefab.entities.size()
            && std::find(siblingsAndBelow.begin(), siblingsAndBelow.end(), prefab.entities[at].id) != siblingsAndBelow.end())
            ++at;
        prefab.entities.insert(prefab.entities.begin() + at, std::move(moved));
        return true;
    }

    std::string DuplicatePrefabEntity(PrefabFileData& prefab, const std::string& id, std::string& error)
    {
        const int index = FindPrefabEntity(prefab, id);
        if (index < 0)
        {
            error = "the prefab has no entity " + id;
            return {};
        }
        if (&prefab.entities[size_t(index)] == prefab.Root())
        {
            error = "the root can't be duplicated inside its own prefab";
            return {};
        }
        std::set<std::string> taken = AllIds(prefab);
        std::map<std::string, std::string> renamed;
        const std::vector<std::string> copied = Subtree(prefab, id);
        for (const std::string& old : copied)
        {
            std::string fresh;
            do
                fresh = NewEntityId();
            while (taken.count(fresh));
            taken.insert(fresh);
            renamed[old] = fresh;
        }
        // The copies, in the same order, right after the last of the originals.
        std::vector<PrefabEntityData> copies;
        for (const std::string& old : copied)
        {
            PrefabEntityData copy = prefab.entities[size_t(FindPrefabEntity(prefab, old))];
            copy.id = renamed[old];
            const std::string first = FirstPart(copy.parent);
            if (renamed.count(first) && old != id)
                copy.parent = renamed[first] + copy.parent.substr(first.size());
            for (ComponentData& component : copy.components)
            {
                std::string fresh;
                do
                    fresh = NewComponentId(component.Type());
                while (taken.count(fresh));
                taken.insert(fresh);
                component.id = fresh;
            }
            copies.push_back(std::move(copy));
        }
        size_t at = 0;
        for (size_t i = 0; i < prefab.entities.size(); ++i)
            if (std::find(copied.begin(), copied.end(), prefab.entities[i].id) != copied.end())
                at = i + 1;
        prefab.entities.insert(prefab.entities.begin() + at, copies.begin(), copies.end());
        return renamed[id];
    }

    bool OrderPrefabComponents(PrefabFileData& prefab, const std::string& id, const std::vector<std::string>& order, std::string& error)
    {
        const int index = FindPrefabEntity(prefab, id);
        if (index < 0)
        {
            error = "the prefab has no entity " + id;
            return false;
        }
        PrefabEntityData& entity = prefab.entities[size_t(index)];
        if (entity.IsNested())
        {
            error = "a nested prefab's components are ordered in its own prefab";
            return false;
        }
        OrderComponents(entity.components, order);
        return true;
    }
}
