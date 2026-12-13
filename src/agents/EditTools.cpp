// RayEngine - the MCP server's changing tools.
// Copyright (c) 2026 RayEngine contributors.

#include "agents/EditTools.h"

#include "editor/EditorScene.h"
#include "project/AssetDatabase.h"
#include "scene/ComponentReflection.h"
#include "scene/SceneDocument.h"
#include "scene/SceneFiles.h"
#include "scene/ValueComponents.h"

#include <donut/core/log.h>

using namespace donut::math;

namespace ray
{
    Json::Value AgentCommand::Describe() const
    {
        Json::Value d = m_inner->Describe();
        d["by"] = "agent";
        return d;
    }


    bool AgentAssetPath(const std::string& path, std::string& tidy, std::string& why)
    {
        std::string p = path;
        for (char& c : p)
            if (c == '\\')
                c = '/';
        while (!p.empty() && p.back() == '/')
            p.pop_back();
        if (p.rfind("Assets/", 0) == 0)   // (the user's way of naming it)
            p = p.substr(7);
        else if (p == "Assets")
            p.clear();
        bool outside = !p.empty() && p.front() == '/';
        outside = outside || p.find(':') != std::string::npos;
        for (size_t start = 0; start <= p.size() && !outside;)
        {
            const size_t end = std::min(p.find('/', start), p.size());
            const std::string part = p.substr(start, end - start);
            outside = part == ".." || part == "." || (part.empty() && !p.empty());
            start = end + 1;
        }
        if (outside)
        {
            why = "\"" + path + "\" isn't a folder under Assets/ (write it like \"Prefabs/Coins\").";
            return false;
        }
        tidy = p;
        return true;
    }

    namespace
    {
        Json::Value Schema(std::initializer_list<std::pair<const char*, Json::Value>> properties, std::vector<const char*> required = {})
        {
            Json::Value s(Json::objectValue);
            s["type"] = "object";
            s["properties"] = Json::Value(Json::objectValue);
            for (const auto& [name, property] : properties)
                s["properties"][name] = property;
            if (!required.empty())
                for (const char* r : required)
                    s["required"].append(r);
            return s;
        }

        Json::Value Property(const char* type, const char* description)
        {
            Json::Value p(Json::objectValue);
            p["type"] = type;
            p["description"] = description;
            return p;
        }

        Json::Value VectorProperty(const char* description)
        {
            Json::Value p = Property("array", description);
            p["items"]["type"] = "number";
            p["minItems"] = 3;
            p["maxItems"] = 3;
            return p;
        }

        Json::Value IdsProperty(const char* description)
        {
            Json::Value p = Property("array", description);
            p["items"]["type"] = "string";
            return p;
        }

        bool ReadVector(const Json::Value& value, float3& out)
        {
            if (!value.isArray() || value.size() != 3)
                return false;
            for (Json::ArrayIndex i = 0; i < 3; ++i)
                if (!value[i].isNumeric())
                    return false;
            out = float3(value[0].asFloat(), value[1].asFloat(), value[2].asFloat());
            return true;
        }

        McpResult Done(const std::string& what, const Json::Value& extra = Json::Value(Json::objectValue))
        {
            Json::Value out = extra.isObject() ? extra : Json::Value(Json::objectValue);
            out["done"] = what;
            return McpResult::Json(out);
        }

        // Runs `command` as the agent's undo step; the Console names it, so the user sees what agents do.
        bool Run(const EditContext& context, std::unique_ptr<Command> command)
        {
            auto agent = std::make_unique<AgentCommand>(std::move(command));
            const std::string name = agent->Name();
            const bool changed = context.execute && context.execute(std::move(agent));
            if (changed)
                donut::log::info("%s", name.c_str());
            return changed;
        }
    }

    void AddEditTools(McpServer& server, EditContext context)
    {
        // What every scene edit checks first: a scene to edit, and the editor letting it.
        auto ready = [context](std::string& why) -> EditorScene* {
            EditorScene* scene = context.scene ? context.scene() : nullptr;
            if (!scene)
            {
                why = "No scene is open.";
                return nullptr;
            }
            if (context.editBlocked)
                if (const std::string blocked = context.editBlocked(); !blocked.empty())
                {
                    why = blocked;
                    return nullptr;
                }
            return scene;
        };
        auto object = [](EditorScene& scene, const Json::Value& id, std::string& why) -> flecs::entity {
            const flecs::entity entity = id.isString() ? scene.Document().Find(id.asString()) : flecs::entity();
            if (!entity)
                why = "No object with id \"" + id.asString() + "\" (get_scene lists them).";
            return entity;
        };

        McpTool tool;
        tool.readOnly = false;

        tool.name = "place_prefab";
        tool.description = "Places an instance of a prefab in the open scene (as dragging it from the Explorer does) and selects it. "
                           "Returns its id. Position in metres, rotation in degrees (as the Inspector's), relative to `parent` if given.";
        tool.inputSchema = Schema({ { "prefab", Property("string", "The prefab's path under Assets/ (list_assets kind Prefab), e.g. \"Prefabs/Coin.prefab\"") },
            { "position", VectorProperty("Where (default 0, 0, 0)") }, { "rotation", VectorProperty("Turned, degrees (default 0, 0, 0)") },
            { "scale", VectorProperty("Size (default 1, 1, 1)") }, { "parent", Property("string", "Hang it under this object (its id)") },
            { "name", Property("string", "Its own name (default: the prefab's)") } }, { "prefab" });
        tool.run = [context, ready](const Json::Value& args) {
            std::string why;
            EditorScene* scene = ready(why);
            if (!scene)
                return McpResult::Error(why);
            const AssetDatabase* assets = context.assets ? context.assets() : nullptr;
            const std::string path = args["prefab"].asString();
            const AssetRecord* record = assets ? assets->FindByPath(path) : nullptr;
            if (!record || record->type != AssetType::Prefab || !scene->Document().Prefab(record->guid))
                return McpResult::Error("No prefab at \"" + path + "\" (list_assets with kind Prefab lists them).");
            SceneDocument::Placement placement;
            if (args.isMember("position") && !ReadVector(args["position"], placement.position))
                return McpResult::Error("position is three numbers: [x, y, z].");
            if (args.isMember("rotation") && !ReadVector(args["rotation"], placement.rotationDegrees))
                return McpResult::Error("rotation is three numbers, degrees: [x, y, z].");
            if (args.isMember("scale") && !ReadVector(args["scale"], placement.scale))
                return McpResult::Error("scale is three numbers: [x, y, z].");
            const std::string parent = args["parent"].asString();
            if (!parent.empty() && !scene->Document().Find(parent))
                return McpResult::Error("No object with id \"" + parent + "\" to hang it under.");
            const std::string label = "Place " + scene->Document().PrefabName(record->guid);
            auto command = std::make_unique<PlaceInstanceCommand>(record->guid, placement, label, parent, args["name"].asString());
            PlaceInstanceCommand* placing = command.get();
            if (!Run(context, std::move(command)))
                return McpResult::Error("The prefab couldn't be placed (see get_console).");
            Json::Value extra(Json::objectValue);
            extra["id"] = placing->PlacedId();
            return Done(label, extra);
        };
        server.AddTool(tool);

        tool.name = "create_object";
        tool.description = "Creates a new empty object (for organising, or to carry a component), optionally with one component "
                           "added at its defaults (as Hierarchy > Create does: \"PointLight\", \"Camera\", \"Terrain\"...), and "
                           "returns its id. Set its fields with set_field and place it with set_transform.";
        tool.inputSchema = Schema({ { "name", Property("string", "Its name") },
            { "component", Property("string", "A component to add (its name in files, from get_components_reference)") },
            { "parent", Property("string", "Hang it under this object (its id)") } }, { "name" });
        tool.run = [context, ready](const Json::Value& args) {
            std::string why;
            EditorScene* scene = ready(why);
            if (!scene)
                return McpResult::Error(why);
            const std::string name = args["name"].asString().empty() ? std::string("Object") : args["name"].asString();
            const std::string type = args["component"].asString();
            const std::string parent = args["parent"].asString();
            if (!parent.empty() && !scene->Document().Find(parent))
                return McpResult::Error("No object with id \"" + parent + "\" to hang it under.");
            const Guid group = BuiltinPrefabGuid(kGroupPrefab);
            std::string placed;
            if (!type.empty())
            {
                if (!FindValueType(type))
                    return McpResult::Error("No component named \"" + type + "\" that can be added this way (get_components_reference).");
                auto command = std::make_unique<CreateObjectCommand>(group, type, name, parent);
                CreateObjectCommand* creating = command.get();
                if (!Run(context, std::move(command)))
                    return McpResult::Error("The object couldn't be made.");
                placed = creating->PlacedId();
            }
            else
            {
                auto command = std::make_unique<PlaceInstanceCommand>(group, SceneDocument::Placement{}, "Create " + name, parent, name);
                PlaceInstanceCommand* placing = command.get();
                if (!Run(context, std::move(command)))
                    return McpResult::Error("The object couldn't be made.");
                placed = placing->PlacedId();
            }
            Json::Value extra(Json::objectValue);
            extra["id"] = placed;
            return Done("Create " + name, extra);
        };
        server.AddTool(tool);

        tool.name = "delete_objects";
        tool.description = "Deletes objects from the scene, with everything hung under them (one undo step). Parts of a prefab "
                           "instance can't be deleted on their own (switch them off with set_active).";
        tool.inputSchema = Schema({ { "ids", IdsProperty("The objects' ids") } }, { "ids" });
        tool.run = [context, ready](const Json::Value& args) {
            std::string why;
            EditorScene* scene = ready(why);
            if (!scene)
                return McpResult::Error(why);
            std::vector<std::string> ids;
            for (const Json::Value& id : args["ids"])
            {
                if (!scene->Document().Find(id.asString()))
                    return McpResult::Error("No object with id \"" + id.asString() + "\".");
                ids.push_back(id.asString());
            }
            if (ids.empty())
                return McpResult::Error("ids is a list of object ids.");
            auto command = std::make_unique<DeleteInstancesCommand>(ids);
            DeleteInstancesCommand* deleting = command.get();
            if (!Run(context, std::move(command)))
                return McpResult::Error("Nothing was deleted (parts of an instance can't be: switch them off instead).");
            Json::Value extra(Json::objectValue);
            if (deleting->SkippedParts() > 0)
                extra["skippedParts"] = Json::UInt64(deleting->SkippedParts());
            return Done("Delete", extra);
        };
        server.AddTool(tool);

        tool.name = "set_transform";
        tool.description = "Moves, turns or scales an object (relative to its parent): give any of position (metres), rotation "
                           "(degrees, as the Inspector's) and scale; the rest stay.";
        tool.inputSchema = Schema({ { "id", Property("string", "The object's id") }, { "position", VectorProperty("Where") },
            { "rotation", VectorProperty("Turned, degrees") }, { "scale", VectorProperty("Size") } }, { "id" });
        tool.run = [context, ready, object](const Json::Value& args) {
            std::string why;
            EditorScene* scene = ready(why);
            if (!scene)
                return McpResult::Error(why);
            const flecs::entity entity = object(*scene, args["id"], why);
            if (!entity)
                return McpResult::Error(why);
            SetPlacementCommand::Change change;
            change.id = args["id"].asString();
            change.before = scene->Document().GetPlacement(entity);
            change.after = change.before;
            if (args.isMember("position") && !ReadVector(args["position"], change.after.position))
                return McpResult::Error("position is three numbers: [x, y, z].");
            if (args.isMember("rotation") && !ReadVector(args["rotation"], change.after.rotationDegrees))
                return McpResult::Error("rotation is three numbers, degrees: [x, y, z].");
            if (args.isMember("scale") && !ReadVector(args["scale"], change.after.scale))
                return McpResult::Error("scale is three numbers: [x, y, z].");
            if (change.after == change.before)
                return Done("Nothing to change: it's there already");
            Run(context, std::make_unique<SetPlacementCommand>(std::vector<SetPlacementCommand::Change>{ change }, 0, "Move"));
            return Done("Move " + SceneDocument::NameOf(entity));
        };
        server.AddTool(tool);

        tool.name = "set_field";
        tool.description = "Sets one field of one of an object's components, as editing it in the Inspector does (on a prefab "
                           "instance it becomes an override). `value` as get_object shows it: a number, true/false, a text, a "
                           "choice's name, [x, y, z] for a vector or a colour, an asset's path for an asset field, or \"<file>#<clip>\" "
                           "for an animation clip (list_clips). Pass null "
                           "to revert to the prefab's value.";
        tool.inputSchema = Schema({ { "id", Property("string", "The object's id") },
            { "component", Property("string", "The component: its type (\"Collider\") or its componentId from get_object") },
            { "field", Property("string", "The field's name, as in get_object (\"size\")") },
            { "value", Json::Value(Json::objectValue) } }, { "id", "component", "field", "value" });
        tool.inputSchema["properties"]["value"]["description"] = "The new value (null: the prefab's)";
        tool.run = [context, ready, object](const Json::Value& args) {
            std::string why;
            EditorScene* scene = ready(why);
            if (!scene)
                return McpResult::Error(why);
            const flecs::entity entity = object(*scene, args["id"], why);
            if (!entity)
                return McpResult::Error(why);
            const std::string component = args["component"].asString();
            const std::string field = args["field"].asString();
            // The component on this object, by type or id, as the Inspector lists it.
            const std::vector<ComponentView> views = InspectInstance(entity, [](const Guid&) { return std::vector<std::string>(); });
            const ComponentView* view = nullptr;
            for (const ComponentView& v : views)
                if (!v.removed && (v.componentId == component || v.type == component || v.label == component))
                    view = &v;
            if (!view)
                return McpResult::Error("\"" + SceneDocument::NameOf(entity) + "\" has no component \"" + component + "\" (get_object lists them; "
                    "add_component adds one).");
            Json::Value value = args["value"];
            // An asset given by its path: as its ID, which the files hold.
            if (value.isString() && value.asString().find('/') != std::string::npos && context.assets)
                if (const AssetDatabase* assets = context.assets())
                    if (const AssetRecord* record = assets->FindByPath(value.asString()))
                        value = record->guid.ToString();
            // A clip given as "<file>#<clip>" (list_clips): as its GUID.
            if (const ValueType* type = FindValueType(view->type); type && value.isString())
                if (const ValueField* spec = FindValueField(*type, field); spec && spec->kind == ValueKind::Clip)
                {
                    std::string guid, error;
                    if (!ResolveClipValue(context.clips, value.asString(), guid, error))
                        return McpResult::Error(error + ".");
                    value = guid;
                }
            if (const ValueType* type = FindValueType(view->type); type && !value.isNull())
            {
                std::string error;
                if (!CheckValueField(*type, field, value, error))
                    return McpResult::Error(error + ".");
            }
            OverrideCommand::Change change{ args["id"].asString(), view->componentId, field, value };
            if (!Run(context, std::make_unique<OverrideCommand>(std::vector<OverrideCommand::Change>{ change }, field)))
                return Done("Nothing to change: the field has that value already (or the value doesn't fit it)");
            return Done("Set " + view->label + " " + field);
        };
        server.AddTool(tool);

        auto componentTool = [context, ready](ComponentCommand::Action action) {
            return [context, ready, action](const Json::Value& args) {
                std::string why;
                EditorScene* scene = ready(why);
                if (!scene)
                    return McpResult::Error(why);
                const std::string id = args["id"].asString();
                if (!scene->Document().Find(id))
                    return McpResult::Error("No object with id \"" + id + "\".");
                const std::string type = args["component"].asString();
                const std::string label = ComponentLabel(type);
                std::string refused;
                auto command = std::make_unique<ComponentCommand>(action, std::vector<std::string>{ id }, type, label.empty() ? type : label);
                command->ReportTo(&refused);
                if (!Run(context, std::move(command)))
                    return McpResult::Error(refused.empty() ? "Nothing changed." : refused);
                return Done(std::string(action == ComponentCommand::Action::Add ? "Add " : "Remove ") + (label.empty() ? type : label));
            };
        };
        tool.name = "add_component";
        tool.description = "Adds a component (at its defaults) to an object, as the Inspector's Add Component does: the engine's "
                           "(\"Collider\", \"Rigidbody\", \"Character\", \"Camera\"...) or the project's code's. Then set_field.";
        tool.inputSchema = Schema({ { "id", Property("string", "The object's id") },
            { "component", Property("string", "The component's name in files (get_components_reference)") } }, { "id", "component" });
        tool.run = componentTool(ComponentCommand::Action::Add);
        server.AddTool(tool);

        tool.name = "remove_component";
        tool.description = "Removes a component from an object (on a prefab instance, the prefab's component is listed as removed "
                           "for this instance only).";
        tool.inputSchema = Schema({ { "id", Property("string", "The object's id") },
            { "component", Property("string", "The component's type, e.g. \"Rigidbody\"") } }, { "id", "component" });
        tool.run = componentTool(ComponentCommand::Action::Remove);
        server.AddTool(tool);

        tool.name = "rename";
        tool.description = "Renames an object (\"\" goes back to its prefab's name).";
        tool.inputSchema = Schema({ { "id", Property("string", "The object's id") }, { "name", Property("string", "Its new name") } }, { "id", "name" });
        tool.run = [context, ready, object](const Json::Value& args) {
            std::string why;
            EditorScene* scene = ready(why);
            if (!scene)
                return McpResult::Error(why);
            if (!object(*scene, args["id"], why))
                return McpResult::Error(why);
            if (!Run(context, std::make_unique<RenameCommand>(args["id"].asString(), args["name"].asString())))
                return Done("Nothing to change: it has that name already");
            return Done("Rename");
        };
        server.AddTool(tool);

        tool.name = "set_active";
        tool.description = "Switches objects on or off (off: kept and saved, not drawn, not run while playing, nor anything under them).";
        tool.inputSchema = Schema({ { "ids", IdsProperty("The objects' ids") }, { "active", Property("boolean", "On (true) or off (false)") } },
            { "ids", "active" });
        tool.run = [context, ready](const Json::Value& args) {
            std::string why;
            EditorScene* scene = ready(why);
            if (!scene)
                return McpResult::Error(why);
            std::vector<std::string> ids;
            for (const Json::Value& id : args["ids"])
            {
                if (!scene->Document().Find(id.asString()))
                    return McpResult::Error("No object with id \"" + id.asString() + "\".");
                ids.push_back(id.asString());
            }
            const bool active = args["active"].asBool();
            if (!Run(context, std::make_unique<SetActiveCommand>(ids, active)))
                return Done("Nothing to change");
            return Done(active ? "Switch On" : "Switch Off");
        };
        server.AddTool(tool);

        tool.name = "select";
        tool.description = "Selects objects in the editor (the last one is shown in the Inspector), so the user sees what you mean.";
        tool.inputSchema = Schema({ { "ids", IdsProperty("The objects' ids (empty: nothing selected)") } }, { "ids" });
        tool.run = [context](const Json::Value& args) {
            EditorScene* scene = context.scene ? context.scene() : nullptr;
            if (!scene)
                return McpResult::Error("No scene is open.");
            std::vector<std::string> ids;
            for (const Json::Value& id : args["ids"])
                if (scene->Document().Find(id.asString()))
                    ids.push_back(id.asString());
            if (context.execute)
                context.execute(std::make_unique<AgentCommand>(std::make_unique<SelectCommand>(ids)));
            return Done("Select " + std::to_string(ids.size()));
        };
        server.AddTool(tool);

        tool.name = "play";
        tool.description = "Presses Play (or Stop with play=false): the project's code runs on the scene; Stop puts back everything the "
                           "game changed. Scene edits wait while playing. Read get_state and get_console, and capture_scene_view, "
                           "to see what happens.";
        tool.inputSchema = Schema({ { "play", Property("boolean", "true: Play (default); false: Stop") } });
        tool.run = [context](const Json::Value& args) {
            const bool play = !args.isMember("play") || args["play"].asBool();
            std::string why;
            if (!context.setPlaying || !context.setPlaying(play, why))
                return McpResult::Error(why.empty() ? std::string("Can't do that here.") : why);
            return Done(play ? "Play" : "Stop");
        };
        server.AddTool(tool);

        tool.name = "build_code";
        tool.description = "Builds the project's code now (the editor also does it a moment after a file under Code/ is saved). "
                           "The result shows in get_console and get_state's code a few seconds later.";
        tool.inputSchema = Schema({});
        tool.run = [context](const Json::Value&) {
            std::string why;
            if (!context.buildCode || !context.buildCode(why))
                return McpResult::Error(why.empty() ? std::string("Can't build here.") : why);
            return Done("Build started");
        };
        server.AddTool(tool);

        tool.name = "save_scene";
        tool.description = "Asks the user to save the scene: the editor shows them a prompt (saving writes the file, so they decide). "
                           "Returns at once; get_state's unsavedChanges says whether they did.";
        tool.inputSchema = Schema({});
        tool.run = [context](const Json::Value&) {
            std::string why;
            if (!context.requestSave || !context.requestSave(why))
                return McpResult::Error(why.empty() ? std::string("Can't ask to save here.") : why);
            return Done("Asked the user to save the scene");
        };
        server.AddTool(tool);
        // Files (A4): new ones are the agent's to make; deleting asks the user (2026-10-20).
        tool.name = "create_prefab";
        tool.description = "Makes a prefab asset from an object in the scene (as dragging it from the Hierarchy onto the Explorer "
                           "does), with what's inside it; the object becomes an instance of the new prefab (one undo step), so "
                           "place_prefab can place more. The file is named after the object (numbered when taken). Returns its path.";
        tool.inputSchema = Schema({ { "id", Property("string", "The object (its id from get_scene)") },
            { "folder", Property("string", "Where under Assets/, e.g. \"Prefabs\" (made if missing; default: Assets/ itself)") },
            { "variant", Property("boolean", "For an instance of a prefab: a variant that keeps following that prefab, rather than "
                                             "an original copy (default false)") } }, { "id" });
        tool.run = [context, ready, object](const Json::Value& args) {
            std::string why, folder;
            EditorScene* scene = ready(why);
            if (!scene)
                return McpResult::Error(why);
            if (!object(*scene, args["id"], why))
                return McpResult::Error(why);
            if (!AgentAssetPath(args["folder"].asString(), folder, why))
                return McpResult::Error(why);
            std::string path;
            if (!context.createPrefab || !context.createPrefab(args["id"].asString(), folder, args["variant"].asBool(), path, why))
                return McpResult::Error(why.empty() ? std::string("Couldn't make the prefab (get_console says why).") : why);
            Json::Value out(Json::objectValue);
            out["path"] = path;
            return Done("Create Prefab", out);
        };
        server.AddTool(tool);

        tool.name = "create_material";
        tool.description = "Makes a material asset (the Standard shader) with the values given, numbered when the name is taken. "
                           "Returns its path; give it to an object with set_field on its Materials component. `properties` as the "
                           "material file writes them: BaseColor [r, g, b] (linear, 0 to 1), Roughness and Metallic (0 to 1), "
                           "Emission [r, g, b] and EmissionStrength, Coat; texture properties take a texture's path under Assets/ "
                           "or its GUID; RoughnessMap, MetallicMap and HeightMap take one channel of it: {\"texture\": path, "
                           "\"channel\": \"G\"} (red by default; an ORM's roughness is G and metallic B; \"invert\": true for a "
                           "smoothness map).";
        tool.inputSchema = Schema({ { "name", Property("string", "The file's name without .material, e.g. \"M_Gold\"") },
            { "folder", Property("string", "Where under Assets/, e.g. \"Materials\" (made if missing; default: Assets/ itself)") },
            { "properties", Property("object", "Values by property name, e.g. {\"BaseColor\": [1, 0.75, 0.2], \"Metallic\": 1, "
                                               "\"Roughness\": 0.3}") } }, { "name" });
        tool.run = [context](const Json::Value& args) {
            std::string why, folder;
            if (!AgentAssetPath(args["folder"].asString(), folder, why))
                return McpResult::Error(why);
            std::string name = args["name"].asString();
            for (char& c : name)
                if (std::string("<>:\"/\\|?*").find(c) != std::string::npos || uint8_t(c) < 32)
                    c = '_';
            while (!name.empty() && (name.back() == '.' || name.back() == ' '))
                name.pop_back();
            if (name.empty())
                return McpResult::Error("The material needs a name.");
            MaterialAsset material;
            if (args.isMember("properties"))
            {
                // A texture named by its path: its GUID, as the file keeps it.
                Json::Value properties = args["properties"];
                const AssetDatabase* assets = context.assets ? context.assets() : nullptr;
                if (properties.isObject())
                    for (const std::string& key : properties.getMemberNames())
                    {
                        Json::Value& text = properties[key].isObject() ? properties[key]["texture"] : properties[key];
                        if (text.isString() && assets)
                            if (const AssetRecord* record = assets->FindByPath(text.asString()))
                                text = record->guid.ToString();
                    }
                std::string error;
                if (!ReadMaterialValues(properties, material.values, error))
                    return McpResult::Error("The properties: " + error + ".");
            }
            std::string path;
            if (!context.createMaterial || !context.createMaterial(folder, name, material, path, why))
                return McpResult::Error(why.empty() ? std::string("Couldn't make the material (get_console says why).") : why);
            donut::log::info("Agent: made material %s", path.c_str());
            Json::Value out(Json::objectValue);
            out["path"] = path;
            return Done("Create Material", out);
        };
        server.AddTool(tool);

        tool.name = "delete_assets";
        tool.description = "Asks the user to delete assets (files or folders under Assets/): the editor shows them its Delete prompt, "
                           "naming you. Returns at once; list_assets afterwards says whether they did. Deleting objects from the "
                           "scene is delete_objects.";
        tool.inputSchema = Schema({ { "paths", IdsProperty("The assets' paths under Assets/, e.g. [\"Prefabs/Coin.prefab\"]") } },
            { "paths" });
        tool.run = [context](const Json::Value& args) {
            std::vector<std::string> paths;
            std::string why;
            for (const Json::Value& path : args["paths"])
            {
                std::string tidy;
                if (!AgentAssetPath(path.asString(), tidy, why))
                    return McpResult::Error(why);
                if (tidy.empty())
                    return McpResult::Error("Not the whole Assets folder.");
                paths.push_back(tidy);
            }
            if (paths.empty())
                return McpResult::Error("Name the assets to delete.");
            if (!context.requestDelete || !context.requestDelete(paths, why))
                return McpResult::Error(why.empty() ? std::string("Can't ask to delete here.") : why);
            return Done("Asked the user to delete " + std::to_string(paths.size()) + (paths.size() == 1 ? " asset" : " assets"));
        };
        server.AddTool(tool);
    }
}
