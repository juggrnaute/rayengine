// RayEngine - the components a project's code adds (gameplay plan G2, decision 0012), made into
// value components (scene/ValueComponents) so files, overrides, Add Component and the Inspector
// treat them as the engine's own, and into flecs components the systems run over.
//
// The engine keeps its own copy of each description (names, fields, defaults), so nothing here
// points into the library. In the ECS a project component is a component made at run time with the
// struct's size and alignment, holding its bytes as the library lays them out; the engine reads
// and writes the listed fields by their offsets. Like the engine's value components, instances
// inherit their prefab's (flecs's Inherit trait) until they change something. One an instance has
// removed (Remove Component on a prefab's) is kept with the pair (ProjectRemoved, type), which
// systems skip.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "scene/Flecs.h"

#include <json/json.h>

#include <rayengine/detail/Api.h>

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace ray
{
    struct ProjectComponent
    {
        std::string name;                   // the struct's
        std::string label;                  // the Inspector's ("WaterBob" -> "Water Bob")
        uint32_t size = 0;
        uint32_t alignment = 1;
        std::vector<uint8_t> defaults;      // a default-made value
        struct Field
        {
            std::string name;
            std::string label;
            std::string tooltip;
            detail::FieldType type = detail::FieldType::Float;
            uint32_t offset = 0;
            std::string component;          // an Object field's (a ray::Ref<T>'s T): "" any object
        };
        std::vector<Field> fields;
        std::vector<Field> saved;           // RAY_SAVED's: what a save keeps (saving)
        std::string flecsName;              // the flecs component's: "RayCode_Spin_<layout hash>"
        bool retired = false;               // a rebuilt library no longer has it (gameplay G4)
    };

    // Object fields (UI U3b): the bytes hold the object's ID while playing (0 until found); what the
    // files say (a reference: SceneDocument::ReferenceTo) is noted beside the component on the
    // object it was set on (a prefab's part or an instance), for GameRuntime to find the object when
    // each copy starts playing (ResolveObjectFields). Never saved; not inherited by instances (they
    // read their prefab's).
    struct ObjectFieldNotes
    {
        struct Note
        {
            flecs::entity_t component = 0;   // the project component's flecs id
            uint32_t offset = 0;             // the field's, in its bytes
            std::string reference;
        };
        std::vector<Note> notes;
    };
    // Found and written into this object's own copy of the component (the pair's second: the
    // component's id); taken off when Play starts again or the component is set again.
    struct ObjectFieldsResolved {};
    // The notes a copy of `component` on `entity` goes by: its own, else its prefab's.
    const std::vector<ObjectFieldNotes::Note>* ObjectFieldNotesFor(flecs::entity entity, flecs::entity_t component);

    // Takes the library's components (its chain). Each becomes a value component type; one whose
    // name an engine component has, or whose fields don't fit in the struct, is refused (`errors`
    // say why). Registering again with the same name replaces it (a rebuilt library); ones
    // registered before that the chain no longer has are retired (unknown from then on).
    void RegisterProjectComponents(const detail::ComponentDesc* chain, std::vector<std::string>& errors);
    // Takes the library's RAY_SAVED lists, after its components: each component's saved fields. A list for a
    // component that isn't one, or a field that doesn't fit, is refused (`errors`).
    void RegisterSavedFields(const detail::SavedDesc* chain, std::vector<std::string>& errors);
    // A field's value from a component's bytes as files hold it, and back (an Object field: none, set apart).
    Json::Value ReadProjectField(const ProjectComponent::Field& field, const uint8_t* bytes);
    void WriteProjectField(const ProjectComponent::Field& field, const Json::Value& value, uint8_t* bytes);
    // The registered ones, not retired (null: no such project component).
    const ProjectComponent* FindProjectComponent(const std::string& name);
    const std::deque<ProjectComponent>& ProjectComponents();

    // The flecs component for a project component in `world` (made the first time); 0 if no such.
    flecs::entity_t ProjectComponentId(flecs::world_t* world, const std::string& name);
    // Takes every project component's values off every entity in `world` (before the library is
    // swapped, gameplay G4: the documents then set them again from what files and overrides say,
    // in the new layouts).
    void ForgetProjectComponents(flecs::world_t* world);
    // The tag marking an instance's removed project component: (tag, type).
    flecs::entity_t ProjectRemovedTag(flecs::world_t* world);
    // Goes up whenever the components change (registered, retired, forgotten): what a cache of their
    // ids must check (GameRuntime's, for Get<T>).
    uint64_t ProjectComponentsGeneration();

    // "degreesPerSecond" -> "Degrees Per Second" (what the Inspector shows).
    std::string LabelFromName(const std::string& name);
}
