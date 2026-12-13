// RayEngine - turning a project's cameras and lights to decision 0017's +Z front.
// Copyright (c) 2026 RayEngine contributors.

#include "scene/FrontFix.h"

#include <cmath>
#include <optional>

using namespace donut::math;

namespace ray
{
    namespace
    {
        // A built-in prefab: one entity ("00000000"), nothing on it that faces.
        const PrefabFileData& BuiltinPrefab()
        {
            static const PrefabFileData builtin = [] {
                PrefabFileData data;
                PrefabEntityData root;
                root.id = "00000000";
                data.entities.push_back(root);
                return data;
            }();
            return builtin;
        }

        const PrefabFileData* Find(const Guid& prefab, const PrefabLookup& lookup)
        {
            if (!BuiltinPrefabName(prefab).empty())
                return &BuiltinPrefab();
            return lookup ? lookup(prefab) : nullptr;
        }

        const PrefabEntityData* EntityById(const PrefabFileData& prefab, const std::string& id)
        {
            for (const PrefabEntityData& entity : prefab.entities)
                if (entity.id == id)
                    return &entity;
            return nullptr;
        }

        // Components added at one address ({ "Type#tag": { fields } }): whether one faces forward.
        bool AddsFacing(const Json::Value& components)
        {
            if (!components.isObject())
                return false;
            for (const std::string& id : components.getMemberNames())
                if (FacesForward(id.substr(0, id.find('#'))))
                    return true;
            return false;
        }

        bool AddedFacing(const std::map<std::string, Json::Value>& added, const std::string& address)
        {
            const auto found = added.find(address);
            return found != added.end() && AddsFacing(found->second);
        }

        bool FacesAt(const Guid& prefab, const std::string& address, const PrefabLookup& lookup, int depth);

        // Whether an entity of a prefab file has something that faces forward: its own components, or
        // (nested) its prefab's root's and what this file adds there.
        bool EntityFaces(const PrefabEntityData& entity, const PrefabLookup& lookup, int depth)
        {
            if (!entity.IsNested())
            {
                for (const ComponentData& component : entity.components)
                    if (FacesForward(component.Type()))
                        return true;
                return false;
            }
            const PrefabFileData* nested = Find(entity.prefab, lookup);
            const PrefabEntityData* root = nested ? nested->Root() : nullptr;
            return FacesAt(entity.prefab, "", lookup, depth + 1) || AddedFacing(entity.edits.added, "")
                || (root && AddedFacing(entity.edits.added, root->id));
        }

        // Whether the entity at `address` in a prefab ("" its root; "<id>/<id>" into a nested one)
        // has something that faces forward.
        bool FacesAt(const Guid& prefab, const std::string& address, const PrefabLookup& lookup, int depth)
        {
            if (depth > 16)
                return false;   // (a prefab nesting itself: no answer)
            const PrefabFileData* data = Find(prefab, lookup);
            if (!data)
                return false;
            const size_t slash = address.find('/');
            const std::string head = address.substr(0, slash);
            const PrefabEntityData* entity = head.empty() ? data->Root() : EntityById(*data, head);
            if (!entity)
                return false;
            if (slash == std::string::npos)
                return EntityFaces(*entity, lookup, depth);
            if (!entity->IsNested())
                return false;
            const std::string rest = address.substr(slash + 1);
            return FacesAt(entity->prefab, rest, lookup, depth + 1) || AddedFacing(entity->edits.added, rest);
        }

        // The turn written for the entity at `address` in a prefab (its own, or an override of a
        // nested one's); none for a root (its turn is where it's placed).
        std::optional<float3> RotationAt(const Guid& prefab, const std::string& address, const PrefabLookup& lookup, int depth)
        {
            const PrefabFileData* data = Find(prefab, lookup);
            if (!data || depth > 16 || address.empty())
                return std::nullopt;
            const size_t slash = address.find('/');
            const PrefabEntityData* entity = EntityById(*data, address.substr(0, slash));
            if (!entity || entity == data->Root())
                return std::nullopt;
            if (slash == std::string::npos)
                return entity->rotation;
            if (!entity->IsNested())
                return std::nullopt;
            const std::string rest = address.substr(slash + 1);
            if (const auto found = entity->edits.overrides.find(rest); found != entity->edits.overrides.end())
            {
                const Json::Value& r = found->second["rotation"];
                if (r.isArray() && r.size() == 3)
                    return float3(r[0].asFloat(), r[1].asFloat(), r[2].asFloat());
            }
            return RotationAt(entity->prefab, rest, lookup, depth + 1);
        }

        Json::Value Degrees(const float3& d)
        {
            Json::Value out(Json::arrayValue);
            out.append(double(d.x));
            out.append(double(d.y));
            out.append(double(d.z));
            return out;
        }

        // What an instance of `prefab` changes inside it: overrides of turns of what faces forward
        // turned; a Camera (or light) added to an entity inside that didn't face, given that entity's
        // turn, turned. The instance's root is the caller's (its placement).
        bool TurnEdits(std::map<std::string, Json::Value>& overrides, const std::map<std::string, Json::Value>& added, const Guid& prefab,
            const PrefabLookup& lookup, const std::string& owner, std::vector<std::string>& turned)
        {
            const PrefabFileData* data = Find(prefab, lookup);
            const PrefabEntityData* root = data ? data->Root() : nullptr;
            auto isRoot = [&](const std::string& address) { return address.empty() || (root && address == root->id); };
            bool changed = false;
            for (auto& [address, fields] : overrides)
            {
                if (isRoot(address) || IsComponentAddress(address) || !fields.isObject())
                    continue;
                const Json::Value& r = fields["rotation"];
                if (!r.isArray() || r.size() != 3)
                    continue;
                if (!FacesAt(prefab, address, lookup, 0) && !AddedFacing(added, address))
                    continue;
                fields["rotation"] = Degrees(TurnHalfRoundDegrees(float3(r[0].asFloat(), r[1].asFloat(), r[2].asFloat())));
                turned.push_back(owner + " (" + address + ")");
                changed = true;
            }
            for (const auto& [address, components] : added)
            {
                if (isRoot(address) || !AddsFacing(components) || FacesAt(prefab, address, lookup, 0))
                    continue;
                if (const auto found = overrides.find(address); found != overrides.end() && found->second["rotation"].isArray())
                    continue;   // (turned above)
                const std::optional<float3> base = RotationAt(prefab, address, lookup, 0);
                if (!base)
                    continue;
                overrides[address]["rotation"] = Degrees(TurnHalfRoundDegrees(*base));
                turned.push_back(owner + " (" + address + ")");
                changed = true;
            }
            return changed;
        }
    }

    float3 TurnHalfRoundDegrees(const float3& degrees)
    {
        float y = std::fmod(degrees.y + 180.f, 360.f);   // (into -180 to 180, 180 rather than -180)
        if (y > 180.f)
            y -= 360.f;
        if (y <= -180.f)
            y += 360.f;
        auto clean = [](float v) { return v == 0.f ? 0.f : v; };   // (no -0 in files)
        return float3(clean(-degrees.x), clean(y), clean(-degrees.z));
    }

    bool FacesForward(const std::string& componentType)
    {
        return componentType == "Camera" || componentType == "DirectionalLight" || componentType == "SpotLight";
    }

    bool TurnPrefabToFrontPlusZ(PrefabFileData& prefab, const PrefabLookup& lookup, std::vector<std::string>& turned)
    {
        bool changed = false;
        const PrefabEntityData* root = prefab.Root();
        for (PrefabEntityData& entity : prefab.entities)
        {
            const std::string name = entity.name.empty() ? entity.id : entity.name;
            if (&entity != root && EntityFaces(entity, lookup, 0))
            {
                entity.rotation = TurnHalfRoundDegrees(entity.rotation);
                turned.push_back(name);
                changed = true;
            }
            if (entity.IsNested())
                changed = TurnEdits(entity.edits.overrides, entity.edits.added, entity.prefab, lookup, name, turned) || changed;
        }
        return changed;
    }

    bool TurnSceneToFrontPlusZ(SceneFileData& scene, const PrefabLookup& lookup, std::vector<std::string>& turned)
    {
        bool changed = false;
        for (InstanceData& instance : scene.instances)
        {
            const PrefabFileData* data = Find(instance.prefab, lookup);
            const PrefabEntityData* root = data ? data->Root() : nullptr;
            const std::string name = !instance.name.empty() ? instance.name : root && !root->name.empty() ? root->name : instance.id;
            if (FacesAt(instance.prefab, "", lookup, 0) || AddedFacing(instance.added, "") || (root && AddedFacing(instance.added, root->id)))
            {
                instance.rotation = TurnHalfRoundDegrees(instance.rotation);
                turned.push_back(name);
                changed = true;
            }
            changed = TurnEdits(instance.overrides, instance.added, instance.prefab, lookup, name, turned) || changed;
        }
        return changed;
    }
}
