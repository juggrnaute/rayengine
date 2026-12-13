// RayEngine - a project's components as value components and flecs components.
// Copyright (c) 2026 RayEngine contributors.

#include "play/ProjectComponents.h"

#include "project/Guid.h"
#include "scene/ValueComponents.h"

#include <algorithm>
#include <cctype>
#include <functional>
#include <cstring>

#include <unordered_map>

namespace ray
{
    namespace
    {
        // The engine-owned descriptions, and the value types made from them (a deque each: adding
        // keeps the others in place, and the value types' fields point at these strings).
        uint64_t g_generation = 1;

        std::deque<ProjectComponent>& Registry()
        {
            static std::deque<ProjectComponent> components;
            return components;
        }
        struct OwnedFields
        {
            std::string name;
            std::vector<ValueField> fields;
            std::deque<std::string> texts;   // (Text fields' defaults; only added to, as fields point at them)
        };
        std::deque<OwnedFields>& FieldStore()
        {
            static std::deque<OwnedFields> store;
            return store;
        }

        uint32_t FieldSize(detail::FieldType type)
        {
            switch (type)
            {
            case detail::FieldType::Bool: return 1;
            case detail::FieldType::Color:
            case detail::FieldType::Vec3: return 12;
            case detail::FieldType::Prefab:
            case detail::FieldType::Scene:
            case detail::FieldType::Sound:
            case detail::FieldType::Clip: return 16;
            case detail::FieldType::Object: return 8;
            case detail::FieldType::Text: return 64;
            case detail::FieldType::Float:
            case detail::FieldType::Int:
            default: return 4;
            }
        }

        // Reads a field's value from the struct's bytes as the files hold it.
        Json::Value ReadField(const ProjectComponent::Field& field, const uint8_t* bytes)
        {
            const uint8_t* at = bytes + field.offset;
            switch (field.type)
            {
            case detail::FieldType::Int:
            {
                int v;
                std::memcpy(&v, at, sizeof v);
                return v;
            }
            case detail::FieldType::Bool:
                return *at != 0;
            case detail::FieldType::Object:
                return std::string();   // (an ID while playing: the files' reference is in ObjectFieldNotes)
            case detail::FieldType::Text:
            {
                char text[65] = {};
                std::memcpy(text, at, 64);
                return std::string(text);
            }
            case detail::FieldType::Prefab:
            case detail::FieldType::Scene:
            case detail::FieldType::Sound:
            case detail::FieldType::Clip:
            {
                // A prefab's (or scene's, or clip's) GUID, as files hold it ("" for none).
                Guid guid;
                std::memcpy(&guid.high, at, 8);
                std::memcpy(&guid.low, at + 8, 8);
                return guid.IsNull() ? std::string() : guid.ToString();
            }
            case detail::FieldType::Color:
            case detail::FieldType::Vec3:
            {
                float c[3];
                std::memcpy(c, at, sizeof c);
                Json::Value out(Json::arrayValue);
                for (float v : c)
                    out.append(v);
                return out;
            }
            case detail::FieldType::Float:
            default:
            {
                float v;
                std::memcpy(&v, at, sizeof v);
                return v;
            }
            }
        }

        // Writes a value from the files into the struct's bytes (a value of the wrong kind leaves the default).
        void WriteField(const ProjectComponent::Field& field, const Json::Value& value, uint8_t* bytes)
        {
            uint8_t* at = bytes + field.offset;
            switch (field.type)
            {
            case detail::FieldType::Int:
                if (value.isNumeric())
                {
                    const int v = value.isInt() ? value.asInt() : int(value.asDouble());
                    std::memcpy(at, &v, sizeof v);
                }
                break;
            case detail::FieldType::Bool:
                if (value.isBool())
                    *at = value.asBool() ? 1 : 0;
                break;
            case detail::FieldType::Object:
                std::memset(at, 0, 8);   // (found when it starts playing: ObjectFieldNotes)
                break;
            case detail::FieldType::Text:
                if (value.isString())
                {
                    // At most 63 bytes, not cut inside a character (UTF-8's continuation bytes).
                    std::string text = value.asString();
                    if (text.size() > 63)
                    {
                        size_t end = 63;
                        while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80)
                            --end;
                        text.resize(end);
                    }
                    std::memset(at, 0, 64);
                    std::memcpy(at, text.data(), text.size());
                }
                break;
            case detail::FieldType::Prefab:
            case detail::FieldType::Scene:
            case detail::FieldType::Sound:
            case detail::FieldType::Clip:
                if (value.isString())
                {
                    const std::optional<Guid> guid = value.asString().empty() ? Guid() : Guid::Parse(value.asString());
                    const Guid g = guid ? *guid : Guid();
                    std::memcpy(at, &g.high, 8);
                    std::memcpy(at + 8, &g.low, 8);
                }
                break;
            case detail::FieldType::Color:
            case detail::FieldType::Vec3:
                if (value.isArray() && value.size() == 3)
                {
                    float c[3];
                    for (Json::ArrayIndex i = 0; i < 3; ++i)
                        c[i] = value[i].isNumeric() ? value[i].asFloat() : 0.f;
                    std::memcpy(at, c, sizeof c);
                }
                break;
            case detail::FieldType::Float:
            default:
                if (value.isNumeric())
                {
                    const float v = value.asFloat();
                    std::memcpy(at, &v, sizeof v);
                }
                break;
            }
        }

        ValueType MakeValueType(const ProjectComponent& component)
        {
            // The fields' descriptions, pointing at the component's strings.
            OwnedFields* owned = nullptr;
            for (OwnedFields& o : FieldStore())
                if (o.name == component.name)
                    owned = &o;
            if (!owned)
                owned = &FieldStore().emplace_back();
            owned->name = component.name;
            owned->fields.clear();
            for (const ProjectComponent::Field& f : component.fields)
            {
                const Json::Value value = ReadField(f, component.defaults.data());
                ValueField field{ f.name.c_str(), f.label.c_str(), ValueKind::Number, { 0.f, 0.f, 0.f } };
                field.tooltip = f.tooltip.c_str();
                switch (f.type)
                {
                case detail::FieldType::Int:
                    field.kind = ValueKind::Whole;
                    field.defaults[0] = float(value.asInt());
                    field.min = -1.0e9f;
                    field.max = 1.0e9f;
                    field.speed = 0.1f;
                    field.format = "%d";
                    break;
                case detail::FieldType::Bool:
                    field.kind = ValueKind::Toggle;
                    field.defaults[0] = value.asBool() ? 1.f : 0.f;
                    break;
                case detail::FieldType::Vec3:
                    field.kind = ValueKind::Vector;
                    for (Json::ArrayIndex i = 0; i < 3; ++i)
                        field.defaults[i] = value[i].asFloat();
                    field.speed = 0.01f;
                    break;
                case detail::FieldType::Prefab:
                    field.kind = ValueKind::Prefab;   // (a prefab picker; its default is none)
                    break;
                case detail::FieldType::Scene:
                    field.kind = ValueKind::Scene;    // (a scene picker; its default is none)
                    break;
                case detail::FieldType::Sound:
                    field.kind = ValueKind::Sound;    // (a sound picker; its default is none)
                    break;
                case detail::FieldType::Clip:
                    field.kind = ValueKind::Clip;     // (a clip picker; its default is none)
                    break;
                case detail::FieldType::Object:
                    field.kind = ValueKind::Object;   // (an object, dragged in; none by default)
                    field.choices = f.component.c_str();   // (a ray::Ref<T>: only objects with a T)
                    break;
                case detail::FieldType::Text:
                    field.kind = ValueKind::Text;
                    field.max = 63.f;                 // (the most it holds, in bytes)
                    field.defaultText = owned->texts.emplace_back(value.asString()).c_str();
                    break;
                case detail::FieldType::Color:
                    field.kind = ValueKind::Colour;
                    for (Json::ArrayIndex i = 0; i < 3; ++i)
                        field.defaults[i] = value[i].asFloat();
                    field.min = 0.f;
                    field.max = 1000.f;   // (bright colours for glowing things allowed)
                    break;
                case detail::FieldType::Float:
                default:
                    field.defaults[0] = value.asFloat();
                    field.min = -1.0e9f;
                    field.max = 1.0e9f;
                    field.speed = 0.01f;
                    field.format = "%.3f";
                    break;
                }
                owned->fields.push_back(field);
            }

            const std::string name = component.name;
            ValueType type;
            type.type = component.name.c_str();
            type.label = component.label.c_str();
            type.fields = owned->fields;
            type.fromProjectCode = true;
            type.set = [name](flecs::entity entity, const Json::Value& fields, bool present) {
                const ProjectComponent* c = FindProjectComponent(name);
                const flecs::entity_t id = ProjectComponentId(entity.world().c_ptr(), name);
                if (!c || !id)
                    return;
                std::vector<uint8_t> bytes = c->defaults;
                for (const ProjectComponent::Field& f : c->fields)
                    if (fields.isMember(f.name))
                        WriteField(f, fields[f.name], bytes.data());
                ecs_set_id(entity.world().c_ptr(), entity.id(), id, bytes.size(), bytes.data());
                // Object fields: what the files say, noted for finding the objects when it plays.
                std::vector<ObjectFieldNotes::Note> notes;
                for (const ProjectComponent::Field& f : c->fields)
                    if (f.type == detail::FieldType::Object && fields.isMember(f.name) && fields[f.name].isString()
                        && !fields[f.name].asString().empty())
                        notes.push_back({ id, f.offset, fields[f.name].asString() });
                flecs::world world = entity.world();
                if (!world.component<ObjectFieldNotes>().has(flecs::OnInstantiate, flecs::DontInherit))
                    world.component<ObjectFieldNotes>().add(flecs::OnInstantiate, flecs::DontInherit);
                if (ObjectFieldNotes* had = entity.try_get_mut<ObjectFieldNotes>())
                    std::erase_if(had->notes, [&](const ObjectFieldNotes::Note& n) { return n.component == id; });
                if (!notes.empty())
                {
                    ObjectFieldNotes& own = entity.ensure<ObjectFieldNotes>();
                    own.notes.insert(own.notes.end(), notes.begin(), notes.end());
                }
                entity.remove<ObjectFieldsResolved>(id);
                const flecs::entity_t removed = ProjectRemovedTag(entity.world().c_ptr());
                if (present)
                    entity.remove(removed, id);
                else
                    entity.add(removed, id);
            };
            type.remove = [name](flecs::entity entity) {
                const flecs::entity_t id = ProjectComponentId(entity.world().c_ptr(), name);
                if (!id)
                    return;
                entity.remove(id);
                entity.remove(ProjectRemovedTag(entity.world().c_ptr()), id);
            };
            type.owns = [name](flecs::entity entity) {
                const flecs::entity_t id = ProjectComponentId(entity.world().c_ptr(), name);
                return id && entity.owns(id);
            };
            return type;
        }
    }

    std::string LabelFromName(const std::string& name)
    {
        // Words start at a capital after a small letter or digit, at a digit after a letter, and
        // after an underscore; the first letter is a capital.
        std::string label;
        for (size_t i = 0; i < name.size(); ++i)
        {
            const char c = name[i];
            if (c == '_')
            {
                if (!label.empty() && label.back() != ' ')
                    label += ' ';
                continue;
            }
            const char prev = i > 0 ? name[i - 1] : '\0';
            const bool upper = std::isupper(static_cast<unsigned char>(c)) != 0;
            const bool digit = std::isdigit(static_cast<unsigned char>(c)) != 0;
            const bool prevLower = std::islower(static_cast<unsigned char>(prev)) != 0;
            const bool prevDigit = std::isdigit(static_cast<unsigned char>(prev)) != 0;
            const bool prevAlpha = std::isalpha(static_cast<unsigned char>(prev)) != 0;
            const bool nextLower = i + 1 < name.size() && std::islower(static_cast<unsigned char>(name[i + 1])) != 0;
            // ("HTTPServer" -> "HTTP Server": a capital before a small letter starts a word too.)
            const bool prevUpper = std::isupper(static_cast<unsigned char>(prev)) != 0;
            if (!label.empty() && label.back() != ' '
                && ((upper && (prevLower || prevDigit || (prevUpper && nextLower))) || (digit && prevAlpha)))
                label += ' ';
            label += label.empty() || label.back() == ' ' ? char(std::toupper(static_cast<unsigned char>(c))) : c;
        }
        return label;
    }

    uint64_t ProjectComponentsGeneration() { return g_generation; }

    Json::Value ReadProjectField(const ProjectComponent::Field& field, const uint8_t* bytes)
    {
        return ReadField(field, bytes);
    }

    void WriteProjectField(const ProjectComponent::Field& field, const Json::Value& value, uint8_t* bytes)
    {
        WriteField(field, value, bytes);
    }

    void RegisterSavedFields(const detail::SavedDesc* chain, std::vector<std::string>& errors)
    {
        for (ProjectComponent& c : Registry())
            c.saved.clear();
        for (const detail::SavedDesc* d = chain; d; d = d->next)
        {
            if (!d->component)
                continue;
            ProjectComponent* component = nullptr;
            for (ProjectComponent& c : Registry())
                if (!c.retired && c.name == d->component)
                    component = &c;
            if (!component)
            {
                errors.push_back(std::string("RAY_SAVED(") + d->component + ", ...): there's no RAY_COMPONENT(" + d->component +
                                 ", ...) to go with it; nothing of it is saved.");
                continue;
            }
            for (uint32_t i = 0; i < d->fieldCount; ++i)
            {
                const detail::FieldDesc& f = d->fields[i];
                if (!f.name || f.offset + FieldSize(f.type) > component->size)
                {
                    errors.push_back(std::string("RAY_SAVED(") + d->component + ", " + (f.name ? f.name : "?") + "): it doesn't fit in the struct.");
                    continue;
                }
                ProjectComponent::Field field;
                field.name = f.name;
                field.type = f.type;
                field.offset = f.offset;
                field.component = f.component ? f.component : "";
                component->saved.push_back(std::move(field));
            }
        }
    }

    void RegisterProjectComponents(const detail::ComponentDesc* chain, std::vector<std::string>& errors)
    {
        ++g_generation;
        // Every one registered before that this library no longer has is retired (a rebuilt library
        // dropped it): unknown from now on, so files keep it as it is.
        {
            std::vector<std::string> now;
            for (const detail::ComponentDesc* d = chain; d; d = d->next)
                if (d->name)
                    now.push_back(d->name);
            for (ProjectComponent& c : Registry())
                if (!c.retired && std::find(now.begin(), now.end(), c.name) == now.end())
                {
                    c.retired = true;
                    RetireValueType(c.name);
                }
        }
        // The chain lists the last declared first: registered in the order written.
        std::vector<const detail::ComponentDesc*> descs;
        for (const detail::ComponentDesc* d = chain; d; d = d->next)
            descs.insert(descs.begin(), d);
        for (const detail::ComponentDesc* d : descs)
        {
            if (!d->name || !*d->name || d->size == 0)
                continue;
            ProjectComponent component;
            component.name = d->name;
            component.label = LabelFromName(component.name);
            component.size = d->size;
            component.retired = false;
            component.alignment = d->alignment ? d->alignment : 1;
            component.defaults.assign(static_cast<const uint8_t*>(d->defaults), static_cast<const uint8_t*>(d->defaults) + d->size);
            bool ok = true;
            for (uint32_t i = 0; i < d->fieldCount; ++i)
            {
                const detail::FieldDesc& f = d->fields[i];
                if (!f.name || f.offset + FieldSize(f.type) > d->size)
                {
                    errors.push_back("The component " + component.name + "'s field " + std::string(f.name ? f.name : "?")
                        + " doesn't fit in it (is the library built against other headers?).");
                    ok = false;
                    break;
                }
                ProjectComponent::Field field;
                field.name = f.name;
                field.label = LabelFromName(field.name);
                field.tooltip = component.name + "." + field.name + ", in the project's code.";
                field.type = f.type;
                field.offset = f.offset;
                if (f.type == detail::FieldType::Object && f.component)
                {
                    // (An engine component's name as code knows it: "engine:Toggle".)
                    field.component = f.component;
                    if (field.component.rfind("engine:", 0) == 0)
                        field.component = field.component.substr(7);
                }
                component.fields.push_back(std::move(field));
            }
            if (!ok)
                continue;
            // The flecs component's name says its layout, so a rebuilt library whose struct changed
            // gets a component of the new size (a flecs component's size can't change).
            {
                std::string layout = std::to_string(component.size) + "_" + std::to_string(component.alignment);
                for (const ProjectComponent::Field& f : component.fields)
                    layout += "_" + f.name + std::to_string(int(f.type)) + "@" + std::to_string(f.offset);
                component.flecsName = "RayCode_" + component.name + "_" + std::to_string(std::hash<std::string>{}(layout) & 0xffffffffu);
            }
            if (const ValueType* existing = FindValueType(component.name); existing && !existing->fromProjectCode)
            {
                errors.push_back("The project's code has a component named " + component.name
                    + ", as one of the engine's: rename it (the engine's is kept).");
                continue;
            }
            // In place of one with this name (a rebuilt library), else added.
            ProjectComponent* slot = nullptr;
            for (ProjectComponent& c : Registry())
                if (c.name == component.name)
                    slot = &c;
            if (slot)
                *slot = std::move(component);
            else
                slot = &Registry().emplace_back(std::move(component));
            RegisterValueType(MakeValueType(*slot));
        }
    }

    const std::vector<ObjectFieldNotes::Note>* ObjectFieldNotesFor(flecs::entity entity, flecs::entity_t component)
    {
        for (flecs::entity e = entity; e; e = e.target(flecs::IsA))
            if (const ObjectFieldNotes* notes = e.try_get<ObjectFieldNotes>())
                for (const ObjectFieldNotes::Note& n : notes->notes)
                    if (n.component == component)
                        return &notes->notes;
        return nullptr;
    }

    const ProjectComponent* FindProjectComponent(const std::string& name)
    {
        for (const ProjectComponent& c : Registry())
            if (!c.retired && c.name == name)
                return &c;
        return nullptr;
    }

    const std::deque<ProjectComponent>& ProjectComponents()
    {
        return Registry();
    }

    flecs::entity_t ProjectComponentId(flecs::world_t* world, const std::string& name)
    {
        // Remembered by world and name: looking it up by path each time made Stop take seconds after a
        // game changed many objects (each one's overrides put back asked for every component's id: the
        // gameplay profile, 2026-11-21). A world's pointer can be reused by the next world (tests make many),
        // so a remembered id counts only while it's alive there with the component's own name.
        struct Remembered
        {
            uint64_t generation = 0;
            std::unordered_map<flecs::world_t*, std::unordered_map<std::string, std::pair<ecs_entity_t, std::string>>> ids;
        };
        static thread_local Remembered remembered;
        if (remembered.generation != g_generation)
        {
            remembered.ids.clear();
            remembered.generation = g_generation;
        }
        if (!world)
            return 0;
        auto& inWorld = remembered.ids[world];
        if (const auto hit = inWorld.find(name); hit != inWorld.end())
        {
            const ecs_entity_t id = hit->second.first;
            const char* named = ecs_is_alive(world, id) ? ecs_get_name(world, id) : nullptr;
            if (named && hit->second.second == named)
                return id;
            inWorld.erase(hit);
        }
        const ProjectComponent* c = FindProjectComponent(name);
        if (!c)
            return 0;
        const std::string& entityName = c->flecsName;
        if (const ecs_entity_t found = ecs_lookup(world, entityName.c_str()))
        {
            inWorld[name] = { found, entityName };
            return found;
        }
        ecs_entity_desc_t entityDesc = {};
        entityDesc.name = entityName.c_str();
        const ecs_entity_t entity = ecs_entity_init(world, &entityDesc);
        ecs_component_desc_t componentDesc = {};
        componentDesc.entity = entity;
        componentDesc.type.size = ecs_size_t(c->size);
        componentDesc.type.alignment = ecs_size_t(c->alignment);
        ecs_component_init(world, &componentDesc);
        // Instances read their prefab's until they change something, as the engine's value components.
        ecs_add_pair(world, entity, EcsOnInstantiate, EcsInherit);
        inWorld[name] = { entity, entityName };
        return entity;
    }

    void ForgetProjectComponents(flecs::world_t* world)
    {
        ++g_generation;
        if (!world)
            return;
        const flecs::entity_t removed = ProjectRemovedTag(world);
        for (const ProjectComponent& c : Registry())
            if (const ecs_entity_t id = ecs_lookup(world, c.flecsName.c_str()))
            {
                ecs_remove_all(world, id);
                ecs_remove_all(world, ecs_pair(removed, id));
            }
    }

    flecs::entity_t ProjectRemovedTag(flecs::world_t* world)
    {
        if (const ecs_entity_t found = ecs_lookup(world, "RayCode_Removed"))
            return found;
        ecs_entity_desc_t desc = {};
        desc.name = "RayCode_Removed";
        const ecs_entity_t tag = ecs_entity_init(world, &desc);
        // An instance's own: never passed on to what is made from it.
        ecs_add_pair(world, tag, EcsOnInstantiate, EcsDontInherit);
        return tag;
    }
}
