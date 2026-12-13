// RayEngine - what navigation takes from the scene besides its colliders (docs/plans/navigation.md,
// N2): the Waters, which agents don't walk under.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "navigation/NavMesh.h"

#include <vector>

namespace ray
{
    class SceneWorld;

    // Every switched-on Water in the scene as navigation sees it: an Ocean a sea without an edge at its
    // object's height, a Plane its rectangle (its width and length, its object's scale and turn about
    // the vertical). After SceneWorld::UpdateTransforms.
    std::vector<NavWater> NavWatersOf(SceneWorld& world);
}
