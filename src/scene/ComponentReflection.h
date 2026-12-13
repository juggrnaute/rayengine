// RayEngine - component reflection: how the editor (and later agents, through the MCP server)
// sees an instance's prefab components, field by field, without knowing each component's C++
// type. Each field comes with the instance's value, the prefab's value and whether the instance
// overrides it, as the JSON values the files hold, so the Inspector is generated from this list
// and every edit becomes an override (SceneDocument::SetOverride) or a revert.
//
// Adding a component to the Inspector means describing it here, once.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "scene/SceneDocument.h"
#include "scene/ValueComponents.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ray
{
    // What a field holds, so the Inspector knows how to edit it. More kinds (numbers, colours,
    // toggles) arrive with the components that need them.
    enum class FieldKind
    {
        MeshAsset,      // a mesh asset's GUID
        MaterialAsset,  // a material asset's GUID; "" = none here (the mesh's own assignment)
        Number,         // a value component's number (ValueField says its range and step)
        Colour,         // three numbers, linear
        Toggle,         // true or false
        Whole,          // a whole number (ValueField says its range)
        Choice,         // one of a list of names (ValueField::choices)
        Shader,         // a surface shader's GUID ("": the component's own); ValueField::choices says which fit
        TextureAsset,   // a texture asset's GUID ("" none): a shader setting (decision 0006)
        // Terrain T1:
        Text,           // a short text
        HeightmapAsset, // a texture asset's or a .raw/.r16 file's GUID ("" none)
        List,           // a list of entries (ValueField::entries says their fields); edited and overridden whole
        // Gameplay G3 (a project's components):
        Vector,         // three numbers that aren't a colour (a position, a direction)
        PrefabAsset,    // a prefab asset's GUID ("" none)
        // Game builds GB1 (a project's components):
        SceneAsset,     // a scene asset's GUID ("" none)
        SoundAsset,     // a sound asset's GUID ("" none): a project component's ray::SoundRef
        // Post effects (2026-10-27):
        LookupAsset,    // a colour lookup table's (.cube) GUID ("" none)
        FontAsset,      // a font's (.ttf, .otf) GUID ("": the engine's own)
        ObjectRef,      // an object in the scene (UI U3b: a project component's ray::Object or ray::Ref<T>), a reference (ValueKind::Object)
        // Animation A2:
        ClipAsset,      // an animation clip's GUID ("" none): one of a mesh file's clips
        // Animation A4:
        Bone,           // a bone's name, of the skeleton the object hangs on
    };

    // One of a shader's settings as a component field (decision 0006), from the shader's header:
    // the Inspector's label, kind, default, range and tooltip.
    struct ShaderFieldSpec
    {
        std::string property;           // "Haze" (the field is "shader.Haze")
        std::string label;              // "Haze"
        FieldKind kind = FieldKind::Number;   // Number, Colour, Toggle or TextureAsset
        Json::Value defaultValue;
        float min = 0.f, max = 0.f;     // 0, 0: no range
        std::string tooltip;
        std::string ignoredWith;        // a texture setting whose texture, when set, takes this one's place
        std::string ignoredWhen;        // a toggle setting that, while on, leaves this one unused
        std::string ignoredUnless;      // a toggle setting that, while off, leaves this one unused
        std::string section;            // a heading the Inspector shows before it (the shader's [Section] line)
        bool sectionClosed = false;     // that heading folded at first
        std::string sectionSwitch;      // that heading's checkbox: a toggle setting ("" none; `switch` on the line)
        bool isSectionSwitch = false;   // this setting is a heading's checkbox (no row of its own)
    };
    // The settings of the shader a component holds: its type ("Sky") and its Shader field's value
    // (null: the component's own). Empty: none (or the shader isn't known).
    using ShaderFieldSpecs = std::function<std::vector<ShaderFieldSpec>(const std::string& type, const Guid& shader)>;
    // What a shader setting's field keeps for its Inspector (FieldView::spec points into it).
    struct OwnedFieldSpec
    {
        std::string name, label, format, tooltip;
        ValueField spec{};
    };

    // Whether a value copied from one field (its kind and name) can be pasted into another (the
    // Inspector's Copy Value and Paste Value): fields of the same kind, for kinds whose values mean the
    // same anywhere (a number, a whole number, a switch, a colour, three numbers, a text, an asset of
    // one type); a choice, a shader, a list, a bone or an object reference only into the field of the
    // same name (their values belong to that field's own list).
    bool FieldValuesInterchange(FieldKind fromKind, const std::string& fromName, FieldKind toKind, const std::string& toName);

    struct FieldView
    {
        std::string name;               // as in files and overrides: "mesh", or a slot's name
        std::string label;              // for the Inspector: "Mesh"
        FieldKind kind = FieldKind::MeshAsset;
        Json::Value value;              // what the instance has: its override, or the prefab's
        Json::Value prefabValue;        // what the prefab has ("" when it doesn't set the field)
        bool overridden = false;        // with several instances: any of them overrides it
        bool mixed = false;             // several instances, and their values differ (`value` is null)
        bool prefabMixed = false;       // several instances whose prefabs' values differ
        const struct ValueField* spec = nullptr;    // a value component's field: its range, step, format, tooltip
        bool hidden = false;            // its `shownWhen` condition isn't met (Height Fog's Custom settings)
        std::string ignoredBecause;     // a shader setting another one leaves unused now (greyed out): why
        std::string section;            // a shader setting's heading, shown before it (folding what follows)
        bool sectionClosed = false;     // that heading folded at first
        std::string sectionSwitch;      // that heading's checkbox: the field ("shader.<Property>") it shows, or ""
        bool isSectionSwitch = false;   // this field is a heading's checkbox (no row of its own)
        std::shared_ptr<const OwnedFieldSpec> owned;   // a shader setting's spec (decision 0006), which `spec` points into
        // Game UI U4b: whether it can be linked to a Theme value (a UI component's colour, number or font),
        // and its link ("<theme>/<value id>", "" none: scene/Theme.h), the instance's or its prefab's.
        bool themable = false;
        std::string themeLink;
    };

    struct ComponentView
    {
        std::string type;               // as in files: "StaticMesh"
        std::string label;              // for the Inspector: "Static Mesh"
        std::string componentId;        // what overrides point at: "StaticMesh#5b1d"
        bool overridden = false;        // any field overridden
        bool added = false;             // the instance adds it (its prefab doesn't have it): "+ Added"
        bool removed = false;           // the instance removes its prefab's (shown greyed, with Restore)
        std::vector<FieldView> fields;
    };

    // The component types Add Component offers, with their Inspector labels (more arrive with
    // the components that need them: lights in Milestone 2).
    std::vector<std::pair<std::string, std::string>> AddableComponents();
    // Add Component's groups, in the menu's order (2026-11-16: "organize the components by
    // their type"), and the group a component type is shown under ("" for none of these: listed last).
    // The project's own components (its code's) are under "Project", last.
    const std::vector<std::string>& AddComponentGroups();
    std::string AddComponentGroupOf(const std::string& type);
    // Field kinds and labels of a component type, for an added component's fields.
    std::string ComponentLabel(const std::string& type);

    // Static Mesh's Animated field (animation A3) is shown only for a skinned mesh: unhides it in
    // `components` where `skinned` says the Static Mesh's mesh is one (several selected meshes that
    // differ: hidden).
    void MarkMeshFields(std::vector<ComponentView>& components, const std::function<bool(const Guid& mesh)>& skinned);
    // Its spec (label, tooltip).
    const struct ValueField& AnimatedFieldSpec();

    // The slot names of a mesh asset (from its sidecar), so every slot can be given a material,
    // not only those the prefab sets.
    using MeshSlotNames = std::function<std::vector<std::string>(const Guid& mesh)>;

    // The components an instance (a scene line, or a part of one: the torch of a placed wall)
    // shows, in the Inspector's order: its prefab's (removed ones included, marked), then the
    // ones it adds. Empty for an instance whose prefab is missing.
    std::vector<ComponentView> InspectInstance(flecs::entity instance, const MeshSlotNames& meshSlots,
        const ShaderFieldSpecs& shaderFields = {});

    // Several instances at once (the Inspector with a multi-selection): only the components every
    // one of them has (matched by type, since different prefabs give the same component different
    // IDs), and in those only the fields they all have. A field whose value differs between them is
    // `mixed`. `someHidden` says whether some instances have components left out because others
    // lack them. Instances without overrides look exactly like their prefab, so each prefab is
    // inspected once however many of its instances are selected.
    struct SelectionView
    {
        std::vector<ComponentView> components;
        bool someHidden = false;
    };
    SelectionView InspectInstances(const std::vector<flecs::entity>& instances, const MeshSlotNames& meshSlots,
        const ShaderFieldSpecs& shaderFields = {});

    // The same field on any instance, by component type and field name ("MaterialSlots", "Rock"):
    // instances of different prefabs give the same component different IDs. Fills the component's
    // ID on this instance's prefab and the prefab's value; false if the prefab lacks the component.
    // (For editing a field on every selected instance at once.)
    bool FindField(flecs::entity instance, const std::string& type, const std::string& field, std::string& componentId,
        Json::Value& prefabValue);

    // One field's override on an instance (a scene line or a part): its value, or null if the
    // field isn't overridden.
    Json::Value OverrideOf(flecs::entity instance, const std::string& componentId, const std::string& field);

    // Which level set a prefab's value of a field, for the Inspector's tooltip ("Wall" when the
    // Wall prefab overrides its torch's material; "" when the field's own prefab sets it).
    std::string FieldOrigin(flecs::entity instance, const std::string& componentId, const std::string& field);
}
