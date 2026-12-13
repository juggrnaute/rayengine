// RayEngine - a project's game data written into a pack file (game builds GB4,
// docs/plans/game-build.md): what RayPlayer --pack plays, and what File > Build Game will write. No GPU.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/TexturePack.h"
#include "project/GameAssets.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <ostream>
#include <string>

namespace ray
{
    // Writes `packFile` from the project in `projectFolder`, saying what it does in `out`:
    // - Project.json, and every asset the game uses (or every one in Assets/) with its .meta, except
    //   source meshes (FBX, glTF): their imported form is packed instead (Cache/Meshes, imported now if
    //   it isn't there); and pictures, as their compressed copies (Cache/Textures, made now if missing);
    // - each scene's terrain data (its .terrain folder: sculpting, paint, trees), not an asset;
    // - the compiled shaders in Cache/Shaders (dxil and spirv: those with a finished compile's stamp;
    //   compile them first, RayEngine --compile-shaders), the leaf-card bakes in Cache/Micromaps;
    // - Cache/AssetTable.json, the packed assets' records (paths, GUIDs, content hashes).
    // Not: Code/ (the code's library goes beside the pack), UserSettings/, the rest of Cache/.
    struct GamePackOptions
    {
        // Only the assets the game uses (project/GameAssets.h); else every asset in Assets/.
        bool usedOnly = true;
        // Textures as their compressed copies (Cache/Textures, made now where missing) instead of the
        // pictures (assets/TextureCompress.h). HDR pictures stay as they are.
        bool compressTextures = true;
        // What each texture property holds (the shaders' headers), for the copies made now.
        TexturePropertyUse useOf;
        // A material file's packed single-value maps (texture packing B: MaterialTexturePacks), packed
        // beside the compressed copies (made now where missing). Empty: none.
        std::function<std::vector<TexturePack>(const std::filesystem::path& materialFile, const AssetDatabase& assets)> packsOf;
        // The notice of the denoiser plugin that goes with the game, for its credits (render/DenoiserPlugin.h). Empty: none.
        std::vector<std::string> pluginNotice;
    };
    // The build summary's breakdown of a pack: "textures 380 MB (590 MB before), meshes 12 MB, ..." from
    // each part's stored and uncompressed bytes (textures, meshes, shaders, terrain, micromaps, the rest).
    std::string PackBreakdown(const std::map<std::string, std::pair<uint64_t, uint64_t>>& sizes);

    bool WriteGamePack(const std::filesystem::path& projectFolder, const std::filesystem::path& packFile, std::ostream& out,
        std::string& error, const GamePackOptions& options = {});
}
