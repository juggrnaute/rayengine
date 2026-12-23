// RayEngine - the scene's Volumes as the renderer takes them (decision 0025, step 2; the Volume component): which boxes are drawn this
// frame, how many cells each has, and where each lies in the one 3D texture that holds them all. No GPU, so it's
// covered by tests.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "VolumeBoxes.h"
#include "scene/SceneWorld.h"

#include <donut/core/math/math.h>
#include <json/json.h>
#include <vector>

namespace ray
{
    struct VolumeSeen
    {
        flecs::entity_t entity = 0;
        donut::math::affine3 boxToWorld = donut::math::affine3::identity();   // the box, 0 to 1 along each side, to the world
        donut::math::uint3 cells = donut::math::uint3(4u);
        donut::math::float3 color = donut::math::float3(1.f);
        float density = 0.f;
        donut::math::float3 edge = donut::math::float3(0.f);   // how far in from each side it fades, as a share of the box (at most half)
        float footprint = 0.f;                                 // a cell's longest side, metres
        float strength = 1.f;                                  // falls to 0 over the last of its Max Distance
        bool lights = true;                                    // its glow, if it has one, lights the scene
        float distance = 0.f;                                  // from the camera to the box (0: inside it)
        Guid shader;                                           // a Volume shader; null: an even box
        Json::Value settings;
    };

    // Those that are on and drawn, within their Max Distance of `eye`: at most `most`, the ones in view first (a cone
    // round `forward` as wide as the picture's corners: `halfAngle`, radians), then the nearest. In the scene's order, so each keeps its
    // place from frame to frame. `outOf` (optional): how many there were to choose from.
    std::vector<VolumeSeen> SceneVolumes(SceneWorld& world, const donut::math::float3& eye, const donut::math::float3& forward, float halfAngle,
        size_t most = VOLUMES_MOST, size_t* outOf = nullptr);

    // A box's cells: `detail` along its longest side and as many as fit along the others, about cubes, in whole groups
    // of the filling pass (VOLUME_GROUP).
    donut::math::uint3 VolumeCells(const donut::math::float3& metres, uint32_t detail);

    // Where they go in the texture: one after another along its depth. `size`: what it takes.
    std::vector<donut::math::uint3> VolumeAtlasPlaces(const std::vector<VolumeSeen>& volumes, donut::math::uint3& size);

    // One as the shaders read it, in a texture of `atlas` cells.
    shader::VolumeBox VolumeBoxFrom(const VolumeSeen& volume, const donut::math::uint3& place, const donut::math::uint3& atlas);
    // And as the filling pass takes it.
    shader::VolumeFillConstants VolumeFillFrom(const VolumeSeen& volume, const donut::math::uint3& place, uint32_t slot, uint32_t block);

    // A glowing one as lights (step 3): how it's split into chunks, a light each (about cubes, VOLUME_LIGHT_CHUNKS along its longest
    // side), and as the pass that writes them takes it. `first`: its first light's number.
    donut::math::uint3 VolumeLightChunks(const donut::math::uint3& cells);
    shader::VolumeLightConstants VolumeLightsFrom(const VolumeSeen& volume, const donut::math::uint3& place, uint32_t first);

    // How far from `eye` the farthest corner of any of them is, metres: the reach the fog's grid needs to light them.
    float VolumesReach(const std::vector<VolumeSeen>& volumes, const donut::math::float3& eye);
}
