// RayEngine - the MCP server's reading tools.
// Copyright (c) 2026 RayEngine contributors.

#include "agents/SceneTools.h"

#include "project/AssetDatabase.h"
#include "scene/ComponentReflection.h"
#include "scene/SceneDocument.h"
#include "scene/ValueComponents.h"
#include "stats/EngineStats.h"

#include <algorithm>
#include <cmath>
#include <cctype>

using namespace donut::math;

namespace ray
{
    namespace
    {
        Json::Value Vec(const float3& v)
        {
            Json::Value a(Json::arrayValue);
            a.append(v.x);
            a.append(v.y);
            a.append(v.z);
            return a;
        }

        Json::Value Schema(std::initializer_list<std::pair<const char*, Json::Value>> properties, std::vector<const char*> required = {})
        {
            Json::Value s(Json::objectValue);
            s["type"] = "object";
            s["properties"] = Json::Value(Json::objectValue);
            for (const auto& [name, property] : properties)
                s["properties"][name] = property;
            if (!required.empty())
            {
                s["required"] = Json::Value(Json::arrayValue);
                for (const char* r : required)
                    s["required"].append(r);
            }
            return s;
        }

        Json::Value Property(const char* type, const char* description)
        {
            Json::Value p(Json::objectValue);
            p["type"] = type;
            p["description"] = description;
            return p;
        }

        std::string Lower(std::string s)
        {
            for (char& c : s)
                c = char(std::tolower(static_cast<unsigned char>(c)));
            return s;
        }

        // One object for the Hierarchy listing: its address, name, prefab, whether it's on, and what
        // hangs under it (as far as `depth`; `budget` counts objects left to list).
        Json::Value Row(const SceneDocument& document, flecs::entity entity, bool parts, int depth, int& budget)
        {
            Json::Value row(Json::objectValue);
            --budget;
            row["id"] = document.AddressOf(entity);
            row["name"] = SceneDocument::NameOf(entity);
            if (const InstanceInfo* info = entity.try_get<InstanceInfo>())
                row["prefab"] = document.PrefabName(info->prefab);
            else
                row["part"] = true;
            if (!SceneDocument::IsActive(entity))
                row["active"] = false;
            std::vector<flecs::entity> under;
            if (parts)
                for (flecs::entity part : document.ChildParts(entity))
                    under.push_back(part);
            for (flecs::entity child : document.ChildInstances(entity))
                under.push_back(child);
            if (under.empty())
                return row;
            if (depth <= 0 || budget <= 0)
            {
                row["childCount"] = Json::UInt64(under.size());   // (not listed: ask with this object as the root)
                return row;
            }
            row["children"] = Json::Value(Json::arrayValue);
            for (flecs::entity child : under)
            {
                if (budget <= 0)
                {
                    row["more"] = true;
                    break;
                }
                row["children"].append(Row(document, child, parts, depth - 1, budget));
            }
            return row;
        }

        std::string KindName(FieldKind kind)
        {
            switch (kind)
            {
            case FieldKind::MeshAsset: return "mesh";
            case FieldKind::MaterialAsset: return "material";
            case FieldKind::Number: return "number";
            case FieldKind::Colour: return "colour";
            case FieldKind::Toggle: return "bool";
            case FieldKind::Whole: return "whole";
            case FieldKind::Choice: return "choice";
            case FieldKind::Shader: return "shader";
            case FieldKind::TextureAsset: return "texture";
            case FieldKind::Text: return "text";
            case FieldKind::HeightmapAsset: return "heightmap";
            case FieldKind::List: return "list";
            case FieldKind::Vector: return "vector";
            case FieldKind::PrefabAsset: return "prefab";
            case FieldKind::SceneAsset: return "scene";
            case FieldKind::SoundAsset: return "sound";
            case FieldKind::LookupAsset: return "colour lookup";
            case FieldKind::FontAsset: return "font";
            case FieldKind::ObjectRef: return "object (\"~/<part>\" in the same instance, else its address; \"\" none)";
            case FieldKind::ClipAsset: return "animation clip";
            case FieldKind::Bone: return "bone name";
            }
            return "";
        }

        // An asset field's GUID as its path too, so the agent can read it.
        Json::Value Shown(const McpContext& context, const FieldView& field)
        {
            // (A clip: "<file>#<clip>", as set_field takes it.)
            if (field.kind == FieldKind::ClipAsset && context.clips && field.value.isString() && !field.value.asString().empty())
            {
                for (const ClipInfo& clip : context.clips())
                    if (clip.guid.ToString() == field.value.asString())
                        return Json::Value(clip.path + "#" + clip.name);
                return field.value;
            }
            const bool asset = field.kind == FieldKind::MeshAsset || field.kind == FieldKind::MaterialAsset
                || field.kind == FieldKind::TextureAsset || field.kind == FieldKind::PrefabAsset || field.kind == FieldKind::Shader
                || field.kind == FieldKind::HeightmapAsset || field.kind == FieldKind::SceneAsset || field.kind == FieldKind::LookupAsset
                || field.kind == FieldKind::ClipAsset || field.kind == FieldKind::FontAsset || field.kind == FieldKind::SoundAsset;
            if (!asset || !field.value.isString() || field.value.asString().empty() || !context.assets)
                return field.value;
            const AssetDatabase* assets = context.assets();
            const std::optional<Guid> guid = Guid::Parse(field.value.asString());
            const AssetRecord* record = assets && guid ? assets->Find(*guid) : nullptr;
            return record ? Json::Value(record->path) : field.value;
        }

        Json::Value ValueFieldJson(const ValueField& field)
        {
            Json::Value f(Json::objectValue);
            f["name"] = field.name;
            f["label"] = field.label;
            f["default"] = DefaultValue(field);
            if ((field.kind == ValueKind::Number || field.kind == ValueKind::Whole) && field.max > field.min)
            {
                f["min"] = field.min;
                f["max"] = field.max;
            }
            if (field.choices && field.choices[0])
                f["choices"] = field.choices;
            if (field.shownWhen && field.shownWhen[0])
                f["shownWhen"] = field.shownWhen;
            if (field.tooltip && field.tooltip[0])
                f["does"] = field.tooltip;
            if (field.kind == ValueKind::List && field.entries)
            {
                f["entry"] = Json::Value(Json::arrayValue);
                for (const ValueField& e : *field.entries)
                    f["entry"].append(ValueFieldJson(e));
            }
            return f;
        }
    }

    std::string McpInstructions()
    {
        return "RayEngine's editor, with a project and (usually) a scene open. Everything in a scene is a prefab "
               "instance: objects are named by their scene address (`id` in get_scene: an instance's ID, or "
               "\"<instance>/<part>\" for a part of one). Read with get_scene, then get_object for an object's components "
               "(as the Inspector shows them; `overridden` marks what this instance changes from its prefab). "
               "get_components_reference lists every component and its fields. capture_scene_view shows what the user sees. "
               "The picture is from the Scene view's own camera: frame_objects puts it on what you made (do this before a "
               "picture: new objects are often out of view), set_view puts it anywhere, get_view says where it is. "
               "do_steps runs several tools in one call: use it for anything of more than one step you already know (the "
               "user may be asked to approve each call, so fewer calls is kinder). "
               "To change the scene: place_prefab, create_object, set_transform, set_field, add_component, remove_component, "
               "rename, set_active, delete_objects; each is one undo step the user can take back (Edit > Undo, \"Agent: ...\"). "
               "Scene edits wait while the game is playing (play with play=false stops it). save_scene asks the user to save; "
               "nothing is written to disk until they do. "
               "Files: create_prefab makes a prefab from an object (then place_prefab places more), create_material a "
               "material; delete_assets asks the user. If the user lets agents only look (get_state's changesAllowed is false), "
               "changing tools are refused: then change nothing at all, not by writing the project's files either; say what you "
               "would do and ask the user to allow changes. "
               "Code goes in the project's Assets/ folder, .cpp and .h files (see AGENTS.md there); the editor rebuilds it on save.";
    }

    void AddSceneTools(McpServer& server, McpContext context)
    {
        auto document = [context]() -> SceneDocument* { return context.document ? context.document() : nullptr; };

        server.AddTool({ "get_scene",
            "The open scene's objects as the Hierarchy lists them: each with its id (its scene address, used by the other "
            "tools), name, prefab, whether it's switched off, and what hangs under it. Large scenes are cut short: list "
            "under one object with `root`.",
            Schema({ { "root", Property("string", "List only under this object (its id); default: the whole scene") },
                { "depth", Property("integer", "How many levels down to list (default 3)") },
                { "include_parts", Property("boolean", "Also list the parts of each prefab instance (default false)") },
                { "max_objects", Property("integer", "Stop after this many objects (default 300)") } }),
            true, [context, document](const Json::Value& args) {
                SceneDocument* doc = document();
                if (!doc)
                    return McpResult::Error("No scene is open.");
                const int depth = args["depth"].isInt() ? std::clamp(args["depth"].asInt(), 0, 50) : 3;
                const bool parts = args["include_parts"].isBool() && args["include_parts"].asBool();
                int budget = args["max_objects"].isInt() ? std::clamp(args["max_objects"].asInt(), 1, 20000) : 300;
                Json::Value out(Json::objectValue);
                out["scene"] = context.scenePath ? context.scenePath() : std::string();
                out["unsavedChanges"] = context.sceneUnsaved && context.sceneUnsaved();
                out["instances"] = Json::UInt64(doc->InstanceCount());
                out["objects"] = Json::Value(Json::arrayValue);
                if (args["root"].isString())
                {
                    const flecs::entity root = doc->Find(args["root"].asString());
                    if (!root)
                        return McpResult::Error("No object with id \"" + args["root"].asString() + "\" (get_scene lists them).");
                    out["objects"].append(Row(*doc, root, parts, depth, budget));
                }
                else
                    for (flecs::entity line : doc->InstancesInOrder())
                    {
                        if (!doc->ParentAddress(line).empty())
                            continue;   // (listed under its parent)
                        if (budget <= 0)
                        {
                            out["more"] = true;
                            break;
                        }
                        out["objects"].append(Row(*doc, line, parts, depth, budget));
                    }
                return McpResult::Json(out);
            } });

        server.AddTool({ "get_object",
            "One object as the Inspector shows it: name, prefab, whether it's on, its Transform (position, rotation in "
            "degrees and scale, relative to its parent) and every component with its fields' values. `overridden` marks a "
            "field this instance changes from its prefab; `added` a component the instance adds; `removed` one it takes away. "
            "Asset fields show the asset's path.",
            Schema({ { "id", Property("string", "The object's id (from get_scene or get_selection)") } }, { "id" }), true,
            [context, document](const Json::Value& args) {
                SceneDocument* doc = document();
                if (!doc)
                    return McpResult::Error("No scene is open.");
                const std::string id = args["id"].asString();
                const flecs::entity entity = doc->Find(id);
                if (!entity)
                    return McpResult::Error("No object with id \"" + id + "\" (get_scene lists them).");
                Json::Value out(Json::objectValue);
                out["id"] = id;
                out["name"] = SceneDocument::NameOf(entity);
                const flecs::entity owner = SceneDocument::OwnerOf(entity);
                if (const InstanceInfo* info = owner.try_get<InstanceInfo>())
                    out["prefab"] = doc->PrefabName(info->prefab);
                if (SceneDocument::IsPart(entity))
                    out["partOf"] = doc->AddressOf(owner);
                out["active"] = SceneDocument::IsActive(entity);
                const SceneDocument::Placement placement = doc->GetPlacement(entity);
                out["transform"]["position"] = Vec(placement.position);
                out["transform"]["rotation"] = Vec(placement.rotationDegrees);
                out["transform"]["scale"] = Vec(placement.scale);
                out["components"] = Json::Value(Json::arrayValue);
                const MeshSlotNames slots = context.meshSlots ? context.meshSlots : MeshSlotNames([](const Guid&) {
                    return std::vector<std::string>();
                });
                const ShaderFieldSpecs& shaders = context.shaderFields;
                std::vector<ComponentView> views = InspectInstance(entity, slots, shaders);
                MarkMeshFields(views, context.meshSkinned);
                for (const ComponentView& component : views)
                {
                    Json::Value c(Json::objectValue);
                    c["type"] = component.type;
                    c["label"] = component.label;
                    c["componentId"] = component.componentId;
                    if (component.added)
                        c["added"] = true;
                    if (component.removed)
                        c["removed"] = true;
                    c["fields"] = Json::Value(Json::objectValue);
                    for (const FieldView& field : component.fields)
                    {
                        Json::Value f(Json::objectValue);
                        f["value"] = Shown(context, field);
                        f["kind"] = KindName(field.kind);
                        if (field.overridden)
                            f["overridden"] = true;
                        if (field.hidden)
                            f["hidden"] = true;
                        c["fields"][field.name] = f;
                    }
                    out["components"].append(c);
                }
                Json::Value children(Json::arrayValue);
                for (flecs::entity part : doc->ChildParts(entity))
                    children.append(doc->AddressOf(part));
                for (flecs::entity child : doc->ChildInstances(entity))
                    children.append(doc->AddressOf(child));
                if (!children.empty())
                    out["children"] = children;
                return McpResult::Json(out);
            } });

        server.AddTool({ "get_selection", "The objects selected in the editor (their ids), the last one active (the one the "
                                          "Inspector shows).",
            Schema({}), true, [context](const Json::Value&) {
                Json::Value out(Json::arrayValue);
                if (context.selection)
                    for (const std::string& id : context.selection())
                        out.append(id);
                Json::Value result(Json::objectValue);
                result["selection"] = out;
                return McpResult::Json(result);
            } });

        server.AddTool({ "list_clips",
            "Every animation clip in the project's mesh files (a character's own, or files of animations only): "
            "\"<file>#<clip>\" (what an Animator's clip field takes in set_field), its length in seconds. A clip plays on "
            "any skeleton whose bones have the same names.",
            Schema({ { "path_contains", Property("string", "Only clips whose file or name contains this (any case)") } }),
            true, [context](const Json::Value& args) {
                if (!context.clips)
                    return McpResult::Error("No project is open.");
                const std::string contains = Lower(args["path_contains"].asString());
                Json::Value list(Json::arrayValue);
                for (const ClipInfo& clip : context.clips())
                {
                    const std::string ref = clip.path + "#" + clip.name;
                    if (!contains.empty() && Lower(ref).find(contains) == std::string::npos)
                        continue;
                    Json::Value c(Json::objectValue);
                    c["clip"] = ref;
                    if (clip.seconds > 0.f)
                        c["seconds"] = std::round(double(clip.seconds) * 100.0) / 100.0;
                    list.append(c);
                }
                Json::Value out(Json::objectValue);
                out["clips"] = list;
                return McpResult::Json(out);
            } });

        server.AddTool({ "list_assets",
            "The project's assets (under Assets/): path and kind (Mesh, Texture, Material, Prefab, Scene, Shader, Other). "
            "Filter by kind and by part of the path.",
            Schema({ { "kind", Property("string", "Only this kind: Mesh, Texture, Material, Prefab, Scene, Shader or Other") },
                { "path_contains", Property("string", "Only paths containing this (any case)") },
                { "max", Property("integer", "At most this many (default 500)") } }),
            true, [context](const Json::Value& args) {
                const AssetDatabase* assets = context.assets ? context.assets() : nullptr;
                if (!assets)
                    return McpResult::Error("No project is open.");
                const std::string kind = Lower(args["kind"].asString());
                const std::string contains = Lower(args["path_contains"].asString());
                const int max = args["max"].isInt() ? std::clamp(args["max"].asInt(), 1, 100000) : 500;
                Json::Value list(Json::arrayValue);
                bool more = false;
                for (const auto& [path, guid] : assets->Paths())
                {
                    const AssetRecord* record = assets->Find(guid);
                    if (!record)
                        continue;
                    if (!kind.empty() && Lower(AssetTypeName(record->type)) != kind)
                        continue;
                    if (!contains.empty() && Lower(path).find(contains) == std::string::npos)
                        continue;
                    if (int(list.size()) >= max)
                    {
                        more = true;
                        break;
                    }
                    Json::Value a(Json::objectValue);
                    a["path"] = path;
                    a["kind"] = AssetTypeName(record->type);
                    list.append(a);
                }
                Json::Value out(Json::objectValue);
                out["assets"] = list;
                if (more)
                    out["more"] = true;
                return McpResult::Json(out);
            } });

        server.AddTool({ "get_components_reference",
            "Every component an object can have (Add Component): the engine's and the project's code's, with each field's "
            "name (as in files and set_field later), label, default, range, choices and what it does. Name one to see just it.",
            Schema({ { "component", Property("string", "Just this component (its name in files, e.g. \"Collider\")") } }), true,
            [](const Json::Value& args) {
                const std::string only = args["component"].asString();
                Json::Value list(Json::arrayValue);
                for (const auto& [type, label] : AddableComponents())
                {
                    if (!only.empty() && type != only && label != only)
                        continue;
                    Json::Value c(Json::objectValue);
                    c["type"] = type;
                    c["label"] = label;
                    const ValueType* value = FindValueType(type);
                    if (value)
                    {
                        if (value->fromProjectCode)
                            c["fromProjectCode"] = true;
                        c["fields"] = Json::Value(Json::arrayValue);
                        for (const ValueField& field : value->fields)
                            if (field.kind != ValueKind::Id)
                                c["fields"].append(ValueFieldJson(field));
                    }
                    else if (type == "StaticMesh")
                        c["note"] = "mesh: a mesh asset; animated (a skinned mesh's only, shown then): true (the default), an "
                                    "Animator moves it, each placement its own copy; false, a still mesh shared by its placements, in "
                                    "the pose an Animator above it holds (Hold Pose) or its rest pose";
                    else if (type == "MaterialSlots")
                        c["note"] = "one field per slot of the mesh, named as the slot: a material asset";
                    list.append(c);
                }
                if (list.empty())
                    return McpResult::Error("No component named \"" + only + "\".");
                Json::Value out(Json::objectValue);
                out["components"] = list;
                return McpResult::Json(out);
            } });

        server.AddTool({ "get_console", "The editor's Console: the latest messages (build errors, the game's ray::Log lines, "
                                        "warnings), oldest first.",
            Schema({ { "count", Property("integer", "How many of the latest (default 50)") },
                { "level", Property("string", "Only this level and worse: info, warning or error (default info)") } }),
            true, [context](const Json::Value& args) {
                const int count = args["count"].isInt() ? std::clamp(args["count"].asInt(), 1, 2000) : 50;
                const std::string level = Lower(args["level"].asString());
                const int floor = level == "error" ? 2 : level == "warning" ? 1 : 0;
                std::vector<ConsoleLog::Message> messages = context.console ? context.console() : std::vector<ConsoleLog::Message>();
                messages.erase(std::remove_if(messages.begin(), messages.end(),
                                   [&](const ConsoleLog::Message& m) { return int(m.level) < floor; }),
                    messages.end());
                const size_t from = messages.size() > size_t(count) ? messages.size() - size_t(count) : 0;
                Json::Value list(Json::arrayValue);
                for (size_t i = from; i < messages.size(); ++i)
                {
                    Json::Value m(Json::objectValue);
                    m["level"] = messages[i].level == ConsoleLog::Level::Error ? "error"
                        : messages[i].level == ConsoleLog::Level::Warning      ? "warning"
                                                                               : "info";
                    m["text"] = messages[i].text;
                    if (messages[i].count > 1)
                        m["repeated"] = messages[i].count;
                    list.append(m);
                }
                Json::Value out(Json::objectValue);
                out["messages"] = list;
                return McpResult::Json(out);
            } });

        server.AddTool({ "get_state",
            "Where the editor is: the open scene and whether it has unsaved changes, whether the game is playing (and "
            "physics' numbers if so), the project's code (loaded or not, its components and systems), the frame's time, and "
            "changesAllowed (false: the user lets agents only look; change nothing, by these tools or by editing files).",
            Schema({}), true, [context, &server](const Json::Value&) {
                Json::Value out(Json::objectValue);
                out["changesAllowed"] = server.ChangesAllowed();
                out["scene"] = context.scenePath ? context.scenePath() : std::string();
                out["unsavedChanges"] = context.sceneUnsaved && context.sceneUnsaved();
                out["playing"] = context.playing && context.playing();
                if (context.playing && context.playing() && context.playExtras)
                    out["play"] = context.playExtras();
                if (context.code)
                    out["code"] = context.code();
                if (context.frameMs)
                {
                    const double ms = context.frameMs();
                    out["frameMs"] = ms;
                    out["fps"] = ms > 0.0 ? 1000.0 / ms : 0.0;
                }
                if (const EngineStats* stats = context.stats ? context.stats() : nullptr)
                {
                    out["view"]["width"] = stats->width;
                    out["view"]["height"] = stats->height;
                    out["view"]["renderedWidth"] = stats->renderWidth;
                    out["view"]["renderedHeight"] = stats->renderHeight;
                    out["view"]["resolution"] = stats->resolutionMode;
                    out["renderer"] = stats->renderer;
                    out["instances"] = Json::UInt64(stats->instances);
                }
                return McpResult::Json(out);
            } });

        server.AddTool({ "capture_scene_view",
            "A picture of the Scene view, as the user sees it now (the image, without the editor's overlays). Use it to "
            "check what a change looks like.",
            Schema({ { "max_width", Property("integer", "Scaled down to at most this many pixels wide (default 1024)") } }), true,
            [context](const Json::Value& args) {
                if (!context.capture)
                    return McpResult::Error("There's no Scene view to capture here.");
                const int maxWidth = args["max_width"].isInt() ? std::clamp(args["max_width"].asInt(), 64, 4096) : 1024;
                std::vector<unsigned char> jpeg;
                int width = 0, height = 0;
                std::string error;
                if (!context.capture(maxWidth, jpeg, width, height, error))
                    return McpResult::Error("Couldn't capture the Scene view: " + error);
                McpResult result;
                result.content.push_back({ "image", {}, Base64(jpeg), "image/jpeg" });
                result.content.push_back({ "text", std::to_string(width) + " x " + std::to_string(height) + " pixels", {}, {} });
                return result;
            } });

        auto vector = [](const donut::math::float3& v) {
            Json::Value out(Json::arrayValue);
            out.append(v.x), out.append(v.y), out.append(v.z);
            return out;
        };
        auto readVector = [](const Json::Value& value, donut::math::float3& out) {
            if (!value.isArray() || value.size() != 3 || !value[0].isNumeric() || !value[1].isNumeric() || !value[2].isNumeric())
                return false;
            out = donut::math::float3(value[0].asFloat(), value[1].asFloat(), value[2].asFloat());
            return true;
        };
        server.AddTool({ "get_view",
            "Where the Scene view's camera is and which way it looks (the editor's own camera, which capture_scene_view's "
            "picture is taken from while not playing): position in metres, forward a direction of length 1. Y is up.",
            Schema({}), true, [context, vector](const Json::Value&) {
                donut::math::float3 position, forward;
                std::string why;
                if (!context.view || !context.view(position, forward, why))
                    return McpResult::Error(why.empty() ? std::string("there's no Scene view") : why);
                Json::Value out(Json::objectValue);
                out["position"] = vector(position);
                out["forward"] = vector(forward);
                return McpResult::Json(out);
            } });
        server.AddTool({ "set_view",
            "Puts the Scene view's camera at `position`, looking at `look_at` (both [x, y, z] in metres; Y is up): to look at "
            "the scene from where you choose before capture_scene_view. It moves only the editor's view, nothing in the "
            "scene. Not while playing (the view is the game's camera then). To simply get objects in view, frame_objects.",
            Schema({ { "position", Property("array", "Where the camera goes: [x, y, z]") },
                       { "look_at", Property("array", "The point it looks at: [x, y, z]") } },
                { "position", "look_at" }),
            true, [context, readVector](const Json::Value& args) {
                donut::math::float3 position, lookAt;
                if (!readVector(args["position"], position) || !readVector(args["look_at"], lookAt))
                    return McpResult::Error("`position` and `look_at` are each [x, y, z]");
                if (donut::math::length(lookAt - position) < 1e-3f)
                    return McpResult::Error("`look_at` is where the camera is: give a point away from it");
                std::string why;
                if (!context.setView || !context.setView(position, lookAt, why))
                    return McpResult::Error(why.empty() ? std::string("there's no Scene view") : why);
                Json::Value out(Json::objectValue);
                out["done"] = "View moved";
                return McpResult::Json(out);
            } });
        server.AddTool({ "frame_objects",
            "Moves the Scene view's camera so these objects fill the view (as the F key does for the selection), keeping "
            "the way it looks; with no ids, the whole scene. Use it before capture_scene_view when what you made may be out "
            "of view. It moves only the editor's view. Not while playing.",
            Schema({ { "ids", Property("array", "The objects' ids (none: everything in the scene)") } }),
            true, [context](const Json::Value& args) {
                std::vector<std::string> ids;
                if (args["ids"].isArray())
                    for (const Json::Value& id : args["ids"])
                        if (id.isString())
                            ids.push_back(id.asString());
                std::string why;
                if (!context.frame || !context.frame(ids, why))
                    return McpResult::Error(why.empty() ? std::string("there's no Scene view") : why);
                Json::Value out(Json::objectValue);
                out["done"] = ids.empty() ? "Framed the scene" : "Framed " + std::to_string(ids.size());
                return McpResult::Json(out);
            } });
    }

    bool ResolveClipValue(const ClipList& clips, const std::string& text, std::string& guid, std::string& error)
    {
        if (text.empty() || Guid::Parse(text))
        {
            guid = text;
            return true;
        }
        if (!clips)
        {
            error = "no project is open";
            return false;
        }
        const size_t hash = text.find('#');
        const std::string file = text.substr(0, hash);
        const std::string name = hash == std::string::npos ? std::string() : text.substr(hash + 1);
        for (const ClipInfo& clip : clips())
            if (clip.path == file && (name.empty() || clip.name == name))
            {
                guid = clip.guid.ToString();
                return true;
            }
        error = "no clip \"" + text + "\" (list_clips lists them, as \"<file>#<clip>\")";
        return false;
    }
}
