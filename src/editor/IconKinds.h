// RayEngine - which icon each kind of asset has in the editor (EditorIcons.h draws them). No ImGui, tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "project/AssetDatabase.h"

#include <string>
#include <vector>

namespace ray
{
    // In EditorIcons.generated.h's order (its kShapes).
    enum class Icon
    {
        Scene,
        Prefab,
        Material,
        Texture,
        Mesh,
        AnimatedMesh,
        Sound,
        Script,
        Text,
        Shader,
        Folder,       // (empty)
        FolderFull,   // (with something in it: shaded inside)
        Theme,
        Font,
        // Components (an object's first one: 2026-11-18). Static Mesh, Materials, Sound Source and
        // the project's own use Mesh, Material, Sound and Script.
        Camera,
        Sun,
        Lightbulb,
        Flashlight,
        Sky,
        Water,
        Terrain,
        Particles,
        Decal,
        Listener,
        PostProcessing,
        Character,
        Animator,
        Socket,
        Ui,
        Group,
        Marker,
        None,
    };

    // An asset's icon, from its kind and, for what the engine doesn't import (AssetType::Other), its
    // name: a C++ file is a Script, a .txt or .md a Text; anything else none. `animated`: a mesh file
    // with animations.
    Icon IconFor(AssetType type, const std::string& path, bool animated = false);
    // A component's icon by its type ("PointLight"), None for one without: Transform, and Materials,
    // Collider and Rigidbody, which are never alone on an object (2026-11-18: "static mesh takes
    // priority"). The Atmosphere components (Sky, Clouds, Fog, Wind) share a cloud, every post effect the sliders, every UI one
    // a screen with a pointer; the project's own components the Script icon.
    Icon ComponentIcon(const std::string& type);

    // An object's icon in the Hierarchy, from its components' types in the Inspector's order (the author,
    // 2026-11-18: the first one with an icon; "which component is first doesn't really matter"; an engine
    // component's before a project's own, FirstComponentIcon).
    // An Empty with none (only its Transform): Group with children under it, else Marker. A prefab
    // instance doesn't count Static Mesh and Materials (nearly every prefab has them) and with nothing
    // else keeps the prefab icon. (The Explorer keeps the prefab icon on every prefab: "boxes
    // everywhere for prefabs" there, where you look for things to place.)
    Icon ObjectIcon(const std::vector<std::string>& componentTypes, bool prefab, bool hasChildren);
    // Of its components' icons in that order (Icon::None for one without): the first of an engine
    // component's, and only with none of those, a project component's (the code icon). 2026-11-25:
    // "if an engine component is on the object, that should take priority to be displayed over the
    // Code/custom component icon." Icon::None with neither.
    Icon FirstComponentIcon(const std::vector<Icon>& icons);

    // The Explorer's search (2026-11-18: "search for assets by type"): `text` found in the path
    // (case ignored), and of `kind` (its icon's: Icon::None for any). A word "t:prefab" in the text picks
    // the kind as the menu does (scene, prefab, material, texture, mesh, sound, script, text, shader,
    // theme, font; plurals too). A mesh with animations is a mesh.
    bool AssetMatchesSearch(const std::string& path, AssetType type, const std::string& text, Icon kind);
    // The kinds the Explorer's menu offers, in its order, and a kind's name there ("Prefabs").
    const std::vector<Icon>& SearchKinds();
    const char* SearchKindName(Icon kind);

    // Its name in EditorIcons.generated.h ("Scene"), for checking the two agree.
    const char* IconName(Icon icon);
}
