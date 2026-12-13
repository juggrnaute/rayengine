// RayEngine - a project's shaders compiled ahead, for every graphics API the engine was built for
// (game builds GB3, docs/plans/game-build.md): `RayEngine --project <folder> --compile-shaders`, and
// File > Build Game later. Writes <project>/Cache/Shaders/<dxil|spirv>, each with its stamp, which the
// player loads instead of compiling. No GPU.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/TexturePack.h"
#include "project/GameAssets.h"

#include <filesystem>
#include <ostream>

namespace ray
{
    // Compiles the project's surface shaders (the engine's library, then the project's own) for each
    // API whose compiled engine shaders are in `engineShaders` (<exe>/shaders: rayengine/dxil,
    // rayengine/spirv), saying what happened in `out`. 0 when every one compiled; 1 otherwise.
    int CompileShadersForGame(const std::filesystem::path& projectFolder, const std::filesystem::path& engineShaders, std::ostream& out);

    // What each texture property holds, by name, as the shaders' headers say (the engine's library and
    // the project's own): what a game's pack compresses its textures for (GamePack.h).
    TexturePropertyUse TexturePropertyUses(const std::filesystem::path& projectFolder, const std::filesystem::path& engineShaders);

    // A material file's packed texture (texture packing B, assets/TexturePack.h), from its shader's
    // header (the engine's library and the project's own): none, or the one. For a game's pack.
    std::function<std::vector<TexturePack>(const std::filesystem::path& materialFile, const AssetDatabase& assets)>
    MaterialTexturePacks(const std::filesystem::path& projectFolder, const std::filesystem::path& engineShaders);
}
