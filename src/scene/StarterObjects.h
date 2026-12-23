// RayEngine - the plain objects a new project's scene starts with, and Hierarchy > Create makes the
// same way (2026-11-13, "Default scene should be all Empty objects: Settings, Sphere (with
// M_Glass), Sun, Water"; "a Create-Settings would be nice too with the default settings the prefab
// uses"): each an Empty with its components, described as a one-object prefab file would be (made
// by ProjectContent's starter scene, and by the editor's CreateObjectsCommand). No GPU.
#pragma once

#include "project/Guid.h"
#include "scene/SceneFiles.h"

namespace ray
{
    // The scene's world: the sky, its clouds, the fog and the wind, at their defaults (the fog's Quality the
    // game's graphics settings': Global).
    PrefabFileData AtmosphereObject();
    // How the camera sees it: Exposure, Tone Mapping and Bloom, at their defaults (the other post effects
    // are added to it).
    PrefabFileData PostProcessingObject();
    // The engine's cube (1 m, from 0 to 1 on every axis: its pivot on a corner) and sphere (1 m
    // across, its pivot at its bottom), each with a Static Mesh, its Materials (`material` in its one
    // slot; none: the slot empty, so it isn't drawn until one is picked) and a Collider to match.
    PrefabFileData CubeObject(const Guid& material);
    PrefabFileData SphereObject(const Guid& material);
    // The sphere with a Material Preview: there to show `material` (selected, the Inspector shows the material).
    PrefabFileData MaterialPreviewObject(const Guid& material);
    // The engine's 10 m plane, facing up, with a thin Box Collider under its surface.
    PrefabFileData PlaneObject(const Guid& material);
    // A Decal (decals D1): its box 1 m wide and high and half a metre deep, `material` on it (none: it
    // draws nothing until one on a Decal shader is picked).
    PrefabFileData DecalObject(const Guid& material);
    // A Volume (decision 0025): a box 4 m wide and long and 2 m high standing on the ground, the engine's Mist in it.
    PrefabFileData VolumeObject();
}
