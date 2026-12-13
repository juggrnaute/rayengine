// RayEngine - components: the data a project puts on objects (decision 0012).
//
// A component is a plain struct, declared once with RAY_COMPONENT; its listed fields appear in the
// Inspector (Add Component lists it), are saved in scenes and prefabs, and can be overridden per
// instance, as the engine's own components are: what a script's public fields would be. The code
// that uses them is a system (System.h).
//
//     struct Spin
//     {
//         float degreesPerSecond = 45.f;   // the default a new Spin starts with
//     };
//     RAY_COMPONENT(Spin, degreesPerSecond);
#pragma once

#include "rayengine/ClipRef.h"
#include "rayengine/Math.h"
#include "rayengine/PrefabRef.h"
#include "rayengine/SceneRef.h"
#include "rayengine/SoundRef.h"
#include "rayengine/Text.h"
#include "rayengine/detail/Api.h"
#include "rayengine/detail/Macros.h"

#include <cstddef>
#include <type_traits>

namespace ray
{
    // (Object.h's: an object in the scene, a field type.)
    class Object;
    // (Ref.h's: an object and its T, a field type.)
    template <typename T> class Ref;
}

namespace ray::detail
{
    template <typename T> constexpr bool kFieldTypeOk = false;
    template <> inline constexpr bool kFieldTypeOk<float> = true;
    template <> inline constexpr bool kFieldTypeOk<int> = true;
    template <> inline constexpr bool kFieldTypeOk<bool> = true;
    template <> inline constexpr bool kFieldTypeOk<Color> = true;
    template <> inline constexpr bool kFieldTypeOk<Vec3> = true;
    template <> inline constexpr bool kFieldTypeOk<PrefabRef> = true;
    template <> inline constexpr bool kFieldTypeOk<SceneRef> = true;
    template <> inline constexpr bool kFieldTypeOk<SoundRef> = true;
    template <> inline constexpr bool kFieldTypeOk<ClipRef> = true;
    template <> inline constexpr bool kFieldTypeOk<Text> = true;
    template <> inline constexpr bool kFieldTypeOk<Object> = true;
    template <typename T> inline constexpr bool kFieldTypeOk<Ref<T>> = true;

    template <typename T> constexpr bool kIsRef = false;
    template <typename T> constexpr bool kIsRef<Ref<T>> = true;

    template <typename T> constexpr FieldType FieldTypeOf()
    {
        static_assert(kFieldTypeOk<T>, "RAY_COMPONENT fields can be float, int, bool, ray::Color, ray::Vec3, ray::PrefabRef, ray::SceneRef, ray::ClipRef, ray::SoundRef, ray::Text, "
                                         "ray::Object or ray::Ref<T> (not std::string or char arrays: ray::Text holds a short text).");
        if constexpr (std::is_same_v<T, float>)
            return FieldType::Float;
        else if constexpr (std::is_same_v<T, int>)
            return FieldType::Int;
        else if constexpr (std::is_same_v<T, bool>)
            return FieldType::Bool;
        else if constexpr (std::is_same_v<T, Color>)
            return FieldType::Color;
        else if constexpr (std::is_same_v<T, Vec3>)
            return FieldType::Vec3;
        else if constexpr (std::is_same_v<T, SceneRef>)
            return FieldType::Scene;
        else if constexpr (std::is_same_v<T, SoundRef>)
            return FieldType::Sound;
        else if constexpr (std::is_same_v<T, ClipRef>)
            return FieldType::Clip;
        else if constexpr (std::is_same_v<T, Text>)
            return FieldType::Text;
        else if constexpr (std::is_same_v<T, Object> || kIsRef<T>)
            return FieldType::Object;
        else
            return FieldType::Prefab;
    }

    // A ray::Ref<T> field's component's name (the Inspector takes only objects with one); null for any
    // other field.
    template <typename T> struct RefComponent
    {
        static const char* Name() { return nullptr; }
    };
    template <typename T> struct RefComponent<Ref<T>>
    {
        static const char* Name();
    };

    // Adds a component to the library's chain as the library loads.
    struct ComponentRegistrar
    {
        explicit ComponentRegistrar(ComponentDesc* desc)
        {
            desc->next = g_components;
            g_components = desc;
        }
    };

    // Whether T was declared with RAY_COMPONENT (found through the function the macro declares).
    template <typename T, typename = void> constexpr bool kIsComponent = false;
    template <typename T> constexpr bool kIsComponent<T, std::void_t<decltype(RayComponentDesc(static_cast<T*>(nullptr)))>> = true;

    // T's name as files and the Inspector know it.
    template <typename T> const char* ComponentName()
    {
        static_assert(kIsComponent<T>, "This type isn't a component: declare it with RAY_COMPONENT(Type, fields...).");
        return RayComponentDesc(static_cast<T*>(nullptr))->name;
    }
}

#define RAY_DETAIL_FIELD(Type, field) \
    ::ray::detail::FieldDesc{ #field, ::ray::detail::FieldTypeOf<decltype(Type::field)>(), static_cast<uint32_t>(offsetof(Type, field)), \
        ::ray::detail::RefComponent<decltype(Type::field)>::Name() },

// Declares `Type` a component with these fields (up to 16, or none for a marker such as
// `struct Player {};`; fields not listed are kept in the struct but not shown, saved or
// overridden). Put it right after the struct, in the same namespace, in a header if more than one
// file uses the component. Fields can be float, int, bool, ray::Color, ray::Vec3 (a position, a
// direction), ray::PrefabRef (a prefab picker), ray::SceneRef (a scene picker), ray::SoundRef (a sound picker), ray::ClipRef (an
// animation clip picker), ray::Text (a short text) or ray::Object (an object in the scene, set by
// dragging it onto the field in the Inspector; ray::Ref<T> also works, taking only objects with a T). The struct may hold nothing that needs cleaning up (no std::string, vectors or pointers to
// owned memory), since the engine copies it as plain bytes: ray::Text is the text it can hold.
#define RAY_COMPONENT(Type, ...)                                                                                              \
    static_assert(std::is_trivially_copyable_v<Type>, #Type ": a component holds plain values only (no std::string, std::vector " \
                                                            "or other types that own memory).");                              \
    inline const ::ray::detail::FieldDesc Type##_rayFields[] = { RAY_DETAIL_FOR_EACH(RAY_DETAIL_FIELD, Type __VA_OPT__(, ) __VA_ARGS__) \
        ::ray::detail::FieldDesc{ nullptr, ::ray::detail::FieldType::Float, 0, nullptr } };   /* (an end marker: none listed is fine) */  \
    inline const Type Type##_rayDefaults{};                                                                                   \
    inline ::ray::detail::ComponentDesc Type##_rayDesc = { #Type, static_cast<uint32_t>(sizeof(Type)),                         \
        static_cast<uint32_t>(alignof(Type)), &Type##_rayDefaults, Type##_rayFields,                                          \
        static_cast<uint32_t>(sizeof(Type##_rayFields) / sizeof(Type##_rayFields[0]) - 1), nullptr };                             \
    inline const ::ray::detail::ComponentRegistrar Type##_rayRegistrar{ &Type##_rayDesc };                                    \
    inline ::ray::detail::ComponentDesc* RayComponentDesc(Type*) { return &Type##_rayDesc; }

namespace ray::detail
{
    // Adds a RAY_SAVED list to the library's chain as the library loads.
    struct SavedRegistrar
    {
        explicit SavedRegistrar(SavedDesc* desc)
        {
            desc->next = g_saved;
            g_saved = desc;
        }
    };
}

// Names the fields of `Type` (declared with RAY_COMPONENT) that a save keeps: its state, which changes while
// playing (a current health, a count, whether a chest is open), as RAY_COMPONENT names its settings. Usually
// different fields: settings come back from the scene and the prefab when it loads, so a change to them
// reaches old saves. A field may be in both, or in RAY_SAVED only (kept in saves, not shown). Saves keep
// fields by name: a field added later keeps its default when an old save loads; one removed is skipped.
// Up to 16 fields, of the kinds RAY_COMPONENT takes. docs/code.md, "Saving and loading", says what a save holds.
//
//     struct Health
//     {
//         float max = 100.f;       // a setting
//         float current = 100.f;   // state
//     };
//     RAY_COMPONENT(Health, max);
//     RAY_SAVED(Health, current);
#define RAY_SAVED(Type, ...)                                                                                                  \
    inline const ::ray::detail::FieldDesc Type##_raySavedFields[] = { RAY_DETAIL_FOR_EACH(RAY_DETAIL_FIELD, Type, __VA_ARGS__) \
        ::ray::detail::FieldDesc{ nullptr, ::ray::detail::FieldType::Float, 0, nullptr } };                                   \
    inline ::ray::detail::SavedDesc Type##_raySavedDesc = { #Type, Type##_raySavedFields,                                     \
        static_cast<uint32_t>(sizeof(Type##_raySavedFields) / sizeof(Type##_raySavedFields[0]) - 1), nullptr };              \
    inline const ::ray::detail::SavedRegistrar Type##_raySavedRegistrar{ &Type##_raySavedDesc };
