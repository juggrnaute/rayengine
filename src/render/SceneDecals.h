// RayEngine - the scene's decals as the renderer takes them (decals D1, docs/plans/decals.md,
// decision 0019): each Decal component's box in the world, its material and its opacity, gathered
// from the scene every frame (cheap: a walk over the Decal components), with a number that changes
// when any of it does, so the grid (scene/DecalGrid) is made again only then. No GPU.
#pragma once

#include "project/Guid.h"
#include "scene/SceneWorld.h"

#include <donut/core/math/math.h>

#include <cstdint>
#include <vector>

namespace ray
{
    struct DecalSeen
    {
        uint64_t entity = 0;
        // A unit cube (-0.5 to 0.5 each way) to the world: the decal's Size as a scale, then the
        // object's place, turn and scale. It projects along the box's +Z.
        donut::math::affine3 boxToWorld = donut::math::affine3::identity();
        Guid material;
        float opacity = 1.f;
        float angleFade = 75.f;   // degrees (the component's Angle Fade)
        int priority = 0;
    };

    // Every decal that is drawn: present, in the stage being shown, active in the hierarchy, with a
    // material and an Opacity above 0. In the world's own order (the same from frame to frame while
    // nothing is added or removed).
    std::vector<DecalSeen> SceneDecals(SceneWorld& world);

    // A number for the list: the same while no decal moved, changed or came or went.
    uint64_t DecalsStamp(const std::vector<DecalSeen>& decals);
}
