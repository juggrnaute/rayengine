// RayEngine - a Blend Shapes component while playing: a face moved from code. A blend shape is a pose
// made by the character's artist (a smile, an open jaw, a closed eye), and its weight says how much of
// it shows: 0 none, 1 all. What a clip on the Animator does to the face is added to it. Get it as any
// component: `self.Get<ray::BlendShapes>()`, `self.GetInChildren<ray::BlendShapes>()`, or a system's
// `const ray::BlendShapes&` parameter; the object needs a Blend Shapes component in the Inspector,
// which lists its mesh's shapes.
#pragma once

#include "rayengine/EngineComponents.generated.h"
#include "rayengine/detail/Api.h"

#include <initializer_list>
#include <vector>

namespace ray
{
    // A Blend Shapes component: `enabled` is a field, and these calls set and read its shapes' weights.
    struct BlendShapes : detail::BlendShapesFields
    {
        // One shape and its weight, for SetAll.
        struct Weight
        {
            // The shape's name, as the Inspector lists it.
            const char* shape = nullptr;
            // How much of it: 0 none, 1 all.
            float weight = 0.f;
        };
        // Sets a shape's weight, by its name in the Inspector ("Jaw_Open"); names written another way for
        // the same shape ("jawOpen") work too. Usually 0 to 1; kept within -1 and 2, for a push past what
        // was made. False (the Console says so, once) if the mesh has no such shape. Lasts until Stop.
        bool Set(const char* shape, float weight) const { return Call(&shape, &weight, 1, 1); }
        // The weight it was last set to, or the Inspector's (0 if there's no such shape). What a clip adds
        // isn't in it.
        float Get(const char* shape) const
        {
            float weight = 0.f;
            return Call(&shape, &weight, 1, 0) ? weight : 0.f;
        }
        // Sets several at once, which is quicker than one call each (a whole face every frame):
        //     face.SetAll({ { "Jaw_Open", open }, { "Mouth_Smile_L", smile }, { "Mouth_Smile_R", smile } });
        // The others keep theirs. False if any isn't one of the mesh's shapes (the rest are still set).
        bool SetAll(std::initializer_list<Weight> weights) const { return SetAll(weights.begin(), int(weights.size())); }
        // The same, from a list made elsewhere.
        bool SetAll(const Weight* weights, int count) const
        {
            std::vector<const char*> names;
            std::vector<float> values;
            for (int i = 0; i < count; ++i)
            {
                names.push_back(weights[i].shape);
                values.push_back(weights[i].weight);
            }
            return Call(names.data(), values.data(), static_cast<unsigned>(names.size()), 1);
        }

    private:
        bool Call(const char* const* names, float* values, unsigned count, int write) const
        {
            return rayObject != 0 && detail::g_api
                && detail::g_api->blendShapes(detail::g_api->engine, rayObject, names, values, count, write) != 0;
        }
    };

    // (The engine's: what BlendShapes is, for Get<BlendShapes>, and that it is its fields' size.)
    inline detail::ComponentDesc* RayComponentDesc(BlendShapes*) { return &detail::BlendShapesFields_rayDesc; }
    // (Checked: nothing added to its fields but calls.)
    static_assert(sizeof(BlendShapes) == sizeof(detail::BlendShapesFields), "Blend Shapes is its fields, and calls");
}
