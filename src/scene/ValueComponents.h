// RayEngine - value components: components made of plain settings (numbers, colours, switches),
// described once here so files, overrides, the Inspector and the ECS all handle them the same way.
// The first is Height Fog (the fog spike); lights and other settings components follow the same
// pattern. (Static Mesh and Materials, which hold asset references, have their own code.)
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "scene/Flecs.h"

#include "project/Guid.h"
#include <json/json.h>
#include <deque>
#include <functional>
#include <string>
#include <vector>

namespace ray
{
    enum class ValueKind
    {
        Number,     // a float, clamped to [min, max]
        Colour,     // three floats, linear (the Inspector shows them as they look on screen)
        Toggle,     // true or false
        Whole,      // a whole number, clamped to [min, max] (a count: slices, rays)
        Choice,     // one of a list of names (`choices`), saved as the name: "Medium"
        Material,   // a material asset, saved as its GUID ("": none)
        // A surface shader, saved as its GUID ("": the component's own); `choices` names which
        // shaders fit ("Sky", "Water"). The component then holds the shader's settings as fields
        // named "shader.<Property>" (decision 0006), which files, overrides and the Inspector treat
        // as its fields too.
        Shader,
        // Terrain T1 (decision 0007):
        Text,       // a short text (a layer's name)
        Id,         // a text the engine manages (the Terrain's data file); not shown in the Inspector
        Texture,    // a texture asset, saved as its GUID ("": none)
        Heightmap,  // a heightmap image: a texture asset, or a .raw or .r16 file, saved as its GUID ("": none)
        // A list of entries, each an object with the fields `entries` describes, plus an "id" that never
        // changes (so other settings, paint and overrides can point at an entry wherever it moves).
        // Overridden as a whole: an instance's list replaces its prefab's.
        List,
        // Terrain T7 (decision 0009), inside list entries:
        Prefab,     // a prefab asset, saved as its GUID ("": none)
        LayerRef,   // a layer of the same component's `layers` list, saved as its entry's "id" ("": none)
        // Gameplay G3 (a project's components): three numbers that aren't a colour (a position, a
        // direction, an offset), saved as [x, y, z]. (A top-level Prefab field is a prefab picker.)
        Vector,
        // Physics PH3b: a mesh asset, saved as its GUID ("": none).
        Mesh,
        // Game builds GB1 (a project's components): a scene asset, saved as its GUID ("": none).
        Scene,
        // Sound S1b (a project component's ray::SoundRef): a sound asset, saved as its GUID ("": none).
        Sound,
        // Post effects (2026-10-27): a colour lookup table (a .cube file), saved as its GUID ("": none).
        Lookup,
        // Animation A2: an animation clip, saved as its GUID ("": none). Clips live inside mesh files;
        // each file's sidecar lists its clips' GUIDs.
        Clip,
        // Animation A4: a bone of the skeleton the component's object hangs on, saved as its name.
        Bone,
        // Game UI U2: a font (.ttf, .otf), saved as its GUID ("": the engine's own, Inter).
        Font,
        // Game UI U3b (a project's components): an object in the scene, saved as a reference
        // (SceneDocument::ReferenceTo: "~/<part key>" inside the same instance, else its address; ""
        // none); `choices` the component it must have (a ray::Ref<T>'s: "" any object).
        Object,
    };

    // The prefix of a component's shader settings' field names: "shader.Haze" (decision 0006).
    inline constexpr const char* kShaderFieldPrefix = "shader.";
    // The Blend Shapes component's fields, one for each of its mesh's shapes ("shape.Jaw_Open": its weight).
    inline constexpr const char* kShapeFieldPrefix = "shape.";

    // The shader a new Water component starts with: the Water shader (assets/SurfaceShaders.h's
    // kWaterRealisticShader, which a test holds equal).
    inline constexpr const char* kNewWaterShader = "0257e6da404a40329ae372a581c6c708";

    struct ValueField
    {
        const char* name;       // in files and overrides: "attenuationDistance"
        const char* label;      // in the Inspector: "Fog Attenuation Distance"
        ValueKind kind;
        float defaults[3];      // a Number's, Whole's or Toggle's value is defaults[0]; a Choice's, its index
        float min = 0.f;
        float max = 0.f;
        float speed = 0.01f;    // dragging: change per pixel
        const char* format = "%.2f";
        const char* tooltip = "";
        const char* choices = "";       // a Choice's names, separated by '|': "Low|Medium|High|Custom"
        // Shown in the Inspector only while another field of the component has a value, as
        // "field=Value" ("quality=Custom": the custom settings only when Quality is Custom), or one
        // of several, "field=A|B", or while it isn't one, "field!=" (while it isn't empty: a texture's
        // Channel only once there's a texture). For a List entry's field, the other field is the
        // entry's own ("type=Noise"). The field keeps its value while hidden; "" = always shown.
        const char* shownWhen = "";
        // A List's: each entry's fields, what the Inspector calls an entry ("Layer"), and the list a
        // new component starts with (null: empty).
        const std::vector<ValueField>* entries = nullptr;
        const char* entryLabel = "";
        Json::Value (*makeDefault)() = nullptr;
        // A Text field's default (a project component's, from its struct: game builds GB1).
        const char* defaultText = "";
        // A Choice field of a List entry: called when the Inspector changes it (or Add makes an entry
        // of that choice), to set the entry's other fields to what suits the choice (a rule's range
        // for Slope is in degrees, for Height in metres).
        void (*choiceChanged)(Json::Value& entry) = nullptr;
        // A Texture field of a List entry: called when the Inspector sets it, with the texture it held
        // before and the new one's file name, so it can set the entry's other fields to suit it (a
        // terrain layer's ORM fills its Roughness Map and Metallic Map, each with its channel).
        void (*textureChanged)(Json::Value& entry, const char* field, const std::string& before, const std::string& fileName) = nullptr;
        // A Choice of "Global|1|2|...": bounce counts that may not go past the global Bounces (View >
        // Quality). The Inspector lists the numbers up to it, marks it "(global)" (picking it stores
        // Global), and greys out the higher ones (Water's Underwater Bounces, 2026-10-22).
        bool upToGlobalBounces = false;
    };

    struct ValueType
    {
        const char* type;       // in files: "HeightFog"
        const char* label;      // in the Inspector: "Fog"
        std::vector<ValueField> fields;
        // Gives `entity` the component with these fields (defaults filled in); `present` false: an
        // instance removed its prefab's (so it doesn't count).
        std::function<void(flecs::entity entity, const Json::Value& fields, bool present)> set;
        std::function<void(flecs::entity entity)> remove;
        std::function<bool(flecs::entity entity)> owns;
        // A component a project's code adds (gameplay G2, play/ProjectComponents), not the engine's.
        bool fromProjectCode = false;
        // A project component its code no longer has (gameplay G4: the rebuilt library dropped it).
        // Kept in the list (pointers to it stay good) but unknown: FindValueType skips it, and its
        // calls do nothing, so files keep it as an unknown component.
        bool retired = false;
    };

    // Every value component type: the engine's, then those the project's code added. (A deque: adding
    // one keeps the others where they are, so pointers to them stay good.)
    const std::deque<ValueType>& ValueTypes();
    // Adds a type (a project's component), or replaces the one with its name. False (nothing changed)
    // if it would replace an engine type.
    bool RegisterValueType(ValueType type);
    // Retires the project's type with this name (see ValueType::retired).
    void RetireValueType(const std::string& type);
    const ValueType* FindValueType(const std::string& type);
    const ValueField* FindValueField(const ValueType& type, const std::string& field);

    // While playing, a project's code reads an engine component's values and changes them through `set`
    // (docs/plans/engine-components-in-code.md): the values each engine component on an entity was last
    // given are kept for that. The values `type`'s component on `entity` has now: its own, else those of
    // the prefab it inherits from; null if it has none, or an instance removed it.
    const Json::Value* CurrentValues(flecs::entity entity, const ValueType& type);
    // The same, with what a project's code was last handed for them: the struct it sees, filled from
    // the values once and kept until they change (`packed`, emptied whenever the values are set), so
    // reading a light every frame is a copy, not a walk through its values by name.
    struct RecordedValues
    {
        bool present = true;
        Json::Value fields;
        mutable std::vector<uint8_t> packed;
    };
    const RecordedValues* CurrentRecord(flecs::entity entity, const ValueType& type);
    // `entity`'s own (not its prefab's), for editing its values in place before `set` (null if it has
    // none of its own): saves copying them twice for every change from code.
    RecordedValues* OwnRecord(flecs::entity entity, const ValueType& type);
    // The ECS component an engine type is stored as (0: a project's type).
    flecs::entity_t EngineComponentId(flecs::world& world, const ValueType& type);

    // A field's default as JSON (a number, [r, g, b], or a bool).
    Json::Value DefaultValue(const ValueField& field);
    // `fields` with every missing (or unreadable) field set to its default.
    Json::Value WithDefaults(const ValueType& type, const Json::Value& fields);
    // Whether `value` fits the field (a number in range, three numbers, a bool); `error` says why not.
    bool CheckValueField(const ValueType& type, const std::string& field, const Json::Value& value, std::string& error);
    // The same for a field described on its own (a List entry's).
    bool CheckFieldValue(const ValueField& field, const Json::Value& value, std::string& error);
    // A new List entry: every field at its default, and a fresh "id".
    Json::Value NewListEntry(const ValueField& list);

    // A Choice field's names, in order.
    std::vector<std::string> ChoiceNames(const ValueField& field);
    // Whether a field with a `shownWhen` condition is shown, given the component's values (missing
    // ones count as their defaults).
    bool FieldShown(const ValueType& type, const ValueField& field, const Json::Value& fields);
    // The same for a field of a List entry (`list`'s entries), given the entry.
    bool EntryFieldShown(const ValueField& list, const ValueField& field, const Json::Value& entry);

    // Reading a field (its default when missing or of the wrong kind).
    float NumberField(const ValueType& type, const Json::Value& fields, const char* field);
    int WholeField(const ValueType& type, const Json::Value& fields, const char* field);
    bool ToggleField(const ValueType& type, const Json::Value& fields, const char* field);
    // A Choice field's index into its names.
    int ChoiceField(const ValueType& type, const Json::Value& fields, const char* field);
    // A Material field's asset (null: none, or not a GUID).
    Guid MaterialField(const Json::Value& fields, const char* field);
    // A Text or Id field's text ("" when missing).
    std::string TextField(const Json::Value& fields, const char* field);
    // A List field's entries, each with every field filled in (defaults where missing or unreadable)
    // and an "id" (one made from its place when missing, so an older file still reads the same).
    Json::Value ListField(const ValueType& type, const Json::Value& fields, const char* field);
    // The same for a list described on its own (a list inside a list's entries: a layer's rules).
    Json::Value MendList(const ValueField& list, const Json::Value& value);
    // Gives `entries` without an "id" the one ListField and MendList read them by ("entry" and its
    // place, counting from 1), or a fresh one when another entry already has that id. The editor
    // writes them with a list's first edit, so what's kept by id (a terrain layer's painting)
    // stays with its entry.
    void GiveListIds(const ValueField& list, Json::Value& entries);
    // A Shader field's shader (null: the component's own).
    Guid ShaderField(const Json::Value& fields, const char* field);
    // Whether the component type has a Shader field, so it holds shader settings (decision 0006).
    bool HoldsShaderSettings(const ValueType& type);
    // The prefix of the fields a type has besides those it lists, named by what it holds (a shader's
    // settings, a mesh's blend shapes); null: none.
    const char* NamedFieldPrefix(const ValueType& type);
    // Its shader settings: {"Haze": 0.8, ...}, from the fields named "shader.<Property>".
    Json::Value ShaderSettings(const Json::Value& fields);
}
