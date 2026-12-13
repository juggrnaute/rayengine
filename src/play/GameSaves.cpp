// RayEngine - saving and loading the game (ray::Save, RAY_SAVED, the Saved component): what each object's
// saved fields hold, what was destroyed or spawned, and how each scene visited was left, kept by scene while
// playing and written to a slot on Save::Write (docs/plans/save-load.md; 2026-11-22: "chosen saves.
// only the stuff in RAY_SAVED").
//
// A save, as JSON (fields by name, so a struct can change and old saves still load):
//   { "format": "RayEngine save", "version": 1, "written": <seconds>, "scene": "<GUID>",
//     "gameData": { "Progress": { "coins": 3 } },
//     "kept": [ { "prefab": "<GUID>", "parts": { "": { "Manager": { ... }, "transform": { ... } } } } ],
//     "scenes": { "<GUID>": { "objects": { "<address>": { "Health": { "current": 40 }, "transform": { ... } } },
//                             "destroyed": [ "<address>" ],
//                             "spawned": [ { "prefab": "<GUID>", "under": "<address>", "transform": { ... },
//                                            "parts": { "<part key>": { ... } } } ] } } }

#include "play/GameRuntime.h"

#include "scene/SceneWorld.h"

#include <donut/core/log.h>
#include "play/ProjectComponents.h"
#include "project/AssetMeta.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <ctime>

using namespace donut;
using namespace donut::math;

namespace ray
{
    namespace fs = std::filesystem;

    namespace
    {
        constexpr const char* kFormat = "RayEngine save";
        constexpr int kVersion = 1;
        constexpr const char* kExtension = ".save";

        Json::Value Vector(const float* v, int n)
        {
            Json::Value out(Json::arrayValue);
            for (int i = 0; i < n; ++i)
                out.append(v[i]);
            return out;
        }

        void ReadVector(const Json::Value& value, float* v, int n)
        {
            if (value.isArray() && int(value.size()) == n)
                for (int i = 0; i < n; ++i)
                    v[i] = value[Json::ArrayIndex(i)].isNumeric() ? value[Json::ArrayIndex(i)].asFloat() : v[i];
        }

        Json::Value TransformJson(const Transform& t)
        {
            Json::Value out(Json::objectValue);
            out["position"] = Vector(&t.position.x, 3);
            const float q[4] = { t.rotation.x, t.rotation.y, t.rotation.z, t.rotation.w };
            out["rotation"] = Vector(q, 4);
            out["scale"] = Vector(&t.scale.x, 3);
            return out;
        }

        Transform TransformFrom(const Json::Value& value, Transform t)
        {
            ReadVector(value["position"], &t.position.x, 3);
            float q[4] = { t.rotation.x, t.rotation.y, t.rotation.z, t.rotation.w };
            ReadVector(value["rotation"], q, 4);
            t.rotation = quat(q[3], q[0], q[1], q[2]);
            ReadVector(value["scale"], &t.scale.x, 3);
            return t;
        }

        // A slot's name, checked: letters, digits, spaces, - and _ (a file name on every system).
        bool SlotOk(const char* slot, std::string& name)
        {
            name = slot ? slot : "";
            if (name.empty() || name.size() > 60)
                return false;
            for (const char c : name)
                if (!std::isalnum(static_cast<unsigned char>(c)) && c != ' ' && c != '-' && c != '_')
                    return false;
            return name.front() != ' ' && name.back() != ' ';
        }

        bool ReadSave(const fs::path& file, Json::Value& out, std::string& error)
        {
            std::string text;
            if (!ReadTextFile(file, text))
            {
                error = "it can't be read";
                return false;
            }
            Json::CharReaderBuilder builder;
            std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
            if (!reader->parse(text.data(), text.data() + text.size(), &out, &error) || !out.isObject() || out["format"].asString() != kFormat)
            {
                error = "it isn't a save the engine wrote";
                return false;
            }
            if (out["version"].asInt() > kVersion)
            {
                error = "a newer version of the game wrote it";
                return false;
            }
            return true;
        }
    }

    // ---- An object's state ----

    Json::Value GameRuntime::ObjectState(flecs::entity entity) const
    {
        Json::Value out(Json::objectValue);
        flecs::world_t* w = m_world->World().c_ptr();
        for (const ProjectComponent& component : ProjectComponents())
        {
            if (component.retired || component.saved.empty())
                continue;
            const flecs::entity_t id = ProjectComponentId(w, component.name);
            if (!id || !ecs_has_id(w, entity.id(), id))
                continue;
            const auto* bytes = static_cast<const uint8_t*>(ecs_get_id(w, entity.id(), id));
            if (!bytes)
                continue;
            Json::Value fields(Json::objectValue);
            for (const ProjectComponent::Field& field : component.saved)
            {
                if (field.type == detail::FieldType::Object)
                {
                    // An object: where it is in the scene (its ID is new each run). One spawned isn't kept.
                    uint64_t object = 0;
                    std::memcpy(&object, bytes + field.offset, sizeof object);
                    const flecs::entity target = object ? flecs::entity(m_world->World(), flecs::entity_t(object)) : flecs::entity();
                    fields[field.name] = target && target.is_alive() && !m_spawned.count(SceneDocument::OwnerOf(target).id())
                        ? m_document->AddressOf(target) : std::string();
                    continue;
                }
                fields[field.name] = ReadProjectField(field, bytes);
            }
            out[component.name] = fields;
        }
        if (const Saved* saved = entity.try_get<Saved>(); saved && saved->present && saved->position)
            out["transform"] = TransformJson(entity.get<Transform>());
        return out;
    }

    void GameRuntime::SetObjectState(flecs::entity entity, const Json::Value& state)
    {
        if (!entity || !entity.is_alive() || !state.isObject())
            return;
        flecs::world_t* w = m_world->World().c_ptr();
        for (const std::string& name : state.getMemberNames())
        {
            if (name == "transform")
            {
                m_world->SetTransform(entity, TransformFrom(state[name], entity.get<Transform>()), true);
                Touch(entity);
                continue;
            }
            // (A component the code no longer has, or no longer saves: skipped.)
            const ProjectComponent* component = FindProjectComponent(name);
            const flecs::entity_t id = component ? ProjectComponentId(w, name) : 0;
            if (!id || !ecs_has_id(w, entity.id(), id) || ecs_get_type_info(w, id) == nullptr
                || size_t(ecs_get_type_info(w, id)->size) != component->size)
                continue;
            std::vector<uint8_t> bytes(component->size);
            std::memcpy(bytes.data(), ecs_get_id(w, entity.id(), id), bytes.size());
            const Json::Value& fields = state[name];
            for (const ProjectComponent::Field& field : component->saved)
            {
                if (!fields.isMember(field.name))
                    continue;   // (a field added since: its value as it is)
                if (field.type == detail::FieldType::Object)
                {
                    const std::string address = fields[field.name].asString();
                    const flecs::entity target = address.empty() ? flecs::entity() : m_document->Find(address);
                    const uint64_t object = target ? uint64_t(target.id()) : 0;
                    std::memcpy(bytes.data() + field.offset, &object, sizeof object);
                    continue;
                }
                WriteProjectField(field, fields[field.name], bytes.data());
            }
            ecs_set_id(w, entity.id(), id, bytes.size(), bytes.data());
            Touch(entity);
        }
    }

    // ---- A scene ----

    std::vector<flecs::entity> GameRuntime::SavedEntities() const
    {
        // Every object in the scene with a component that has RAY_SAVED fields, or a Saved component.
        flecs::world_t* w = m_world->World().c_ptr();
        std::vector<flecs::entity_t> ids;
        for (const ProjectComponent& component : ProjectComponents())
            if (!component.retired && !component.saved.empty())
                if (const flecs::entity_t id = ProjectComponentId(w, component.name))
                    ids.push_back(id);
        ids.push_back(m_world->World().component<Saved>().id());
        const flecs::entity_t stage = m_world->World().component<Stage>().id();
        std::unordered_set<flecs::entity_t> seen;
        std::vector<flecs::entity> out;
        for (const flecs::entity_t id : ids)
        {
            ecs_query_desc_t desc = {};
            desc.terms[0].id = id;
            desc.terms[0].inout = EcsInOutNone;
            desc.terms[1].id = stage;
            desc.terms[1].oper = EcsNot;
            ecs_query_t* query = ecs_query_init(w, &desc);
            ecs_iter_t it = ecs_query_iter(w, query);
            while (ecs_query_next(&it))
                for (int32_t i = 0; i < it.count; ++i)
                    if (seen.insert(it.entities[i]).second)
                        out.emplace_back(m_world->World(), it.entities[i]);
            ecs_query_fini(query);
        }
        return out;
    }

    Json::Value GameRuntime::CaptureScene() const
    {
        Json::Value scene(Json::objectValue);
        Json::Value objects(Json::objectValue), destroyed(Json::arrayValue), spawned(Json::arrayValue);
        auto remembered = [](flecs::entity e) {
            const Saved* saved = e.try_get<Saved>();
            return !saved || !saved->present || saved->rememberWhenLeft;
        };
        auto partsOf = [&](flecs::entity line) {
            std::vector<flecs::entity> parts = { line };
            if (const Parts* list = line.try_get<Parts>())
                for (flecs::entity_t part : list->list)
                    if (const flecs::entity p(m_world->World(), part); p.is_alive())
                        parts.push_back(p);
            return parts;
        };
        const std::unordered_set<flecs::entity_t> kept(m_kept.begin(), m_kept.end());
        // Placed objects (and their parts) with something to keep: found by what they have, not by looking at
        // every object (20,000 objects with nothing to save: 18 ms looked at one by one).
        for (const flecs::entity& e : SavedEntities())
        {
            const flecs::entity line = SceneDocument::OwnerOf(e);
            if (!line || m_spawned.count(line.id()) || !line.has<InstanceInfo>() || !remembered(e))
                continue;
            if (Json::Value state = ObjectState(e); !state.empty())
                objects[m_document->AddressOf(e)] = std::move(state);
        }
        // Destroyed placed objects stay destroyed (a group's first line is the one destroyed).
        for (const std::vector<SceneDocument::Snapshot>& group : m_destroyed)
            if (!group.empty() && !m_destroyedForgotten.count(group.front().data.id))
                destroyed.append(group.front().data.id);
        // Spawned objects with something to keep (saved fields, or a Saved component) are made again.
        std::vector<flecs::entity_t> spawnedNow(m_spawned.begin(), m_spawned.end());
        std::sort(spawnedNow.begin(), spawnedNow.end());   // (in the order made)
        for (const flecs::entity_t id : spawnedNow)
        {
            const flecs::entity line(m_world->World(), id);
            if (!line.is_alive() || kept.count(id))
                continue;
            const InstanceInfo* info = line.try_get<InstanceInfo>();
            if (!info || info->prefab.IsNull() || !remembered(line))
                continue;
            Json::Value parts(Json::objectValue);
            bool keep = line.has<Saved>();
            for (const flecs::entity& e : partsOf(line))
                if (Json::Value state = ObjectState(e); !state.empty())
                {
                    parts[e == line ? std::string() : SceneDocument::PartKey(e)] = std::move(state);
                    keep = true;
                }
            if (!keep)
                continue;   // (a bullet, a puff of smoke: gone with the scene)
            Json::Value made(Json::objectValue);
            made["prefab"] = info->prefab.ToString();
            made["transform"] = TransformJson(line.get<Transform>());
            const flecs::entity parent = line.parent();
            if (parent && parent.has<InstanceInfo>() && !m_spawned.count(parent.id()))
                made["under"] = m_document->AddressOf(parent);
            else if (parent && parent.has<InstanceInfo>())
                continue;   // (under another spawned object: not kept)
            made["parts"] = parts;
            spawned.append(made);
        }
        scene["objects"] = objects;
        scene["destroyed"] = destroyed;
        scene["spawned"] = spawned;
        return scene;
    }

    void GameRuntime::RememberScene()
    {
        if (!m_document || !m_world || !m_sceneIdNow)
            return;
        const Guid scene = m_sceneIdNow();
        if (scene.IsNull())
            return;
        if (std::exchange(m_forgetPlaying, false))
            m_sceneMemory.erase(scene.ToString());   // (Save::ForgetThisScene: as built on the next visit)
        else
            m_sceneMemory[scene.ToString()] = CaptureScene();
    }

    void GameRuntime::PutBackRemembered()
    {
        // A save being loaded: its game data and always-loaded objects (made afresh by SpawnKept: the save's
        // values put in), and from now on its scenes.
        if (m_loading)
        {
            const Json::Value save = std::move(*m_loading);
            m_loading.reset();
            const Json::Value& data = save["gameData"];
            for (const std::string& name : data.getMemberNames())
            {
                const ProjectComponent* component = FindProjectComponent(name);
                uint8_t* bytes = component ? static_cast<uint8_t*>(GameData(name)) : nullptr;
                if (!bytes)
                    continue;
                for (const ProjectComponent::Field& field : component->saved)
                    if (data[name].isMember(field.name) && field.type != detail::FieldType::Object)
                        WriteProjectField(field, data[name][field.name], bytes);
            }
            // Always-loaded objects, matched by prefab in order (two of one prefab: the first to the first).
            const std::vector<flecs::entity> kept = KeptObjects();
            std::vector<bool> used(kept.size(), false);
            for (const Json::Value& was : save["kept"])
                for (size_t i = 0; i < kept.size(); ++i)
                {
                    const InstanceInfo* info = kept[i].try_get<InstanceInfo>();
                    if (used[i] || !info || info->prefab.ToString() != was["prefab"].asString())
                        continue;
                    used[i] = true;
                    for (const std::string& key : was["parts"].getMemberNames())
                        SetObjectState(key.empty() ? kept[i] : m_document->Find(m_document->AddressOf(kept[i]) + "/" + key), was["parts"][key]);
                    break;
                }
            m_sceneMemory.clear();
            for (const std::string& scene : save["scenes"].getMemberNames())
                m_sceneMemory[scene] = save["scenes"][scene];
        }

        const Guid scene = m_sceneIdNow ? m_sceneIdNow() : Guid();
        const auto found = scene.IsNull() ? m_sceneMemory.end() : m_sceneMemory.find(scene.ToString());
        m_firstVisit = found == m_sceneMemory.end();
        if (m_firstVisit)
            return;
        const Json::Value state = found->second;
        // Destroyed and spawned as they were, through the game's own spawning and destroying (so Stop puts
        // the scene back as it was at Play).
        for (const Json::Value& address : state["destroyed"])
            if (const flecs::entity e = m_document->Find(address.asString()))
                m_pendingDestroys.push_back(e.id());
        std::vector<std::pair<uint64_t, const Json::Value*>> made;
        for (const Json::Value& spawn : state["spawned"])
        {
            PendingSpawn pending;
            const std::optional<Guid> prefab = Guid::Parse(spawn["prefab"].asString());
            if (!prefab || !m_document->Prefab(*prefab))
                continue;   // (a prefab gone from the project)
            pending.prefab = *prefab;
            pending.transform = TransformFrom(spawn["transform"], Transform{});
            if (spawn.isMember("under"))
            {
                const flecs::entity under = m_document->Find(spawn["under"].asString());
                if (!under)
                    continue;
                pending.parent = under.id();
            }
            pending.handle = kPendingBit | ++m_spawnCount;
            m_pendingSpawns.push_back(pending);
            made.emplace_back(pending.handle, &spawn);
        }
        ApplySpawnsAndDestroys();
        for (const auto& [handle, spawn] : made)
            if (const auto line = m_spawnedHandles.find(handle); line != m_spawnedHandles.end())
            {
                const flecs::entity e(m_world->World(), line->second);
                const Json::Value& parts = (*spawn)["parts"];
                for (const std::string& key : parts.getMemberNames())
                    SetObjectState(key.empty() ? e : m_document->Find(m_document->AddressOf(e) + "/" + key), parts[key]);
            }
        // Placed objects' saved fields and places.
        const Json::Value& objects = state["objects"];
        for (const std::string& address : objects.getMemberNames())
            if (const flecs::entity e = m_document->Find(address))
                SetObjectState(e, objects[address]);
    }

    Json::Value GameRuntime::SaveState()
    {
        Json::Value save(Json::objectValue);
        save["format"] = kFormat;
        save["version"] = kVersion;
        save["written"] = Json::Int64(std::time(nullptr));
        const Guid scene = m_sceneIdNow ? m_sceneIdNow() : Guid();
        save["scene"] = scene.IsNull() ? std::string() : scene.ToString();
        Json::Value data(Json::objectValue);
        for (const auto& [name, bytes] : m_gameData)
            if (const ProjectComponent* component = FindProjectComponent(name); component && !component->saved.empty())
            {
                Json::Value fields(Json::objectValue);
                for (const ProjectComponent::Field& field : component->saved)
                    if (field.type != detail::FieldType::Object)
                        fields[field.name] = ReadProjectField(field, bytes.data());
                data[name] = fields;
            }
        save["gameData"] = data;
        Json::Value kept(Json::arrayValue);
        if (m_world && m_document)
            for (const flecs::entity& line : KeptObjects())
            {
                Json::Value object(Json::objectValue), parts(Json::objectValue);
                object["prefab"] = line.get<InstanceInfo>().prefab.ToString();
                std::vector<flecs::entity> all = { line };
                if (const Parts* list = line.try_get<Parts>())
                    for (flecs::entity_t part : list->list)
                        all.emplace_back(m_world->World(), part);
                for (const flecs::entity& e : all)
                    if (e.is_alive())
                        if (Json::Value state = ObjectState(e); !state.empty())
                            parts[e == line ? std::string() : SceneDocument::PartKey(e)] = std::move(state);
                object["parts"] = parts;
                kept.append(object);
            }
        save["kept"] = kept;
        Json::Value scenes(Json::objectValue);
        for (const auto& [guid, state] : m_sceneMemory)
            scenes[guid] = state;
        if (!scene.IsNull() && m_document && m_world)
            scenes[scene.ToString()] = CaptureScene();   // (the one playing, as it is now)
        save["scenes"] = scenes;
        return save;
    }

    // ---- The library's calls ----

    int GameRuntime::ApiSaveWrite(void* engine, const char* slot)
    {
        GameRuntime& self = *static_cast<GameRuntime*>(engine);
        std::string name;
        if (!SlotOk(slot, name))
        {
            log::error("ray::Save::Write(\"%s\"): a slot's name is letters, digits, spaces, - and _ (up to 60).", slot ? slot : "");
            return 0;
        }
        if (self.m_saveFolder.empty() || !self.m_document)
        {
            log::warning("ray::Save::Write(\"%s\"): saving isn't possible here.", name.c_str());
            return 0;
        }
        std::error_code ec;
        fs::create_directories(self.m_saveFolder, ec);
        // Written whole beside it first, then put in its place: a crash mid-write never spoils the last save.
        const fs::path file = self.m_saveFolder / FromUtf8(name + kExtension);
        const fs::path writing = self.m_saveFolder / FromUtf8(name + kExtension + ".writing");
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "";   // (one line: a third of the size, and quicker; still JSON to read)
        if (!WriteTextFile(writing, Json::writeString(builder, self.SaveState())))
        {
            log::error("ray::Save::Write(\"%s\"): couldn't write %s.", name.c_str(), ToUtf8(writing).c_str());
            return 0;
        }
        fs::rename(writing, file, ec);
        if (ec)
        {
            log::error("ray::Save::Write(\"%s\"): couldn't put the save in place (%s).", name.c_str(), ec.message().c_str());
            fs::remove(writing, ec);
            return 0;
        }
        return 1;
    }

    int GameRuntime::ApiSaveLoad(void* engine, const char* slot)
    {
        GameRuntime& self = *static_cast<GameRuntime*>(engine);
        std::string name, error;
        if (!SlotOk(slot, name) || self.m_saveFolder.empty())
        {
            log::error("ray::Save::Load(\"%s\"): there's no such save.", slot ? slot : "");
            return 0;
        }
        Json::Value save;
        if (!ReadSave(self.m_saveFolder / FromUtf8(name + kExtension), save, error))
        {
            log::error("ray::Save::Load(\"%s\"): %s.", name.c_str(), error.c_str());
            return 0;
        }
        const std::optional<Guid> scene = Guid::Parse(save["scene"].asString());
        std::string path;
        if (scene && self.m_findSceneById)
            path = self.m_findSceneById(*scene, error);
        if (path.empty())
        {
            log::error("ray::Save::Load(\"%s\"): the scene it was saved in isn't one of the game's any more%s%s.", name.c_str(),
                error.empty() ? "" : ": ", error.c_str());
            return 0;
        }
        self.m_loading = std::move(save);
        self.m_sceneRequest = path;
        return 1;
    }

    int GameRuntime::ApiSaveExists(void* engine, const char* slot)
    {
        const GameRuntime& self = *static_cast<GameRuntime*>(engine);
        std::string name;
        std::error_code ec;
        return SlotOk(slot, name) && !self.m_saveFolder.empty() && fs::is_regular_file(self.m_saveFolder / FromUtf8(name + kExtension), ec) ? 1 : 0;
    }

    int GameRuntime::ApiSaveDelete(void* engine, const char* slot)
    {
        const GameRuntime& self = *static_cast<GameRuntime*>(engine);
        std::string name;
        std::error_code ec;
        return SlotOk(slot, name) && !self.m_saveFolder.empty() && fs::remove(self.m_saveFolder / FromUtf8(name + kExtension), ec) ? 1 : 0;
    }

    uint32_t GameRuntime::ApiSaveList(void* engine, detail::SaveSlotData* out, uint32_t max)
    {
        const GameRuntime& self = *static_cast<GameRuntime*>(engine);
        std::vector<std::pair<int64_t, std::string>> slots;
        std::error_code ec;
        if (!self.m_saveFolder.empty() && fs::is_directory(self.m_saveFolder, ec))
            for (const fs::directory_entry& entry : fs::directory_iterator(self.m_saveFolder, ec))
            {
                if (!entry.is_regular_file(ec) || entry.path().extension() != kExtension)
                    continue;
                Json::Value save;
                std::string error;
                if (ReadSave(entry.path(), save, error))
                    slots.emplace_back(save["written"].asInt64(), ToUtf8(entry.path().stem()));
            }
        std::sort(slots.begin(), slots.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
        for (uint32_t i = 0; out && i < max && i < slots.size(); ++i)
        {
            std::memset(out[i].name, 0, sizeof out[i].name);
            std::memcpy(out[i].name, slots[i].second.data(), std::min(slots[i].second.size(), sizeof out[i].name - 1));
            out[i].written = slots[i].first;
        }
        return out ? std::min(max, uint32_t(slots.size())) : uint32_t(slots.size());
    }

    void GameRuntime::ApiForgetScene(void* engine, const uint64_t* guid)
    {
        GameRuntime& self = *static_cast<GameRuntime*>(engine);
        Guid scene;
        if (guid)
            scene.high = guid[0], scene.low = guid[1];
        else if (self.m_sceneIdNow)
            scene = self.m_sceneIdNow();
        if (scene.IsNull())
            return;
        self.m_sceneMemory.erase(scene.ToString());
        if (!guid || (self.m_sceneIdNow && self.m_sceneIdNow() == scene))
            self.m_forgetPlaying = true;   // (the scene playing: not remembered as it's left, this once)
    }

    int GameRuntime::ApiFirstVisit(void* engine)
    {
        return static_cast<GameRuntime*>(engine)->m_firstVisit ? 1 : 0;
    }
}
