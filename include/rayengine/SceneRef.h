// RayEngine - a reference to a scene, for a component field: the Inspector shows a scene picker
// (and takes a scene dragged from the Explorer), and a system can load it (Scene.h).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>

namespace ray
{
    // A scene chosen in the Inspector. As a component field it shows a scene picker; pass it to
    // ray::Scene::Load to go there while playing. Renaming or moving the scene's file doesn't break
    // it. Empty (None) until one is chosen.
    struct SceneRef
    {
        // The scene's ID (its GUID, the one in its .meta file), in two halves; both 0 for none.
        uint64_t guid[2] = { 0, 0 };

        // Whether a scene is chosen.
        bool Valid() const { return guid[0] != 0 || guid[1] != 0; }
    };
}
