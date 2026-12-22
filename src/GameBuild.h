// RayEngine - File > Build Game (game builds GB4b, docs/plans/game-build.md): a folder holding the
// game, ready to copy to another machine and play. `RayEngine --project <folder> --build-game <folder>`
// does it (no window, no GPU), and the editor runs that in the background. Tested.
//
//   <Game name>.exe   the player (RayPlayer.exe) renamed, with the game's icon (Build Settings)
//   Game.raypack      the game's data (GamePack.h): scenes, assets, compiled shaders
//   Code.dll          the project's code, built for the game (if it has any)
//   *.dll, D3D12/     the engine's runtime libraries (DLSS's, the DirectX 12 runtime, Visual C++'s)
//   shaders/          the engine's own compiled shaders, both graphics APIs
//   assets/fonts/     the player's font (the splash)
//   licenses/         the notices that must travel with the engine
//   Credits.txt       the NVIDIA parts it uses, as NVIDIA's licence asks
// On a Mac all of it is inside one app, <Game name>.app (MacApp.h), with its graphics libraries (libNRI.dylib, and
// Apple's libmetalirconverter.dylib), its icon (Resources/Game.icns) and an ad hoc signature.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/TexturePack.h"
#include "project/GameAssets.h"

#include <filesystem>
#include <functional>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace ray
{
    // The pack's name in a built game; the player plays it when started with nothing on its command line.
    inline constexpr const char* kGamePackName = "Game.raypack";

    struct GameBuildSettings
    {
        std::filesystem::path projectFolder;
        std::filesystem::path outputFolder;
        // Where the engine's files are: RayPlayer(.exe) and the rest beside it (the editor's own folder).
        std::filesystem::path engineFolder;
        // Looked in when the engine folder has no assets/ (a development build: the repository's).
        std::filesystem::path sourceFolder;
        // Compiles the project's shaders for every graphics API, saying what happens in the stream; 0
        // when all did (CompileShadersForGame). Empty: not compiled here (the tests).
        std::function<int(std::ostream&)> compileShaders;
        // What each texture property holds (TexturePropertyUses), for the textures compressed now.
        TexturePropertyUse textureUse;
        // Each material's packed maps (MaterialTexturePacks), packed with the textures. Empty: none.
        std::function<std::vector<TexturePack>(const std::filesystem::path& materialFile, const AssetDatabase& assets)> texturePacks;
        // A Mac: signs the finished app (SignMacApp). Empty: left unsigned (the tests, whose engine's files are made up).
        std::function<bool(const std::filesystem::path& app, std::string& error)> signApp;
    };

    // Where a game called `programName` built into `output` has things: on a Mac inside its app, elsewhere all in `output`.
    struct GameLayout
    {
        std::filesystem::path shown;     // what a person opens: the program, or a Mac's app
        std::filesystem::path program;
        std::filesystem::path data;      // the pack, the shaders, the licences...
    };
    GameLayout GameLayoutFor(const std::filesystem::path& output, const std::string& programName);

    // The program's file name (without ".exe") for a game called `gameName`: the characters Windows
    // doesn't allow in a file name left out, never a name Windows keeps for itself ("CON"); "Game" if
    // nothing is left.
    std::string GameProgramName(std::string_view gameName);

    // Whether a game can be built into `output`: not inside the project, nor the engine's own folder,
    // and empty, new, or a game built before (it, or on a Mac an app in it, has a Game.raypack), whose files are replaced. A
    // folder with other files in it is refused: building never deletes what it didn't write.
    bool CheckGameFolder(const std::filesystem::path& output, const std::filesystem::path& projectFolder,
        const std::filesystem::path& engineFolder, std::string& error);

    struct GameFileCopy
    {
        std::filesystem::path from;     // absolute
        std::filesystem::path to;       // relative to the game's folder
    };
    // Whether a game takes the engine's file at `to` (its path in the game's folder): not DirectX 12's
    // debug layer, nor the shaders only the editor runs (the reference path tracer's, the editor's own
    // pick and outline, the deform bench).
    bool GameNeedsEngineFile(const std::filesystem::path& to);
    // The engine's files a game needs, from `engineFolder` (and `sourceFolder` for the font), the player
    // named `programName`. `missing` lists what a game must have and isn't there (the player, the
    // shaders, the font); `warnings` what it should have (the licences).
    std::vector<GameFileCopy> EngineFilesForGame(const std::filesystem::path& engineFolder, const std::filesystem::path& sourceFolder,
        const std::string& programName, std::vector<std::string>& missing, std::vector<std::string>& warnings);

    // Builds the game, saying what it does in `out`: the project's code (into Cache/Code/Game, apart
    // from the editor's), its shaders, its pack, then the engine's files and the code beside them, and
    // the icon. 0 when the game is built; 1 otherwise (the reason is the last line of `out`).
    int BuildGame(const GameBuildSettings& settings, std::ostream& out);
}
