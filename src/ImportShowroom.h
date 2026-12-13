#pragma once
// RayEngine - the Import Assistant's showroom: a temporary scene with a pack's draft prefabs laid out
// in rows on a floor, and a sphere for each draft material, so every guess can be
// seen on the real mesh, path traced, before the import is finished (2026-11-20: "I want to
// be able to see what a new texture looks like on a material. Or what a material looks like on a
// prefab"). Written into the pack's folder, removed at Finish or Cancel. No GPU.
// Copyright (c) 2026 RayEngine contributors.

#include "project/Guid.h"
#include "scene/SceneFiles.h"

#include <donut/core/math/math.h>

#include <map>
#include <string>
#include <vector>

namespace ray
{
    struct ShowroomPrefab
    {
        Guid prefab;
        std::string path;                                    // Assets-relative (the scene line's reading aid)
        donut::math::box3 bounds = donut::math::box3::empty();   // its mesh as drawn (its Pivot applied)
        std::string group;                                   // a file split into several prefabs: its name, an Empty of their own
    };

    // A material's sphere, named after it (2026-11-22: "name the spheres in the import scene after the material").
    struct ShowroomSphere
    {
        Guid material;
        std::string name;
    };

    struct Showroom
    {
        SceneFileData scene;
        std::map<std::string, std::string> instanceOfPrefab;     // prefab GUID (text) -> its instance's ID
        std::map<std::string, std::string> instanceOfMaterial;   // material GUID (text) -> its sphere's ID
        donut::math::box3 contents = donut::math::box3::empty(); // everything placed, for framing
    };

    // Rows along +Z, roughly square overall, nearest a camera looking along +Z first: 1 m spheres, one per
    // material in `spheres`; then the prefabs, shortest first, each standing on the floor at y = 0 with a
    // gap around it. Under it all, the engine's plane scaled to fit with `floorMaterial`; the sky (its fog
    // cleared to a kilometre), its light and the post processing as a new scene has them.
    Showroom BuildShowroom(const std::vector<ShowroomPrefab>& prefabs, const std::vector<ShowroomSphere>& spheres, const Guid& floorMaterial);
}
