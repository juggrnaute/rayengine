// RayEngine - the engine's settings components as plain structs for a project's code
// (docs/plans/engine-components-in-code.md): which components and fields are offered, and the
// public header made from them (include/rayengine/EngineComponents.generated.h; a test holds the
// committed one equal to what this makes, RAY_UPDATE_GENERATED=1 rewrites it). No GPU.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "scene/ValueComponents.h"

#include <string>
#include <vector>

namespace ray
{
    // One field of an engine component as a project's code sees it.
    struct EngineField
    {
        const ValueField* field = nullptr;
        // Text: a ray::Text (63 bytes of UTF-8, game UI U2: a Text's words), longer ones cut short in code.
        enum class As { Float, Int, Bool, Color, Vec3, Choice, Text } as = As::Float;
        // Changed while playing: false for those the engine can't yet apply to what it built when
        // Play started (a Collider's shape, a Character's size): the change is refused, the Console
        // saying so.
        bool live = true;
        uint32_t offset = 0;   // in the struct
        // Its size in the struct: bool 1, Color and Vec3 12, Text 64, the rest 4.
        [[nodiscard]] uint32_t Size() const
        {
            return as == As::Bool ? 1u : as == As::Color || as == As::Vec3 ? 12u : as == As::Text ? 64u : 4u;
        }
    };

    // An engine component as a project's code sees it.
    struct EngineComponentType
    {
        const ValueType* type = nullptr;
        std::string structName;          // "PointLight" (in namespace ray)
        // Those with actions (Rigidbody's AddForce...): their fields are generated as
        // ray::detail::<Name>Fields, and a hand-written ray::<Name> adds the calls (Rigidbody.h).
        bool hasCalls = false;
        std::vector<EngineField> fields; // in the order the Inspector lists them, those offered only
        // The struct's layout, as the compiler lays it out (a test holds them equal): each field's
        // offset (EngineField::offset), then the object it belongs to, last.
        uint32_t objectOffset = 0;
        uint32_t size = 0;
    };

    // The engine components offered to a project's code, in the order the engine lists its types.
    const std::vector<EngineComponentType>& EngineComponentTypes();
    // The one with this file name ("PointLight"), or null.
    const EngineComponentType* FindEngineComponentType(const std::string& type);

    // A Choice field's names as C++ enum names ("Moved By Code": "MovedByCode"); empty if any of them
    // can't be one (then the field is an int: the index into the names).
    std::vector<std::string> EngineChoiceEnumNames(const ValueField& field);

    // The public header's text.
    std::string MakeEngineComponentsHeader();
}
