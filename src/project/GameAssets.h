// RayEngine - the assets a game uses (textures and lean packs, docs/plans/game-build.md): its pack
// carries these, not everything in Assets/. From the game's scenes (File > Build Settings; all of the
// project's when none are listed) and its always-loaded prefabs, every asset whose GUID is written in
// them, then in those (a scene names prefabs, a prefab meshes and materials, a mesh's sidecar its
// materials, a material its textures), and every shader (they're compiled together). A clip's GUID (an
// Animator's, a ClipRef field's) brings its mesh file, and so does a clip whose name the project's code
// has in quotes ("Run" or "Moves.fbx#Run"). An asset named only by code otherwise, by its name, isn't
// found: a scene loaded by ray::Scene::Load must be one of the game's
// anyway. No GPU, tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "project/AssetDatabase.h"
#include "assets/TextureCompress.h"
#include "project/Project.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ray
{
    struct GameAssetUse
    {
        std::unordered_set<Guid> assets;
        // Each texture found, and what it holds (its compressed copy's mips are made for that): from the
        // names of the properties it's set as ("BaseColorMap"); colour wins over a normal map over data.
        std::unordered_map<Guid, TextureUse> textureUse;
        // Textures read on the CPU too, so their pictures are packed beside their compressed copies: those
        // a scene or prefab names itself, not through a material or shader setting (a terrain's
        // heightmap steps and rule images: the terrain is made from their grey levels).
        std::unordered_set<Guid> pictures;
    };

    // What a texture property of that name holds: the shaders' answer (their headers' `srgb`, and a
    // normal map's `normal` fallback), or empty when no shader has a property of that name.
    using TexturePropertyUse = std::function<std::optional<TextureUse>(const std::string& property)>;

    // `useOf` may be empty: then the property's name says ("BaseColor", "Emission", "Albedo",
    // "Translucency": colour; "Normal": a normal map; else data).
    GameAssetUse FindGameAssets(const Project& project, const AssetDatabase& assets, const TexturePropertyUse& useOf = {});
    // One scene's: what it names, and what those name, but no other scene, no shader, and no code read.
    // The editor reads them in the background before it opens the scene (its textures and meshes).
    GameAssetUse FindSceneAssets(const Project& project, const AssetDatabase& assets, const Guid& scene,
        const TexturePropertyUse& useOf = {});

    // Every 32-hex-character run in `text` that is a GUID (the scan's fallback for what isn't JSON).
    std::vector<Guid> GuidsInText(std::string_view text);
}
