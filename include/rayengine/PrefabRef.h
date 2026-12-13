// RayEngine - a reference to a prefab, for a component field: the Inspector shows a prefab picker
// (and takes a prefab dragged from the Explorer), and a system can spawn it (Scene.h).
#pragma once

#include <cstdint>

namespace ray
{
    // A prefab chosen in the Inspector. As a component field it shows a prefab picker; pass it to
    // ray::Scene::Spawn to make an instance of it while playing. Empty (None) until one is chosen.
    struct PrefabRef
    {
        // The prefab's ID (its GUID, the one in its .meta file), in two halves; both 0 for none.
        uint64_t guid[2] = { 0, 0 };

        // Whether a prefab is chosen.
        bool Valid() const { return guid[0] != 0 || guid[1] != 0; }
    };
}
