// RayEngine - decision 0017 (docs/decisions/0017-objects-face-plus-z.md): objects face +Z, as Blender's,
// glTF's and most characters' files do. A project made before it has its cameras and lights turned
// once, when it's opened, so they keep looking and shining where they did: every Camera, Directional
// Light and Spot Light, wherever its turn is written (a scene's line, an entity in a prefab, an
// override of one inside a nested prefab, a Camera added to a placed object), turned half round
// about its own up. Meshes and everything else stay. No GPU or ECS: tested on the files' data.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "scene/SceneFiles.h"

#include <functional>
#include <string>
#include <vector>

namespace ray
{
    // Euler degrees (Unity's order, as the files hold them) turned half round about their own up:
    // what faced along -Z faces along +Z, its up the same. (-x, y + 180, -z), y kept above -180 and up to 180.
    donut::math::float3 TurnHalfRoundDegrees(const donut::math::float3& degrees);

    // Whether a component (by its type, "Camera") looks or shines along its object's forward.
    bool FacesForward(const std::string& componentType);

    // A prefab file by GUID (null: none; built-in prefabs are answered by the functions themselves).
    using PrefabLookup = std::function<const PrefabFileData*(const Guid& prefab)>;

    // Turns what faces forward in a prefab file (entities of its own, and overrides of the prefabs it
    // nests) and in a scene file; each turned object's name added to `turned`. True if anything changed.
    bool TurnPrefabToFrontPlusZ(PrefabFileData& prefab, const PrefabLookup& lookup, std::vector<std::string>& turned);
    bool TurnSceneToFrontPlusZ(SceneFileData& scene, const PrefabLookup& lookup, std::vector<std::string>& turned);
}
