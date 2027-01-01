// RayEngine - component reflection.
// Copyright (c) 2026 RayEngine contributors.

#include "scene/ComponentReflection.h"
#include "scene/Theme.h"

#include "scene/ValueComponents.h"

#include <unordered_map>
#include <algorithm>
#include <unordered_set>

namespace ray
{
    Json::Value OverrideOf(flecs::entity instance, const std::string& componentId, const std::string& field)
    {
        return SceneDocument::OverrideOf(instance, componentId, field);
    }

    const std::vector<std::string>& AddComponentGroups()
    {
        static const std::vector<std::string> groups = { "Rendering", "Lights", "Atmosphere", "Environment", "Effects", "Post Processing",
            "Audio", "Physics", "Animation", "UI", "Gameplay", "Project" };
        return groups;
    }

    std::string AddComponentGroupOf(const std::string& type)
    {
        static const std::unordered_map<std::string, std::string> groups = {
            { "StaticMesh", "Rendering" }, { "MaterialSlots", "Rendering" }, { "Camera", "Rendering" }, { "CameraPath", "Rendering" }, { "CameraKey", "Rendering" },
            { "DirectionalLight", "Lights" }, { "PointLight", "Lights" }, { "SpotLight", "Lights" },
            { "Sky", "Atmosphere" }, { "Clouds", "Atmosphere" }, { "HeightFog", "Atmosphere" }, { "Wind", "Atmosphere" },
            { "Water", "Environment" }, { "Terrain", "Environment" },
            { "ParticleEmitter", "Effects" }, { "Decal", "Effects" }, { "Volume", "Effects" }, { "MaterialPreview", "Rendering" }, { "Saved", "Gameplay" },
            { "SoundSource", "Audio" }, { "SoundListener", "Audio" },
            { "Exposure", "Post Processing" }, { "ToneMapping", "Post Processing" }, { "Bloom", "Post Processing" },
            { "PostShader", "Post Processing" }, { "ComputePass", "Effects" }, { "SurfaceEffect", "Atmosphere" }, { "WhiteBalance", "Post Processing" }, { "ColourAdjustments", "Post Processing" },
            { "ChannelMixer", "Post Processing" }, { "LiftGammaGain", "Post Processing" }, { "ShadowsMidtonesHighlights", "Post Processing" },
            { "SplitToning", "Post Processing" }, { "ColourLookup", "Post Processing" }, { "Vignette", "Post Processing" },
            { "ChromaticAberration", "Post Processing" }, { "FilmGrain", "Post Processing" }, { "LensDistortion", "Post Processing" },
            { "DepthOfField", "Post Processing" }, { "AspectRatio", "Post Processing" }, { "HeatHaze", "Post Processing" }, { "LensFlare", "Post Processing" },
            { "Collider", "Physics" }, { "Rigidbody", "Physics" }, { "Character", "Physics" }, { "NavAgent", "Physics" },
            { "Animator", "Animation" }, { "Socket", "Animation" }, { "BlendShapes", "Animation" },
            { "Screen", "UI" }, { "UiRect", "UI" }, { "Panel", "UI" }, { "UiImage", "UI" }, { "Label", "UI" }, { "Button", "UI" },
            { "Toggle", "UI" }, { "Slider", "UI" }, { "ProgressBar", "UI" }, { "ScrollView", "UI" }, { "UiList", "UI" },
            { "TextField", "UI" }, { "UiFollow", "UI" }, { "GameCredits", "UI" },
        };
        const auto found = groups.find(type);
        if (found != groups.end())
            return found->second;
        // The project's own (its code's components: 2026-11-16, "whatever name signifies best
        // that these are developer-added components").
        const ValueType* value = FindValueType(type);
        return value && value->fromProjectCode ? std::string("Project") : std::string();
    }

    std::vector<std::pair<std::string, std::string>> AddableComponents()
    {
        std::vector<std::pair<std::string, std::string>> types = {
            { "StaticMesh", "Static Mesh" },
            { "MaterialSlots", "Materials" },
            { "HeightFog", "Fog" },   // ("HeightFog" in files, so older ones still read; 2026-10-14: "Fog")
            { "DirectionalLight", "Directional Light" },   // the sun (lights and sky L1)
            { "PointLight", "Point Light" },               // lamps and torches (L2)
            { "SpotLight", "Spot Light" },
            { "Sky", "Sky" },                              // the procedural sky (K2)
            { "Clouds", "Clouds" },                        // a cloud layer (K4a, 2026-10-21)
            { "Exposure", "Exposure" },                    // post effects (2026-10-15)
            { "ToneMapping", "Tone Mapping" },
            { "Bloom", "Bloom" },
            { "PostShader", "Post Shader" },                // a full-screen effect of the project's own (2026-11-16)
            { "ComputePass", "Compute Pass" },              // GPU work of the project's own (decision 0024, 2026-12-21)
            { "SurfaceEffect", "Surface Effect" },            // a step of the project's own after every surface's shader (2026-11-26)
            { "WhiteBalance", "White Balance" },           // colour grading and lens effects (2026-10-27)
            { "ColourAdjustments", "Colour Adjustments" },
            { "ChannelMixer", "Channel Mixer" },
            { "LiftGammaGain", "Lift Gamma Gain" },
            { "ShadowsMidtonesHighlights", "Shadows Midtones Highlights" },
            { "SplitToning", "Split Toning" },
            { "ColourLookup", "Colour Lookup" },
            { "Vignette", "Vignette" },
            { "ChromaticAberration", "Chromatic Aberration" },
            { "FilmGrain", "Film Grain" },
            { "LensDistortion", "Lens Distortion" },
            { "DepthOfField", "Depth of Field" },
            { "AspectRatio", "Aspect Ratio" },             // the film look (2026-10-27)
            { "HeatHaze", "Heat Haze" },
            { "LensFlare", "Lens Flare" },
            { "Wind", "Wind" },
            { "Water", "Water" },                          // water plan W3 (2026-10-16)
            { "ParticleEmitter", "Particle Emitter" },     // particles P1 (2026-10-30)
            { "Terrain", "Terrain" },                      // terrain T1 (2026-10-17)
            { "Volume", "Volume" },                        // a box a volume shader fills (decision 0025, 2026-12-23)
            { "Decal", "Decal" },                          // decals D1 (2026-11-14)
            { "MaterialPreview", "Material Preview" },     // the import preview's spheres (2026-11-22)
            { "Saved", "Saved" },                          // saving (2026-11-22)
            { "Collider", "Collider" },                    // physics PH1 (2026-10-20)
            { "Rigidbody", "Rigidbody" },
            { "Character", "Character" },                  // physics PH5
            { "NavAgent", "Nav Agent" },                   // navigation N3 (2026-11-24)
            { "Camera", "Camera" },
            { "CameraPath", "Camera Path" },               // filming (docs/plans/video.md, 2026-12-23)
            { "CameraKey", "Camera Key" },
            { "Animator", "Animator" },                    // animation A2 (2026-10-28)
            { "Socket", "Socket" },                        // animation A4
            { "BlendShapes", "Blend Shapes" },             // a face's (docs/plans/blend-shapes.md)
            { "Screen", "Screen" },                        // game UI U1 (docs/plans/ui.md)
            { "UiRect", "Rect" },
            { "Panel", "Panel" },
            { "UiImage", "Image" },
            // The game UI's text and controls (U2 to U6a: until 2026-11-16 only Create > UI made them,
            // which left Follow in World, made no other way, with no way to add it; "I dont see
            // a follow in world component selectable in the add component list").
            { "Label", "Text" },
            { "Button", "Button" },
            { "Toggle", "Toggle" },
            { "Slider", "Slider" },
            { "ProgressBar", "Progress Bar" },
            { "ScrollView", "Scroll View" },
            { "UiList", "List" },
            { "UiFollow", "Follow in World" },
            { "TextField", "Text Field" },
            { "GameCredits", "Credits" },   // (on a Text: the game's credits; 2026-11-20)
            // Sound S2.
            { "SoundSource", "Sound Source" },
            { "SoundListener", "Sound Listener" },
        };
        // The project's own components (gameplay G2), after the engine's.
        for (const ValueType& value : ValueTypes())
            if (value.fromProjectCode && !value.retired)
                types.emplace_back(value.type, value.label);
        return types;
    }

    std::string ComponentLabel(const std::string& type)
    {
        for (const auto& [t, label] : AddableComponents())
            if (t == type)
                return label;
        return type;
    }

    std::string FieldOrigin(flecs::entity instance, const std::string& componentId, const std::string& field)
    {
        const flecs::entity prefab = instance.target(flecs::IsA);
        const PrefabInfo* info = prefab ? prefab.try_get<PrefabInfo>() : nullptr;
        if (!info)
            return {};
        const auto it = info->origins.find(componentId + "/" + field);
        return it != info->origins.end() ? it->second : std::string();
    }

    static std::string GuidText(const Guid& guid)
    {
        return guid.IsNull() ? std::string() : guid.ToString();
    }

    const ValueField& AnimatedFieldSpec()
    {
        static const ValueField spec = { "animated", "Animated", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "",
            "This mesh has a skeleton. On: an Animator (on this object or one above it) moves it, and each placement has its "
            "own copy of the mesh. Off: it's a still mesh, in the pose an Animator above it holds (Mode Hold Pose) or else its "
            "rest pose, and all its placements share one copy (no extra memory, nothing to do each frame)." };
        return spec;
    }

    void MarkMeshFields(std::vector<ComponentView>& components, const std::function<bool(const Guid& mesh)>& skinned)
    {
        for (ComponentView& component : components)
        {
            if (component.type != "StaticMesh")
                continue;
            const FieldView* mesh = nullptr;
            for (const FieldView& field : component.fields)
                if (field.name == "mesh")
                    mesh = &field;
            const std::optional<Guid> guid = mesh && !mesh->mixed && mesh->value.isString() ? Guid::Parse(mesh->value.asString()) : std::nullopt;
            const bool shown = guid && skinned && skinned(*guid);
            for (FieldView& field : component.fields)
                if (field.name == "animated")
                    field.hidden = !shown;
        }
    }

    // The prefab's value of a field ("" when the prefab doesn't set it).
    static Json::Value PrefabValue(flecs::entity prefab, const std::string& type, const std::string& field)
    {
        if (type == "StaticMesh")
        {
            const MeshAsset* mesh = prefab.try_get<MeshAsset>();
            if (field == "animated")
                return mesh ? mesh->animated : true;
            return GuidText(mesh ? mesh->mesh : Guid());
        }
        if (type == "MaterialSlots")
            if (const MaterialSlots* slots = prefab.try_get<MaterialSlots>())
                if (const auto it = slots->slots.find(field); it != slots->slots.end())
                    return GuidText(it->second);
        if (const ValueType* value = FindValueType(type))
        {
            const PrefabInfo* info = prefab.try_get<PrefabInfo>();
            const auto it = info ? info->values.find(type) : std::map<std::string, Json::Value>::const_iterator();
            if (info && it != info->values.end() && it->second.isMember(field))
                return it->second[field];
            if (const ValueField* f = FindValueField(*value, field))
                return DefaultValue(*f);
        }
        return "";
    }

    bool FindField(flecs::entity instance, const std::string& type, const std::string& field, std::string& componentId,
        Json::Value& prefabValue)
    {
        const flecs::entity prefab = instance.target(flecs::IsA);
        const PrefabInfo* info = prefab ? prefab.try_get<PrefabInfo>() : nullptr;
        if (!info)
            return false;
        const auto id = info->componentIds.find(type);
        if (id != info->componentIds.end() && !SceneDocument::IsRemoved(instance, id->second))
        {
            componentId = id->second;
            prefabValue = PrefabValue(prefab, type, field);
            return true;
        }
        // One the instance added: no prefab value.
        for (const auto& [added, fields] : SceneDocument::AddedComponents(instance))
            if (ComponentData{ added }.Type() == type)
            {
                componentId = added;
                prefabValue = "";
                if (const ValueType* value = FindValueType(type))
                    if (const ValueField* f = FindValueField(*value, field))
                        prefabValue = DefaultValue(*f);
                return true;
            }
        return false;
    }

    std::vector<ComponentView> InspectInstance(flecs::entity instance, const MeshSlotNames& meshSlots, const ShaderFieldSpecs& shaderFields)
    {
        std::vector<ComponentView> components;
        const flecs::entity prefab = instance.target(flecs::IsA);
        const PrefabInfo* info = prefab ? prefab.try_get<PrefabInfo>() : nullptr;
        if (!info)
            return components;
        const std::map<std::string, Json::Value> added = SceneDocument::AddedComponents(instance);

        // A component of the prefab, or one the instance added (then `addedFields` are its values).
        auto view = [&](const std::string& type, const std::string& label, const Json::Value* addedFields,
                        const std::string& addedId) -> ComponentView* {
            ComponentView component;
            component.type = type;
            component.label = label;
            if (addedFields)
            {
                component.componentId = addedId;
                component.added = true;
            }
            else
            {
                const auto id = info->componentIds.find(type);
                if (id == info->componentIds.end())
                    return nullptr;
                component.componentId = id->second;
                component.removed = SceneDocument::IsRemoved(instance, id->second);
            }
            components.push_back(std::move(component));
            return &components.back();
        };
        auto field = [&](ComponentView& component, const std::string& name, const std::string& label, FieldKind kind,
                         const Json::Value& prefabValue, const Json::Value* addedFields) {
            FieldView f;
            f.name = name;
            f.label = label;
            f.kind = kind;
            if (addedFields)
            {
                // An added component's own value; there is nothing in the prefab to differ from.
                f.value = addedFields->isMember(name) ? (*addedFields)[name] : Json::Value("");
                f.prefabValue = "";
            }
            else
            {
                f.prefabValue = prefabValue;
                const Json::Value own = component.removed ? Json::Value() : OverrideOf(instance, component.componentId, name);
                f.overridden = !own.isNull();
                f.value = f.overridden ? own : prefabValue;
            }
            component.overridden = component.overridden || f.overridden;
            component.fields.push_back(std::move(f));
        };
        auto slotFields = [&](ComponentView& slots, const Json::Value* addedFields) {
            // One field per slot of the mesh the instance draws, plus any the prefab or the
            // instance names that the mesh doesn't have (kept, so they can be seen and reverted).
            std::vector<std::string> names;
            if (const MeshAsset* mesh = instance.try_get<MeshAsset>(); mesh && !mesh->mesh.IsNull() && meshSlots)
                names = meshSlots(mesh->mesh);
            if (!addedFields)
            {
                if (const MaterialSlots* prefabSlots = prefab.try_get<MaterialSlots>())
                    for (const auto& [name, guid] : prefabSlots->slots)
                        names.push_back(name);
                if (const InstanceDetails* details = SceneDocument::OwnerOf(instance).try_get<InstanceDetails>())
                    if (const auto own = details->overrides.find(SceneDocument::ComponentAddress(instance, slots.componentId));
                        own != details->overrides.end())
                        for (const std::string& name : own->second.getMemberNames())
                            names.push_back(name);
            }
            else
                for (const std::string& name : addedFields->getMemberNames())
                    names.push_back(name);
            // The mesh's slots first (as its sidecar lists them), then the rest; each once.
            std::vector<std::string> unique;
            for (const std::string& name : names)
                if (std::find(unique.begin(), unique.end(), name) == unique.end())
                    unique.push_back(name);
            for (const std::string& name : unique)
                field(slots, name, name, FieldKind::MaterialAsset, PrefabValue(prefab, "MaterialSlots", name), addedFields);
        };

        // A value component's fields (Height Fog), in the order ValueComponents lists them.
        auto valueFields = [&](ComponentView& component, const ValueType& type, const Json::Value* addedFields) {
            for (const ValueField& vf : type.fields)
            {
                if (vf.kind == ValueKind::Id)
                    continue;   // (the engine's own: the Terrain's data file)
                FieldKind kind = FieldKind::Number;
                switch (vf.kind)
                {
                case ValueKind::Text: kind = FieldKind::Text; break;
                case ValueKind::Texture: kind = FieldKind::TextureAsset; break;
                case ValueKind::Lookup: kind = FieldKind::LookupAsset; break;
                case ValueKind::Font: kind = FieldKind::FontAsset; break;
                case ValueKind::Object: kind = FieldKind::ObjectRef; break;
                case ValueKind::Clip: kind = FieldKind::ClipAsset; break;
                case ValueKind::Bone: kind = FieldKind::Bone; break;
                case ValueKind::Heightmap: kind = FieldKind::HeightmapAsset; break;
                case ValueKind::List: kind = FieldKind::List; break;
                case ValueKind::Id: break;
                case ValueKind::Prefab: kind = FieldKind::PrefabAsset; break;   // (a project component's: G3)
                case ValueKind::Scene: kind = FieldKind::SceneAsset; break;     // (a project component's: GB1)
                case ValueKind::Sound: kind = FieldKind::SoundAsset; break;     // (a project component's: sound S1b)
                case ValueKind::LayerRef: kind = FieldKind::Text; break;   // (only inside list entries)
                case ValueKind::Vector: kind = FieldKind::Vector; break;
                case ValueKind::Mesh: kind = FieldKind::MeshAsset; break;   // (the Collider's Collision Mesh)
                case ValueKind::Toggle: kind = FieldKind::Toggle; break;
                case ValueKind::Colour: kind = FieldKind::Colour; break;
                case ValueKind::Whole: kind = FieldKind::Whole; break;
                case ValueKind::Choice: kind = FieldKind::Choice; break;
                case ValueKind::Material: kind = FieldKind::MaterialAsset; break;
                case ValueKind::Shader: kind = FieldKind::Shader; break;
                case ValueKind::Number: break;
                }
                field(component, vf.name, vf.label, kind, addedFields ? DefaultValue(vf) : PrefabValue(prefab, type.type, vf.name), addedFields);
                FieldView& made = component.fields.back();
                made.spec = &vf;
                if (addedFields && !addedFields->isMember(vf.name))
                    made.value = DefaultValue(vf);   // (an added one written before this field existed)
                // Its link to a Theme value (game UI U4b), kept beside it as "<field>@theme".
                if (ThemableType(type) && ThemableField(vf))
                {
                    made.themable = true;
                    const std::string linkName = std::string(vf.name) + kThemeLinkSuffix;
                    Json::Value link;
                    if (addedFields)
                        link = addedFields->isMember(linkName) ? (*addedFields)[linkName] : Json::Value("");
                    else
                    {
                        const Json::Value own = component.removed ? Json::Value() : OverrideOf(instance, component.componentId, linkName);
                        link = own.isNull() ? PrefabValue(prefab, type.type, linkName) : own;
                        made.overridden = made.overridden || !own.isNull();
                        component.overridden = component.overridden || !own.isNull();
                    }
                    made.themeLink = link.isString() ? link.asString() : std::string();
                }
            }
            // Fields shown only while another has a value (Quality = Custom), judged by what this
            // instance has (InspectInstances shows them if any selected instance does).
            Json::Value values(Json::objectValue);
            for (const FieldView& made : component.fields)
                if (made.spec)
                    values[made.name] = made.value;
            for (FieldView& made : component.fields)
                if (made.spec)
                    made.hidden = !FieldShown(type, *made.spec, values);

            // The settings of the shader it holds (decision 0006: the Sky's, the Water's), after its
            // own fields: one field each, "shader.<Property>", built from the shader's header.
            const char* named = NamedFieldPrefix(type);
            if (!shaderFields || !named)
                return;
            Guid shader;
            for (const FieldView& made : component.fields)
                if (made.kind == FieldKind::Shader && made.value.isString())
                    if (const std::optional<Guid> guid = Guid::Parse(made.value.asString()))
                        shader = *guid;
            std::vector<ShaderFieldSpec> settings;
            if (HoldsShaderSettings(type))
                settings = shaderFields(type.type, shader);
            else
            {
                // (Blend Shapes: those of the first mesh with any, on the object or below it.)
                std::vector<flecs::entity> look = { instance };
                while (!look.empty() && settings.empty())
                {
                    const flecs::entity entity = look.back();
                    look.pop_back();
                    if (const MeshAsset* mesh = entity.try_get<MeshAsset>())
                        settings = shaderFields(type.type, mesh->mesh);
                    std::vector<flecs::entity> children;
                    SceneWorld::ForEachChild(entity, [&](flecs::entity child) { children.push_back(child); });
                    look.insert(look.end(), children.rbegin(), children.rend());
                }
            }
            for (const ShaderFieldSpec& setting : settings)
            {
                const std::string name = std::string(named) + setting.property;
                Json::Value prefabValue = addedFields ? setting.defaultValue : PrefabValue(prefab, type.type, name);
                if (!addedFields && prefabValue.isString() && prefabValue.asString().empty() && setting.kind != FieldKind::TextureAsset)
                    prefabValue = setting.defaultValue;   // (the prefab doesn't set it: the shader's default)
                field(component, name, setting.label, setting.kind, prefabValue, addedFields);
                FieldView& made = component.fields.back();
                if (addedFields && !addedFields->isMember(name))
                    made.value = setting.defaultValue;
                auto owned = std::make_shared<OwnedFieldSpec>();
                owned->name = name;
                owned->label = setting.label;
                owned->tooltip = setting.tooltip;
                owned->format = "%.3f";
                owned->spec.name = owned->name.c_str();
                owned->spec.label = owned->label.c_str();
                owned->spec.kind = setting.kind == FieldKind::Colour ? ValueKind::Colour
                    : setting.kind == FieldKind::Toggle               ? ValueKind::Toggle
                                                                      : ValueKind::Number;
                owned->spec.min = setting.min;
                owned->spec.max = setting.max;
                owned->spec.speed = setting.max > setting.min ? std::max((setting.max - setting.min) * 0.0005f, 0.001f) : 0.01f;   // (as the material Inspector)
                owned->spec.format = owned->format.c_str();
                owned->spec.tooltip = owned->tooltip.c_str();
                made.owned = owned;
                made.spec = &owned->spec;
                made.section = setting.section;
                made.sectionClosed = setting.sectionClosed;
                made.sectionSwitch = setting.sectionSwitch.empty() ? std::string() : std::string(named) + setting.sectionSwitch;
                made.isSectionSwitch = setting.isSectionSwitch;
            }
            // Settings another leaves unused right now: greyed out, saying why (ignoredWhen: a
            // toggle that's on; ignoredUnless: a toggle that's off; ignoredWith: a texture that's set).
            auto valueOf = [&](const std::string& property) -> const FieldView* {
                for (const FieldView& made : component.fields)
                    if (made.name == std::string(named) + property)
                        return &made;
                return nullptr;
            };
            auto labelOf = [&](const std::string& property) {
                for (const ShaderFieldSpec& setting : settings)
                    if (setting.property == property)
                        return setting.label;
                return property;
            };
            for (const ShaderFieldSpec& setting : settings)
            {
                FieldView* made = nullptr;
                for (FieldView& field : component.fields)
                    if (field.name == std::string(named) + setting.property)
                        made = &field;
                if (!made)
                    continue;
                if (!setting.ignoredWhen.empty())
                    if (const FieldView* toggle = valueOf(setting.ignoredWhen))
                        if ((toggle->value.isBool() && toggle->value.asBool()) || (toggle->value.isNumeric() && toggle->value.asDouble() != 0.0))
                            made->ignoredBecause = "Not used while " + labelOf(setting.ignoredWhen) + " is on.";
                if (!setting.ignoredUnless.empty())
                    if (const FieldView* toggle = valueOf(setting.ignoredUnless))
                        if ((toggle->value.isBool() && !toggle->value.asBool()) || (toggle->value.isNumeric() && toggle->value.asDouble() == 0.0))
                            made->ignoredBecause = "Not used while " + labelOf(setting.ignoredUnless) + " is off.";
                if (!setting.ignoredWith.empty())
                    if (const FieldView* map = valueOf(setting.ignoredWith))
                        if (map->value.isString() && !map->value.asString().empty())
                            made->ignoredBecause = "Not used: " + labelOf(setting.ignoredWith) + " sets it.";
            }
        };

        // Static Mesh's Animated (animation A3): on unless set off; hidden until MarkMeshFields
        // finds the mesh skinned (it means nothing for other meshes).
        auto animatedField = [&](ComponentView& component, const Json::Value& prefabValue, const Json::Value* addedFields) {
            field(component, "animated", "Animated", FieldKind::Toggle, prefabValue, addedFields);
            FieldView& made = component.fields.back();
            made.spec = &AnimatedFieldSpec();
            if (!made.value.isBool() && !made.mixed)
                made.value = true;
            if (!made.prefabValue.isBool())
                made.prefabValue = true;
            made.hidden = true;
        };

        // The prefab's components, in its order (reordered in prefab edit mode; by default Static
        // Mesh, then Materials). Static Mesh: which mesh to draw. Materials: "MaterialSlots" in files,
        // which overrides point at (2026-10-11).
        for (const std::string& id : info->componentOrder)
        {
            const std::string type = ComponentData{ id }.Type();
            if (type == "StaticMesh")
            {
                if (ComponentView* mesh = view("StaticMesh", "Static Mesh", nullptr, ""))
                {
                    field(*mesh, "mesh", "Mesh", FieldKind::MeshAsset, PrefabValue(prefab, "StaticMesh", "mesh"), nullptr);
                    animatedField(*mesh, PrefabValue(prefab, "StaticMesh", "animated"), nullptr);
                }
            }
            else if (type == "MaterialSlots")
            {
                if (ComponentView* slots = view("MaterialSlots", "Materials", nullptr, ""))
                    slotFields(*slots, nullptr);
            }
            else if (const ValueType* value = FindValueType(type))
            {
                if (ComponentView* component = view(type, value->label, nullptr, ""))
                    valueFields(*component, *value, nullptr);
            }
        }
        // Components the instance added, after the prefab's (Unity lists them last too), Static Mesh and
        // Materials first as in a prefab.
        for (const std::string& id : SceneDocument::AddedComponentOrder(added))
        {
            const Json::Value& fields = added.at(id);
            const std::string type = ComponentData{ id }.Type();
            if (type == "StaticMesh")
            {
                if (ComponentView* mesh = view(type, "Static Mesh", &fields, id))
                {
                    field(*mesh, "mesh", "Mesh", FieldKind::MeshAsset, "", &fields);
                    animatedField(*mesh, true, &fields);
                }
            }
            else if (type == "MaterialSlots")
            {
                if (ComponentView* slots = view(type, "Materials", &fields, id))
                    slotFields(*slots, &fields);
            }
            else if (const ValueType* value = FindValueType(type))
            {
                if (ComponentView* component = view(type, value->label, &fields, id))
                    valueFields(*component, *value, &fields);
            }
        }
        return components;
    }

    SelectionView InspectInstances(const std::vector<flecs::entity>& instances, const MeshSlotNames& meshSlots, const ShaderFieldSpecs& shaderFields)
    {
        SelectionView result;
        if (instances.empty())
            return result;

        // One view per distinct look: per prefab for plain instances, per instance for those with
        // overrides (or a missing prefab). 100,000 selected rocks are one view.
        std::vector<std::vector<ComponentView>> views;
        std::unordered_set<flecs::entity_t> prefabsSeen;
        for (flecs::entity instance : instances)
        {
            const flecs::entity prefab = instance.target(flecs::IsA);
            if (prefab && !SceneDocument::OwnerOf(instance).has<InstanceDetails>() && !prefabsSeen.insert(prefab.id()).second)
                continue;
            views.push_back(InspectInstance(instance, meshSlots, shaderFields));
        }
        if (views.size() == 1)
        {
            result.components = std::move(views[0]);
            return result;
        }

        // A component type is shown if every view has it; any left out means something is hidden.
        auto find = [](std::vector<ComponentView>& view, const std::string& type) -> ComponentView* {
            for (ComponentView& component : view)
                if (component.type == type)
                    return &component;
            return nullptr;
        };
        std::unordered_set<std::string> allTypes;
        for (const std::vector<ComponentView>& view : views)
            for (const ComponentView& component : view)
                allTypes.insert(component.type);

        for (const ComponentView& first : views[0])
        {
            std::vector<ComponentView*> same;
            for (size_t v = 1; v < views.size(); ++v)
                if (ComponentView* other = find(views[v], first.type); other && other->removed == first.removed)
                    same.push_back(other);   // (removed on some and not others: hidden, as Unity does)
            if (same.size() != views.size() - 1)
                continue;
            ComponentView merged = first;
            merged.fields.clear();
            for (const ComponentView* other : same)
            {
                merged.overridden = merged.overridden || other->overridden;
                merged.added = merged.added && other->added;
                if (other->componentId != merged.componentId)
                    merged.componentId.clear();   // differs per prefab: edits find it by type
            }
            for (const FieldView& field : first.fields)
            {
                FieldView mergedField = field;
                bool everywhere = true;
                for (const ComponentView* other : same)
                {
                    const auto it = std::find_if(other->fields.begin(), other->fields.end(),
                        [&](const FieldView& f) { return f.name == field.name; });
                    if (it == other->fields.end())
                    {
                        everywhere = false;
                        break;
                    }
                    mergedField.overridden = mergedField.overridden || it->overridden;
                    mergedField.mixed = mergedField.mixed || it->value != field.value;
                    mergedField.prefabMixed = mergedField.prefabMixed || it->prefabValue != field.prefabValue;
                    mergedField.hidden = mergedField.hidden && it->hidden;   // shown if any instance shows it
                }
                if (!everywhere)
                    continue;   // a slot only some of the meshes have
                if (mergedField.mixed)
                    mergedField.value = Json::Value();
                if (mergedField.prefabMixed)
                    mergedField.prefabValue = Json::Value();
                merged.fields.push_back(std::move(mergedField));
            }
            allTypes.erase(first.type);
            result.components.push_back(std::move(merged));
        }
        result.someHidden = !allTypes.empty();
        return result;
    }

    bool FieldValuesInterchange(FieldKind fromKind, const std::string& fromName, FieldKind toKind, const std::string& toName)
    {
        if (fromKind != toKind)
            return false;
        switch (fromKind)
        {
        case FieldKind::Choice:
        case FieldKind::Shader:
        case FieldKind::List:
        case FieldKind::Bone:
        case FieldKind::ObjectRef:
            return fromName == toName;
        default:
            return true;
        }
    }
}
