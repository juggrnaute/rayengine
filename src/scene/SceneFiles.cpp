// RayEngine - prefab and scene file formats.
// Copyright (c) 2026 RayEngine contributors.

#include "scene/SceneFiles.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <random>
#include <set>

using namespace donut::math;

namespace ray
{
    std::string ComponentData::Type() const
    {
        const size_t hash = id.find('#');
        return hash == std::string::npos ? id : id.substr(0, hash);
    }

    const PrefabEntityData* PrefabFileData::Root() const
    {
        for (const PrefabEntityData& entity : entities)
            if (entity.parent.empty())
                return &entity;
        return nullptr;
    }

    // ---- Addresses --------------------------------------------------------------------------------

    std::string JoinAddress(const std::string& a, const std::string& b)
    {
        if (a.empty())
            return b;
        if (b.empty())
            return a;
        return a + "/" + b;
    }

    std::string AddressLast(const std::string& address)
    {
        const size_t slash = address.rfind('/');
        return slash == std::string::npos ? address : address.substr(slash + 1);
    }

    std::string AddressHead(const std::string& address)
    {
        const size_t slash = address.rfind('/');
        return slash == std::string::npos ? std::string() : address.substr(0, slash);
    }

    // ---- Built-in prefabs -----------------------------------------------------------------------

    static std::map<Guid, std::string>& BuiltinNames()
    {
        static std::map<Guid, std::string> names;
        return names;
    }

    Guid BuiltinPrefabGuid(const std::string& name)
    {
        // The high half zero (a random GUID is never that), the low half a hash of the name.
        uint64_t hash = 0xcbf29ce484222325ull;
        for (unsigned char c : name)
            hash = (hash ^ c) * 0x100000001b3ull;
        const Guid guid{ 0, hash | 1 };
        BuiltinNames()[guid] = name;   // so files write it back by name
        return guid;
    }

    std::string BuiltinPrefabName(const Guid& guid)
    {
        if (guid.high != 0)
            return {};
        const auto it = BuiltinNames().find(guid);
        return it != BuiltinNames().end() ? it->second : std::string();
    }

    std::string PrefabReference(const Guid& guid)
    {
        const std::string builtin = BuiltinPrefabName(guid);
        return builtin.empty() ? guid.ToString() : kBuiltinPrefix + builtin;
    }

    std::optional<Guid> ParsePrefabReference(const std::string& text)
    {
        const std::string prefix = kBuiltinPrefix;
        if (text.rfind(prefix, 0) == 0)
        {
            const std::string name = text.substr(prefix.size());
            if (name.empty())
                return std::nullopt;
            // Remembered, so a name this engine doesn't define is written back as it was read.
            return BuiltinPrefabGuid(name);
        }
        return Guid::Parse(text);
    }

    // ---- IDs ------------------------------------------------------------------------------------

    static std::string RandomHex(int digits)
    {
        static std::mt19937 generator(std::random_device{}());
        static const char hex[] = "0123456789abcdef";
        std::string text;
        for (int i = 0; i < digits; ++i)
            text += hex[generator() & 15];
        return text;
    }

    std::string NewEntityId() { return RandomHex(8); }
    std::string NewComponentId(const std::string& type) { return type + "#" + RandomHex(4); }

    // ---- Writing --------------------------------------------------------------------------------

    static std::string FormatNumber(double value)
    {
        if (value == 0.0 || !std::isfinite(value))
            return "0";   // also turns -0 into 0
        char text[32];
        std::snprintf(text, sizeof(text), "%.6g", value);
        return text;
    }

    static std::string Quote(const std::string& text)
    {
        return Json::valueToQuotedString(text.c_str());
    }

    std::string FormatJsonLine(const Json::Value& value)
    {
        switch (value.type())
        {
        case Json::nullValue: return "null";
        case Json::booleanValue: return value.asBool() ? "true" : "false";
        case Json::intValue:
        case Json::uintValue:
        case Json::realValue: return FormatNumber(value.asDouble());
        case Json::stringValue: return Quote(value.asString());
        case Json::arrayValue:
        {
            if (value.empty())
                return "[]";
            std::string text = "[ ";
            for (Json::ArrayIndex i = 0; i < value.size(); ++i)
                text += (i ? ", " : "") + FormatJsonLine(value[i]);
            return text + " ]";
        }
        case Json::objectValue:
        {
            if (value.empty())
                return "{}";
            std::string text = "{ ";
            bool first = true;
            for (const std::string& key : value.getMemberNames())
            {
                text += (first ? "" : ", ") + Quote(key) + " : " + FormatJsonLine(value[key]);
                first = false;
            }
            return text + " }";
        }
        }
        return "null";
    }

    static Json::Value Vector(const float3& v)
    {
        Json::Value array(Json::arrayValue);
        array.append(v.x);
        array.append(v.y);
        array.append(v.z);
        return array;
    }

    // `"key" : value` pairs in a fixed order, then the extras alphabetically.
    using Fields = std::vector<std::pair<std::string, std::string>>;
    static void AppendExtras(Fields& fields, const Json::Value& extra, const std::set<std::string>& known)
    {
        for (const std::string& key : extra.getMemberNames())
            if (!known.count(key))
                fields.push_back({ key, FormatJsonLine(extra[key]) });
    }

    static std::string JoinLine(const Fields& fields)
    {
        std::string text = "{ ";
        for (size_t i = 0; i < fields.size(); ++i)
            text += (i ? ", " : "") + Quote(fields[i].first) + " : " + fields[i].second;
        return text + " }";
    }

    static const std::set<std::string> kFileKeys = { "type", "version", "entities", "instances" };
    static const std::set<std::string> kEntityKeys = { "id", "name", "parent", "prefab", "prefabPath", "active", "position", "rotation",
        "scale", "overrides", "added", "removed", "components", "componentOrder" };

    std::vector<std::string> DefaultComponentOrder(const std::vector<ComponentData>& components)
    {
        auto rank = [](const ComponentData& c) { return c.Type() == "StaticMesh" ? 0 : c.Type() == "MaterialSlots" ? 1 : 2; };
        std::vector<const ComponentData*> sorted;
        for (const ComponentData& c : components)
            sorted.push_back(&c);
        std::stable_sort(sorted.begin(), sorted.end(), [&](const ComponentData* a, const ComponentData* b) {
            return rank(*a) != rank(*b) ? rank(*a) < rank(*b) : a->id < b->id;
        });
        std::vector<std::string> ids;
        for (const ComponentData* c : sorted)
            ids.push_back(c->id);
        return ids;
    }

    void OrderComponents(std::vector<ComponentData>& components, const std::vector<std::string>& order)
    {
        const std::vector<std::string> fallback = DefaultComponentOrder(components);
        auto position = [&](const std::string& id) {
            const auto it = std::find(order.begin(), order.end(), id);
            if (it != order.end())
                return size_t(it - order.begin());
            return order.size() + size_t(std::find(fallback.begin(), fallback.end(), id) - fallback.begin());
        };
        std::stable_sort(components.begin(), components.end(),
            [&](const ComponentData& a, const ComponentData& b) { return position(a.id) < position(b.id); });
    }
    static const std::set<std::string> kInstanceKeys = { "id", "prefab", "prefabPath", "parent", "name", "active", "position",
        "rotation", "scale", "overrides", "added", "removed" };

    static Json::Value ObjectOf(const std::map<std::string, Json::Value>& map)
    {
        Json::Value object(Json::objectValue);
        for (const auto& [key, value] : map)
            object[key] = value;
        return object;
    }

    static Json::Value ListOf(const std::vector<std::string>& list)
    {
        Json::Value array(Json::arrayValue);
        for (const std::string& item : list)
            array.append(item);
        return array;
    }

    // Placement fields at their defaults are left out: no rotation, scale 1 (one number when uniform).
    static void PlacementFields(Fields& fields, const float3& position, const float3& rotation, const float3& scale, bool alwaysPosition)
    {
        if (alwaysPosition || any(position != float3(0.f)))
            fields.push_back({ "position", FormatJsonLine(Vector(position)) });
        if (any(rotation != float3(0.f)))
            fields.push_back({ "rotation", FormatJsonLine(Vector(rotation)) });
        if (scale.x == scale.y && scale.y == scale.z)
        {
            if (scale.x != 1.f)
                fields.push_back({ "scale", FormatNumber(scale.x) });
        }
        else
            fields.push_back({ "scale", FormatJsonLine(Vector(scale)) });
    }

    static void EditFields(Fields& fields, const std::map<std::string, Json::Value>& overrides,
        const std::map<std::string, Json::Value>& added, const std::vector<std::string>& removed)
    {
        if (!overrides.empty())
            fields.push_back({ "overrides", FormatJsonLine(ObjectOf(overrides)) });
        if (!added.empty())
            fields.push_back({ "added", FormatJsonLine(ObjectOf(added)) });
        if (!removed.empty())
            fields.push_back({ "removed", FormatJsonLine(ListOf(removed)) });
    }

    // Uses anything a version 1 engine wouldn't understand.
    static bool NeedsVersion2(const PrefabFileData& prefab)
    {
        for (const PrefabEntityData& entity : prefab.entities)
            if (entity.IsNested() || !entity.edits.Empty() || !entity.parent.empty() || !entity.active)
                return true;
        return false;
    }

    static bool NeedsVersion2(const SceneFileData& scene)
    {
        for (const InstanceData& instance : scene.instances)
        {
            if (!instance.parent.empty() || !instance.added.empty() || !instance.removed.empty()
                || !BuiltinPrefabName(instance.prefab).empty())
                return true;
            for (const auto& [address, fields] : instance.overrides)
                if (address.find('/') != std::string::npos || !IsComponentAddress(address))
                    return true;
        }
        return false;
    }

    std::string FormatPrefabFile(const PrefabFileData& prefab)
    {
        std::string text = "{\n  \"type\" : \"prefab\",\n  \"version\" : " + std::to_string(NeedsVersion2(prefab) ? 2 : 1) + ",\n";
        for (const std::string& key : prefab.extra.getMemberNames())
            if (!kFileKeys.count(key))
                text += "  " + Quote(key) + " : " + FormatJsonLine(prefab.extra[key]) + ",\n";
        text += "  \"entities\" : [\n";
        for (size_t e = 0; e < prefab.entities.size(); ++e)
        {
            const PrefabEntityData& entity = prefab.entities[e];
            // One "key" : value per line, in a fixed order; values at their defaults left out.
            Fields fields;
            fields.push_back({ "id", Quote(entity.id) });
            if (!entity.IsNested() || !entity.name.empty())
                fields.push_back({ "name", Quote(entity.name) });
            if (!entity.parent.empty())
                fields.push_back({ "parent", Quote(entity.parent) });
            if (entity.IsNested())
            {
                fields.push_back({ "prefab", Quote(PrefabReference(entity.prefab)) });
                if (!entity.prefabPath.empty())
                    fields.push_back({ "prefabPath", Quote(entity.prefabPath) });
            }
            if (!entity.active)
                fields.push_back({ "active", "false" });
            if (!entity.parent.empty())
                PlacementFields(fields, entity.position, entity.rotation, entity.scale, false);
            EditFields(fields, entity.edits.overrides, entity.edits.added, entity.edits.removed);
            std::vector<std::string> order;
            for (const ComponentData& component : entity.components)
                order.push_back(component.id);
            if (order != DefaultComponentOrder(entity.components))
            {
                Json::Value list(Json::arrayValue);
                for (const std::string& id : order)
                    list.append(id);
                fields.push_back({ "componentOrder", FormatJsonLine(list) });
            }
            for (const std::string& key : entity.extra.getMemberNames())
                if (!kEntityKeys.count(key))
                    fields.push_back({ key, FormatJsonLine(entity.extra[key]) });

            text += "    {\n";
            for (const auto& [key, value] : fields)
                text += "      " + Quote(key) + " : " + value + ",\n";
            // An ordinary entity always lists its components (as before); a nested prefab instance
            // has none of its own (what it adds is in "added").
            if (!entity.IsNested() || !entity.components.empty())
            {
                text += "      \"components\" : {";
                if (entity.components.empty())
                    text += "}\n";
                else
                {
                    text += "\n";
                    // Sorted by ID, whatever the order (that's "componentOrder"): stable diffs.
                    std::vector<const ComponentData*> lines;
                    for (const ComponentData& component : entity.components)
                        lines.push_back(&component);
                    std::sort(lines.begin(), lines.end(), [](const ComponentData* a, const ComponentData* b) { return a->id < b->id; });
                    for (size_t c = 0; c < lines.size(); ++c)
                        text += "        " + Quote(lines[c]->id) + " : " + FormatJsonLine(lines[c]->fields)
                            + (c + 1 < lines.size() ? ",\n" : "\n");
                    text += "      }\n";
                }
            }
            else
            {
                text.erase(text.size() - 2);   // no trailing comma after the last field
                text += "\n";
            }
            text += std::string("    }") + (e + 1 < prefab.entities.size() ? ",\n" : "\n");
        }
        return text + "  ]\n}\n";
    }

    std::string FormatSceneFile(const SceneFileData& scene)
    {
        std::string text = "{\n  \"type\" : \"scene\",\n  \"version\" : " + std::to_string(NeedsVersion2(scene) ? 2 : 1) + ",\n";
        for (const std::string& key : scene.extra.getMemberNames())
            if (!kFileKeys.count(key))
                text += "  " + Quote(key) + " : " + FormatJsonLine(scene.extra[key]) + ",\n";
        text += "  \"instances\" : [";
        if (scene.instances.empty())
            return text + "]\n}\n";
        text += "\n";
        for (size_t i = 0; i < scene.instances.size(); ++i)
        {
            const InstanceData& instance = scene.instances[i];
            Fields fields;
            fields.push_back({ "id", Quote(instance.id) });
            fields.push_back({ "prefab", Quote(PrefabReference(instance.prefab)) });
            if (!instance.prefabPath.empty())
                fields.push_back({ "prefabPath", Quote(instance.prefabPath) });
            if (!instance.parent.empty())
                fields.push_back({ "parent", Quote(instance.parent) });
            if (!instance.name.empty())
                fields.push_back({ "name", Quote(instance.name) });
            if (!instance.active)
                fields.push_back({ "active", "false" });
            PlacementFields(fields, instance.position, instance.rotation, instance.scale, true);
            EditFields(fields, instance.overrides, instance.added, instance.removed);
            AppendExtras(fields, instance.extra, kInstanceKeys);
            text += "    " + JoinLine(fields) + (i + 1 < scene.instances.size() ? ",\n" : "\n");
        }
        return text + "  ]\n}\n";
    }

    // ---- Reading --------------------------------------------------------------------------------

    static bool ParseJson(const std::string& text, Json::Value& root, std::string& error)
    {
        Json::CharReaderBuilder builder;
        std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
        std::string parseError;
        if (!reader->parse(text.data(), text.data() + text.size(), &root, &parseError) || !root.isObject())
        {
            error = "not valid JSON (an unresolved git merge conflict?): " + parseError;
            return false;
        }
        return true;
    }

    static bool CheckHeader(const Json::Value& root, const char* type, int version, std::string& error)
    {
        if (!root["type"].isString() || root["type"].asString() != type)
        {
            error = std::string("\"type\" should be \"") + type + "\"";
            return false;
        }
        if (!root["version"].isInt() || root["version"].asInt() < 1)
        {
            error = "\"version\" is missing";
            return false;
        }
        if (root["version"].asInt() > version)
        {
            error = "made by a newer engine version (" + std::to_string(root["version"].asInt()) + ")";
            return false;
        }
        return true;
    }

    static bool ReadVector(const Json::Value& value, float3& out, bool allowScalar)
    {
        if (allowScalar && value.isNumeric())
        {
            out = float3(value.asFloat());
            return true;
        }
        if (!value.isArray() || value.size() != 3)
            return false;
        for (Json::ArrayIndex i = 0; i < 3; ++i)
            if (!value[i].isNumeric())
                return false;
        out = float3(value[0].asFloat(), value[1].asFloat(), value[2].asFloat());
        return true;
    }

    static Json::Value Extras(const Json::Value& object, const std::set<std::string>& known)
    {
        Json::Value extra(Json::objectValue);
        for (const std::string& key : object.getMemberNames())
            if (!known.count(key))
                extra[key] = object[key];
        return extra;
    }

    // "overrides", "added" and "removed" of a scene line or a nested prefab entity.
    static bool ReadEdits(const Json::Value& value, const std::string& where, std::map<std::string, Json::Value>& overrides,
        std::map<std::string, Json::Value>& added, std::vector<std::string>& removed, std::string& error)
    {
        const Json::Value& o = value["overrides"];
        if (!o.isNull() && !o.isObject())
        {
            error = where + ": \"overrides\" should be { \"<address>\" : { field : value } }";
            return false;
        }
        for (const std::string& address : o.getMemberNames())
        {
            if (!o[address].isObject())
            {
                error = where + ": override \"" + address + "\" should hold { field : value }";
                return false;
            }
            if (!o[address].empty())
                overrides[address] = o[address];
        }
        const Json::Value& a = value["added"];
        if (!a.isNull() && !a.isObject())
        {
            error = where + ": \"added\" should be { \"<entity>\" : { \"Type#tag\" : { fields } } }";
            return false;
        }
        for (const std::string& entity : a.getMemberNames())
        {
            const Json::Value& components = a[entity];
            bool good = components.isObject();
            for (const std::string& id : good ? components.getMemberNames() : std::vector<std::string>())
                good = good && id.find('#') != std::string::npos && id.front() != '#' && components[id].isObject();
            if (!good)
            {
                error = where + ": \"added\" on \"" + entity + "\" should be { \"Type#tag\" : { fields } }";
                return false;
            }
            if (!components.empty())
                added[entity] = components;
        }
        const Json::Value& r = value["removed"];
        if (!r.isNull() && !r.isArray())
        {
            error = where + ": \"removed\" should be a list of component addresses";
            return false;
        }
        for (Json::ArrayIndex i = 0; i < r.size(); ++i)
        {
            if (!r[i].isString() || !IsComponentAddress(r[i].asString()))
            {
                error = where + ": \"removed\" should list component addresses (\"Type#tag\")";
                return false;
            }
            removed.push_back(r[i].asString());
        }
        std::sort(removed.begin(), removed.end());
        removed.erase(std::unique(removed.begin(), removed.end()), removed.end());
        return true;
    }

    static bool ReadPlacement(const Json::Value& value, float3& position, float3& rotation, float3& scale)
    {
        return !((value.isMember("position") && !ReadVector(value["position"], position, false))
            || (value.isMember("rotation") && !ReadVector(value["rotation"], rotation, false))
            || (value.isMember("scale") && !ReadVector(value["scale"], scale, true)));
    }

    bool ParsePrefabFile(const std::string& text, PrefabFileData& prefab, std::string& error)
    {
        Json::Value root;
        if (!ParseJson(text, root, error) || !CheckHeader(root, "prefab", kPrefabVersion, error))
            return false;
        if (!root["entities"].isArray() || root["entities"].empty())
        {
            error = "\"entities\" should list at least the root entity";
            return false;
        }

        PrefabFileData result;
        result.extra = Extras(root, kFileKeys);
        std::set<std::string> componentIds;
        std::set<std::string> entityIds;
        for (Json::ArrayIndex e = 0; e < root["entities"].size(); ++e)
        {
            const Json::Value& value = root["entities"][e];
            const std::string where = "entity " + std::to_string(e + 1);
            if (!value.isObject() || !value["id"].isString() || value["id"].asString().empty())
            {
                error = where + " has no \"id\"";
                return false;
            }
            PrefabEntityData entity;
            entity.id = value["id"].asString();
            if (!entityIds.insert(entity.id).second)
            {
                error = where + ": entity ID \"" + entity.id + "\" is used twice; each entity needs its own";
                return false;
            }
            const std::string named = where + " (" + entity.id + ")";
            if (value.isMember("prefab"))
            {
                const std::optional<Guid> nested = value["prefab"].isString() ? ParsePrefabReference(value["prefab"].asString()) : std::nullopt;
                if (!nested || nested->IsNull())
                {
                    error = named + ": \"prefab\" should be the nested prefab's GUID (from its .meta file)";
                    return false;
                }
                entity.prefab = *nested;
                entity.prefabPath = value["prefabPath"].isString() ? value["prefabPath"].asString() : "";
            }
            entity.name = value["name"].isString() ? value["name"].asString() : entity.IsNested() ? "" : entity.id;
            entity.parent = value["parent"].isString() ? value["parent"].asString() : "";
            if (value.isMember("active") && !value["active"].isBool())
            {
                error = named + ": \"active\" should be true or false";
                return false;
            }
            entity.active = value.get("active", true).asBool();
            if (!ReadPlacement(value, entity.position, entity.rotation, entity.scale))
            {
                error = named + ": position and rotation should be [ x, y, z ]; scale a number or [ x, y, z ]";
                return false;
            }
            if (!ReadEdits(value, named, entity.edits.overrides, entity.edits.added, entity.edits.removed, error))
                return false;
            entity.extra = Extras(value, kEntityKeys);
            const Json::Value& components = value["components"];
            if (!components.isNull() && !components.isObject())
            {
                error = where + " (" + entity.id + "): \"components\" should be { \"Type#tag\" : { fields } }";
                return false;
            }
            for (const std::string& id : components.getMemberNames())
            {
                if (id.find('#') == std::string::npos || id.front() == '#' || !components[id].isObject())
                {
                    error = where + " (" + entity.id + "): component \"" + id + "\" should be named \"Type#tag\" and hold { fields }";
                    return false;
                }
                if (!componentIds.insert(id).second)
                {
                    error = "component ID \"" + id + "\" is used twice; each component needs its own";
                    return false;
                }
                entity.components.push_back({ id, components[id] });
            }
            std::vector<std::string> order;
            const Json::Value& listed = value["componentOrder"];
            if (listed.isArray())
                for (const Json::Value& id : listed)
                    if (id.isString())
                        order.push_back(id.asString());
            OrderComponents(entity.components, order);
            result.entities.push_back(std::move(entity));
        }
        if (!result.Root())
        {
            error = "no root entity (one without a \"parent\")";
            return false;
        }
        prefab = std::move(result);
        return true;
    }

    bool ParseSceneFile(const std::string& text, SceneFileData& scene, std::string& error)
    {
        Json::Value root;
        if (!ParseJson(text, root, error) || !CheckHeader(root, "scene", kSceneVersion, error))
            return false;
        const Json::Value& instances = root["instances"];
        if (!instances.isNull() && !instances.isArray())
        {
            error = "\"instances\" should be a list";
            return false;
        }

        SceneFileData result;
        result.extra = Extras(root, kFileKeys);
        std::set<std::string> ids;
        for (Json::ArrayIndex i = 0; i < instances.size(); ++i)
        {
            const Json::Value& value = instances[i];
            const std::string where = "instance " + std::to_string(i + 1);
            if (!value.isObject() || !value["id"].isString() || value["id"].asString().empty())
            {
                error = where + " has no \"id\"";
                return false;
            }
            InstanceData instance;
            instance.id = value["id"].asString();
            const std::string named = where + " (" + instance.id + ")";
            if (!ids.insert(instance.id).second)
            {
                error = named + ": the ID is used twice in this scene";
                return false;
            }
            const std::optional<Guid> prefab = value["prefab"].isString() ? ParsePrefabReference(value["prefab"].asString()) : std::nullopt;
            if (!prefab)
            {
                error = named + ": \"prefab\" should be the prefab's GUID (from its .meta file)";
                return false;
            }
            instance.prefab = *prefab;
            instance.prefabPath = value["prefabPath"].isString() ? value["prefabPath"].asString() : "";
            if (value.isMember("parent") && (!value["parent"].isString() || value["parent"].asString().empty()))
            {
                error = named + ": \"parent\" should be another instance's ID (or an address inside it)";
                return false;
            }
            instance.parent = value["parent"].isString() ? value["parent"].asString() : "";
            instance.name = value["name"].isString() ? value["name"].asString() : "";
            if (value.isMember("active") && !value["active"].isBool())
            {
                error = named + ": \"active\" should be true or false";
                return false;
            }
            instance.active = value.get("active", true).asBool();
            if (!ReadPlacement(value, instance.position, instance.rotation, instance.scale))
            {
                error = named + ": position and rotation should be [ x, y, z ]; scale a number or [ x, y, z ]";
                return false;
            }
            if (!ReadEdits(value, named, instance.overrides, instance.added, instance.removed, error))
                return false;
            instance.extra = Extras(value, kInstanceKeys);
            result.instances.push_back(std::move(instance));
        }
        scene = std::move(result);
        return true;
    }
}
