// RayEngine - the cube a new project starts with (and the test scenes' sphere and quad, below) (SM_Cube.fbx): 1 metre on a side, its pivot
// at the centre of its bottom face, one material slot ("Cube"), flat normals and a 0..1 UV square on
// every face. Written as FBX's text form, which every FBX reader (ours, Blender, Unity) opens.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <string>

namespace ray
{
    // The material slot's name in the file.
    inline constexpr const char* kStarterCubeSlot = "Cube";

    std::string StarterCubeFbx();

    // The engine's plane (Create > Plane, 2026-11-16): a flat square 10 m on a side, facing up, pivot
    // at its centre, its UVs 0 to 10 across it (a texture repeats once a metre, as on the cube). Seen
    // from below, its underside, shaded as its top is (every surface is two-sided: SceneAccess.hlsli).
    inline constexpr const char* kPlaneSlot = "Plane";
    inline constexpr float kPlaneSize = 10.f;
    std::string PlaneFbx();

    // For test scenes (the glass test, --create-glass-sample): a 1 m sphere (smooth normals) and a
    // 1 m square standing upright facing +Z, one-sided (a window pane), pivots at the bottom.
    inline constexpr const char* kSampleSphereSlot = "Sphere";
    inline constexpr const char* kSampleQuadSlot = "Quad";
    // `centred`: its pivot at its centre (the engine's Sphere, 2026-11-18); else at the bottom
    // (the test scenes' SM_Sphere).
    std::string SampleSphereFbx(bool centred = false);
    std::string SampleQuadFbx();
    // For the deform test (--create-deform-sample): a clump of 24 grass blades up to 1 m tall, pivot
    // on the ground at its centre.
    inline constexpr const char* kSampleGrassSlot = "Grass";
    std::string SampleGrassFbx();
    // For the wave test (--create-wave-sample, Deform D5): a flat square 8 m on a side, 80 by 80
    // quads (10 cm), facing up, pivot at its centre: a water tile that tiles edge to edge, turned
    // any multiple of 90 degrees.
    inline constexpr const char* kSampleWaterTileSlot = "Water";
    inline constexpr float kSampleWaterTileSize = 8.f;
    std::string SampleWaterTileFbx();
}
