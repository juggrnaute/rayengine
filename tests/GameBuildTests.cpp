// RayEngine - File > Build Game (game builds GB4b): the program's name, the folders a game may be built
// into, the engine's files it takes, the icon's images, a whole build (without compiling shaders), the
// game's name and icon in Project.json, and the background command the editor runs it with.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>

#include "BackgroundCommand.h"
#include "GameBuild.h"
#include "GameIcon.h"
#include "LogFile.h"
#include "MacApp.h"
#include "ProgramFolder.h"
#include "TestFiles.h"
#include "editor/GraphicsHelp.h"
#include "project/AssetMeta.h"
#include "project/GameGraphics.h"
#include "project/PackFile.h"
#include "project/Project.h"
#include "render/PathTracePass.h"

#include <donut/core/log.h>

#include <algorithm>
#include <sstream>
#include <thread>

using namespace ray;
using namespace ray::test;
namespace fs = std::filesystem;

namespace
{
#ifdef _WIN32
    const std::string kExe = ".exe";
#else
    const std::string kExe = "";
#endif

    // An engine's folder as a build leaves it, with what a game doesn't take too.
    void MakeEngineFolder(const fs::path& engine)
    {
#ifdef __APPLE__
        WriteFile(engine / "libNRI.dylib", "graphics");
        WriteFile(engine / "libmetalirconverter.dylib", "shaders");
#endif
        WriteFile(engine / ("RayPlayer" + kExe), "player");
        WriteFile(engine / ("RayEngine" + kExe), "editor");
        WriteFile(engine / "RayPlayer.pdb", "symbols");
        WriteFile(engine / "vcruntime140.dll", "dll");
        WriteFile(engine / "raydenoiser.rdnn", "the network");
        // (What an older build left beside the exe, and the tests' own: none of it a game's.)
        WriteFile(engine / "nvngx_dlssd.dll", "not ours to ship");
        WriteFile(engine / "sl.interposer.dll", "a stale copy");
        WriteFile(engine / "OldTestPlugin.dll", "the tests'");
        WriteFile(engine / "msvcp140.DLL", "dll");
        // (An installed denoiser plugin's folder: the tests' plugin, which brings all it needs, and what would be its
        // maker's library and licence beside it.)
        fs::create_directories(engine / "plugins");
        fs::copy_file(RAY_TEST_PLUGIN_PATH, engine / "plugins" / fs::path(RAY_TEST_PLUGIN_PATH).filename(), fs::copy_options::overwrite_existing);
        WriteFile(engine / "plugins/vendor_library.dll", "dll");
        WriteFile(engine / "plugins/Vendor-LICENSE.txt", "terms");
        WriteFile(engine / "TestCode.dll", "the tests' code");
        WriteFile(engine / "D3D12/D3D12Core.dll", "d3d12");
        WriteFile(engine / "D3D12/d3d12SDKLayers.dll", "the debug layer");
        WriteFile(engine / "shaders/rayengine/dxil/Pass.bin", "shader");
        WriteFile(engine / "shaders/rayengine/dxil/PathTrace.bin", "the reference");
        WriteFile(engine / "shaders/rayengine/spirv/PathTraceDxr.bin", "the reference");
        WriteFile(engine / "shaders/rayengine/dxil/editor/Pick.bin", "the editor's");
        WriteFile(engine / "shaders/rayengine/spirv/bench/DeformBench_Trace.bin", "a bench");
        WriteFile(engine / "shaders/library/Standard.surface.hlsl", "library");
        WriteFile(engine / "shaders/rayengine/dxil/.ShaderMake.DXIL.12.signature", "the shader tool's notes");
        WriteFile(engine / "licenses/Donut-LICENSE.txt", "license");
    }

    std::vector<std::string> Destinations(const std::vector<GameFileCopy>& files)
    {
        std::vector<std::string> out;
        for (const GameFileCopy& file : files)
            out.push_back(ToUtf8(file.to));
        std::sort(out.begin(), out.end());
        return out;
    }

    uint32_t Read32(const std::vector<uint8_t>& bytes, size_t at)
    {
        return uint32_t(bytes[at]) | uint32_t(bytes[at + 1]) << 8 | uint32_t(bytes[at + 2]) << 16 | uint32_t(bytes[at + 3]) << 24;
    }
}

TEST_CASE("Game builds: the program's name is the game's, without what Windows doesn't allow in a file name")
{
    CHECK(GameProgramName("Forest Walk") == "Forest Walk");
    CHECK(GameProgramName("What? A \"Game\": 2/3") == "What A Game 23");
    CHECK(GameProgramName("  Trailing dots... ") == "Trailing dots");
    CHECK(GameProgramName("con") == "con Game");
    CHECK(GameProgramName("") == "Game");
    CHECK(GameProgramName("???") == "Game");
}

TEST_CASE("Game builds: a game goes into an empty, new or earlier build's folder, never the project's or one with other files")
{
    TempFolder folder;
    const fs::path project = folder / "Project", engine = folder / "Engine";
    fs::create_directories(project / "Assets");
    fs::create_directories(engine);
    std::string error;
    CHECK(CheckGameFolder(folder / "New", project, engine, error));
    fs::create_directories(folder / "Empty");
    CHECK(CheckGameFolder(folder / "Empty", project, engine, error));
#ifdef __APPLE__
    WriteFile(folder / "Earlier/Forest.app/Contents/Resources/Game.raypack", "pack");
    WriteFile(folder / "Empty/.DS_Store", "Finder's");
#else
    WriteFile(folder / "Earlier/Game.raypack", "pack");
#endif
    WriteFile(folder / "Earlier/Forest.exe", "game");
    CHECK(CheckGameFolder(folder / "Earlier", project, engine, error));

    CHECK_FALSE(CheckGameFolder({}, project, engine, error));
    CHECK_FALSE(CheckGameFolder(project / "Build", project, engine, error));
    CHECK(error.find("inside the project") != std::string::npos);
    CHECK_FALSE(CheckGameFolder(project, project, engine, error));
    CHECK_FALSE(CheckGameFolder(engine, project, engine, error));
    WriteFile(folder / "Documents/Letter.txt", "dear");
    CHECK_FALSE(CheckGameFolder(folder / "Documents", project, engine, error));
    CHECK(error.find("other files") != std::string::npos);
    CHECK(CheckGameFolder(folder / "ProjectBuild", project, engine, error));   // (a name starting the same isn't inside)
}

TEST_CASE("Game builds: the engine's files a game takes, the player renamed")
{
    TempFolder folder;
    const fs::path engine = folder / "Engine", source = folder / "Source";
    MakeEngineFolder(engine);
    WriteFile(source / "assets/fonts/Inter-Regular.ttf", "font");
    std::vector<std::string> missing, warnings;
    const std::vector<GameFileCopy> files = EngineFilesForGame(engine, source, "Forest Walk", missing, warnings);
    CHECK(missing.empty());
    CHECK(warnings.empty());
    std::vector<std::string> expected = { "Forest Walk" + kExe, "D3D12/D3D12Core.dll", "assets/fonts/Inter-Regular.ttf",
        "licenses/Donut-LICENSE.txt", "msvcp140.DLL", "plugins/" + fs::path(RAY_TEST_PLUGIN_PATH).filename().string(),
        "plugins/Vendor-LICENSE.txt", "plugins/vendor_library.dll", "raydenoiser.rdnn",
        "shaders/library/Standard.surface.hlsl", "shaders/rayengine/dxil/Pass.bin", "vcruntime140.dll" };
#ifdef __APPLE__
    expected.insert(expected.end(), { "libNRI.dylib", "libmetalirconverter.dylib" });   // (the player's graphics)
#endif
    std::sort(expected.begin(), expected.end());
    CHECK(Destinations(files) == expected);   // (not the editor, its shaders or the reference's, not the symbols or the debug layer)

    // FSR 3.1's library on Linux goes along; another library that happens to lie there doesn't.
    WriteFile(engine / "libray_fsr31.so", "fsr");
    WriteFile(engine / "libother.so", "other");
    expected.push_back("libray_fsr31.so");
    std::sort(expected.begin(), expected.end());
    CHECK(Destinations(EngineFilesForGame(engine, source, "Forest Walk", missing, warnings)) == expected);

#ifdef __APPLE__
    // Without its graphics the player wouldn't start: no game is built.
    fs::remove(engine / "libNRI.dylib");
    std::vector<std::string> gone, ignored;
    EngineFilesForGame(engine, source, "Forest Walk", gone, ignored);
    REQUIRE(gone.size() == 1);
    CHECK(gone[0].find("libNRI.dylib") != std::string::npos);
    WriteFile(engine / "libNRI.dylib", "graphics");
#endif

    // An engine's folder without the player or the licences.
    fs::remove(engine / ("RayPlayer" + kExe));
    fs::remove_all(engine / "licenses");
    missing.clear();
    warnings.clear();
    EngineFilesForGame(engine, source, "Forest Walk", missing, warnings);
    REQUIRE(missing.size() == 1);
    CHECK(missing[0].find("RayPlayer") != std::string::npos);
    CHECK(warnings.size() == 1);
}

TEST_CASE("Game builds: a picture made into icon images, every size square, and an .ico file of them")
{
    // 100 x 50: red on the left, clear on the right.
    std::vector<uint8_t> rgba(100 * 50 * 4, 0);
    for (int y = 0; y < 50; ++y)
        for (int x = 0; x < 50; ++x)
        {
            uint8_t* p = &rgba[(size_t(y) * 100 + x) * 4];
            p[0] = 255;
            p[3] = 255;
        }
    const std::vector<IconImage> images = MakeIconImages(rgba.data(), 100, 50);
    REQUIRE(images.size() == std::size(kIconSizes));
    CHECK(images[0].size == 256);
    REQUIRE(images[0].bytes.size() > 8);
    CHECK(images[0].bytes[1] == 'P');   // (PNG at 256)
    CHECK(images[0].bytes[2] == 'N');
    const IconImage& small = images.back();
    CHECK(small.size == 16);
    // A bitmap: its header says twice the height (colours, then mask); 16 x 16 x 4 bytes, then the
    // mask's 16 rows of 4 bytes.
    REQUIRE(small.bytes.size() == 40 + 16 * 16 * 4 + 16 * 4);
    CHECK(Read32(small.bytes, 0) == 40);
    CHECK(Read32(small.bytes, 4) == 16);
    CHECK(Read32(small.bytes, 8) == 32);
    // The picture fitted inside the square: 16 x 8, rows 4 to 11. The bottom row (stored first) is clear,
    // the middle row's left pixel red and solid (stored as blue, green, red, alpha).
    const size_t pixels = 40;
    CHECK(small.bytes[pixels + 3] == 0);
    const size_t middle = pixels + size_t(16 - 1 - 8) * 16 * 4;
    CHECK(small.bytes[middle + 2] == 255);
    CHECK(small.bytes[middle + 0] == 0);
    CHECK(small.bytes[middle + 3] == 255);
    CHECK(small.bytes[middle + 15 * 4 + 3] == 0);   // (the right half clear)
    // The mask: the bottom row all clear (1s), the middle row's left half solid.
    const size_t mask = pixels + 16 * 16 * 4;
    CHECK(small.bytes[mask] == 0xff);
    CHECK(small.bytes[mask + size_t(16 - 1 - 8) * 4] == 0x00);
    CHECK(small.bytes[mask + size_t(16 - 1 - 8) * 4 + 1] == 0xff);

    const std::vector<uint8_t> file = IconFileBytes(images);
    CHECK(file[2] == 1);   // (an icon)
    CHECK(file[4] == images.size());
    CHECK(file[6] == 0);   // (256 is written as 0)
    CHECK(file[6 + 16 * 5] == 16);
    CHECK(Read32(file, 6 + 12) == 6 + 16 * images.size());   // (the first image right after the entries)
    size_t total = 6 + 16 * images.size();
    for (const IconImage& image : images)
        total += image.bytes.size();
    CHECK(file.size() == total);

    std::string error;
    CHECK(LoadIconImages("/nowhere/icon.png", error).empty());
    CHECK_FALSE(error.empty());
}

TEST_CASE("Game builds: the game's name and icon in Project.json")
{
    TempFolder folder;
    std::string error;
    std::optional<Project> project = Project::Create(folder / "Forest", error);
    REQUIRE(project);
    CHECK(project->GameName() == "Forest");   // (the project's name until one is given)
    CHECK(project->GameNameSetting().empty());
    const Guid icon = Guid::Generate();
    project->SetGameName("Forest Walk");
    project->SetGameIcon(icon);
    REQUIRE(project->Save(error));
    std::optional<Project> again = Project::Open(folder / "Forest", error);
    REQUIRE(again);
    CHECK(again->GameName() == "Forest Walk");
    CHECK(again->GameIcon() == icon);
    again->SetGameName("");
    again->SetGameIcon(Guid());
    REQUIRE(again->Save(error));
    CHECK(ReadFile(folder / "Forest/Project.json").find("game") == std::string::npos);
}

TEST_CASE("Game builds: the credits setting in Project.json (every asset license, or only attribution)")
{
    TempFolder folder;
    std::string error;
    std::optional<Project> project = Project::Create(folder / "Forest", error);
    REQUIRE(project);
    CHECK_FALSE(project->CreditsAttributionOnly());   // (every license by default: 2026-11-20)
    project->SetCreditsAttributionOnly(true);
    REQUIRE(project->Save(error));
    std::optional<Project> again = Project::Open(folder / "Forest", error);
    REQUIRE(again);
    CHECK(again->CreditsAttributionOnly());
    again->SetCreditsAttributionOnly(false);
    REQUIRE(again->Save(error));
    CHECK(ReadFile(folder / "Forest/Project.json").find("credits") == std::string::npos);
}

TEST_CASE("Game builds: a denoiser plugin's splash line is shown by default, off in Project.json")
{
    TempFolder folder;
    std::string error;
    std::optional<Project> project = Project::Create(folder / "Forest", error);
    REQUIRE(project);
    CHECK(project->PluginSplashLine());   // (on by default: 2026-12-08)
    CHECK(ReadFile(folder / "Forest/Project.json").find("pluginSplashLine") == std::string::npos);
    project->SetPluginSplashLine(false);
    REQUIRE(project->Save(error));
    std::optional<Project> again = Project::Open(folder / "Forest", error);
    REQUIRE(again);
    CHECK_FALSE(again->PluginSplashLine());
    again->SetPluginSplashLine(true);
    REQUIRE(again->Save(error));
    CHECK(ReadFile(folder / "Forest/Project.json").find("pluginSplashLine") == std::string::npos);
}

TEST_CASE("Game builds: a whole game built into a folder, then again into the same folder")
{
    TempFolder folder;
    std::string error;
    std::optional<Project> project = Project::Create(folder / "Forest", error);
    REQUIRE(project);
    WriteFile(folder / "Forest/Assets/Scenes/Forest.scene", "{ \"version\": 1, \"instances\": [] }");
    project->SetGameName("Forest Walk");
    REQUIRE(project->Save(error));
    const fs::path engine = folder / "Engine";
    MakeEngineFolder(engine);
    WriteFile(engine / "assets/fonts/Inter-Regular.ttf", "font");

    GameBuildSettings settings;
    settings.projectFolder = folder / "Forest";
    settings.outputFolder = folder / "Built";
    settings.engineFolder = engine;
    int compiles = 0;
    settings.compileShaders = [&](std::ostream& out) {
        out << "compiled\n";
        ++compiles;
        return 0;
    };
    std::ostringstream log;
    REQUIRE_MESSAGE(BuildGame(settings, log) == 0, log.str());
    INFO(log.str());
    CHECK(compiles == 1);
    const GameLayout layout = GameLayoutFor(folder / "Built", "Forest Walk");
    const fs::path built = layout.data;   // (the folder; a Mac's app's Resources)
    CHECK(ReadFile(layout.program) == "player");
#ifdef __APPLE__
    CHECK(layout.shown == folder / "Built/Forest Walk.app");
    CHECK(ReadFile(layout.shown / "Contents/Frameworks/libNRI.dylib") == "graphics");
    CHECK(ReadFile(layout.shown / "Contents/Frameworks/libmetalirconverter.dylib") == "shaders");
    CHECK(ReadFile(layout.shown / "Contents/Info.plist").find("<string>Forest Walk</string>") != std::string::npos);
    // (All of it in the app: nothing loose beside it.)
    CHECK(std::distance(fs::directory_iterator(folder / "Built"), fs::directory_iterator()) == 1);
#endif
    CHECK(fs::exists(built / "D3D12/D3D12Core.dll"));
    CHECK(fs::exists(built / "shaders/rayengine/dxil/Pass.bin"));
    CHECK(fs::exists(built / "assets/fonts/Inter-Regular.ttf"));
    CHECK(fs::exists(built / "licenses/Donut-LICENSE.txt"));
    CHECK(!fs::exists(built / "EULA.txt"));   // (a game's terms are its maker's: decision 0022)
    CHECK(ReadFile(built / "Credits.txt").find("RTXDI") == std::string::npos);   // (out of the engine, 2026-12-08)
    CHECK(ReadFile(built / "Credits.txt").find("Made with RayEngine") != std::string::npos);
    CHECK_FALSE(fs::exists(built / ("RayEngine" + kExe)));
    CHECK_FALSE(fs::exists(built / "Code.dll"));   // (no code)
    PackReader pack;
    REQUIRE(pack.Open(built / kGamePackName, error));
    CHECK(pack.Has("Assets/Scenes/Forest.scene"));
    CHECK(log.str().find("Built Forest Walk") != std::string::npos);

    // Again, into the earlier build: its files replaced, and a licence an earlier build left (of software the
    // engine no longer holds) gone.
    WriteFile(built / "licenses/Removed-LICENSE.txt", "of software since removed");
    WriteFile(engine / ("RayPlayer" + kExe), "newer player");
    std::ostringstream again;
    REQUIRE_MESSAGE(BuildGame(settings, again) == 0, again.str());
    CHECK(ReadFile(layout.program) == "newer player");
    CHECK_FALSE(fs::exists(built / "licenses/Removed-LICENSE.txt"));
    CHECK(fs::exists(built / "licenses/Donut-LICENSE.txt"));
    // RayDenoiser's network and the installed denoiser plugin's folder go with the game...
    CHECK(fs::exists(built / "raydenoiser.rdnn"));
    CHECK(fs::exists(built / "plugins/vendor_library.dll"));
    CHECK(ReadFile(built / "Credits.txt").find("This software uses a denoiser made for the tests.") != std::string::npos);
    // ... and a plugin taken out of the engine's folder is taken out of the game by the next build.
    fs::remove_all(engine / "plugins");
    std::ostringstream without;
    REQUIRE_MESSAGE(BuildGame(settings, without) == 0, without.str());
    CHECK_FALSE(fs::exists(built / "plugins"));
    CHECK(without.str().find("Removed the denoiser plugin") != std::string::npos);

    // Not into a folder with other files, nor with the engine's player missing.
    WriteFile(folder / "Documents/Letter.txt", "dear");
    settings.outputFolder = folder / "Documents";
    std::ostringstream refused;
    CHECK(BuildGame(settings, refused) == 1);
    CHECK(refused.str().find("other files") != std::string::npos);
    fs::remove(engine / ("RayPlayer" + kExe));
    settings.outputFolder = folder / "Built";
    std::ostringstream noPlayer;
    CHECK(BuildGame(settings, noPlayer) == 1);
    CHECK(noPlayer.str().find("RayPlayer") != std::string::npos);
}

TEST_CASE("Game builds: where a game's files go in a Mac app, and what its Info.plist says")
{
    CHECK(MacAppPath("Forest Walk", "Forest Walk") == fs::path("Contents/MacOS/Forest Walk"));
    CHECK(MacAppPath("libNRI.dylib", "Forest Walk") == fs::path("Contents/Frameworks/libNRI.dylib"));
    CHECK(MacAppPath("Code.dylib", "Forest Walk") == fs::path("Contents/Resources/Code.dylib"));   // (beside the pack)
    CHECK(MacAppPath("plugins/other.dylib", "Forest Walk") == fs::path("Contents/Resources/plugins/other.dylib"));
    CHECK(MacAppPath("shaders/rayengine/dxil/Pass.bin", "Forest Walk") == fs::path("Contents/Resources/shaders/rayengine/dxil/Pass.bin"));

    const std::string plist = MacGameInfoPlist("Salt & <Pepper>", "Salt & Pepper", true);
    CHECK(plist.find("<string>Salt &amp; &lt;Pepper&gt;</string>") != std::string::npos);
    CHECK(plist.find("<key>CFBundleExecutable</key>\n\t<string>Salt &amp; Pepper</string>") != std::string::npos);
    CHECK(plist.find("<string>rayengine.game.salt-pepper-") != std::string::npos);
    CHECK(plist.find("CFBundleIconFile") != std::string::npos);
    CHECK(MacGameInfoPlist("A", "A", false).find("CFBundleIconFile") == std::string::npos);
    // (Two names with nothing an identifier may hold are still two games.)
    CHECK(MacGameInfoPlist("\xE6\xA3\xAE", "x", false) != MacGameInfoPlist("\xE6\xB5\xB7", "x", false));
}

TEST_CASE("Game builds: a picture made into a Mac app's icon")
{
    const std::vector<uint8_t> rgba(300 * 200 * 4, 255);
    const std::vector<uint8_t> icon = MacIconBytes(rgba.data(), 300, 200);
    REQUIRE(icon.size() > 16);
    const auto big = [&](size_t at) { return uint32_t(icon[at]) << 24 | uint32_t(icon[at + 1]) << 16 | uint32_t(icon[at + 2]) << 8 | uint32_t(icon[at + 3]); };
    CHECK(std::string(icon.begin(), icon.begin() + 4) == "icns");
    CHECK(big(4) == icon.size());
    std::vector<std::string> names;
    for (size_t at = 8; at < icon.size(); at += big(at + 4))
    {
        REQUIRE(big(at + 4) > 8);
        names.emplace_back(icon.begin() + long(at), icon.begin() + long(at) + 4);
        CHECK(icon[at + 9] == 'P');   // (a PNG)
    }
    CHECK(names == std::vector<std::string>{ "icp4", "icp5", "icp6", "ic07", "ic08" });   // (not past the picture's size)
    CHECK(MacIconBytes(nullptr, 1, 1).empty());
}

#ifdef __APPLE__
TEST_CASE("Game builds: a Mac app signed whole, Apple's library left as Apple made it, and a change noticed")
{
    TempFolder folder;
    const fs::path app = folder / "Forest's Walk.app", contents = app / "Contents";
    for (const char* sub : { "MacOS", "Frameworks", "Resources" })
        fs::create_directories(contents / sub);
    // (Real programs, so there is something to sign: the tests' own.)
    fs::copy_file(ProgramPath(), contents / "MacOS/Forest");
    fs::copy_file(RAY_TEST_PLUGIN_PATH, contents / "Frameworks/libNRI.dylib");
    fs::copy_file(RAY_TEST_CODE_PATH, contents / "Resources/Code.dylib");
    const fs::path apples = ProgramFolder() / kAppleShaderConverter;
    const bool haveApples = fs::exists(apples);   // (beside the programs, once one is built)
    if (haveApples)
        fs::copy_file(apples, contents / "Frameworks" / kAppleShaderConverter);
    WriteFile(contents / "Resources/Game.raypack", "pack");
    WriteFile(contents / "Info.plist", MacGameInfoPlist("Forest's Walk", "Forest", false));
    std::string error;
    REQUIRE_MESSAGE(SignMacApp(app, error), error);
    if (haveApples)
        CHECK(ReadFile(contents / "Frameworks" / kAppleShaderConverter) == ReadFile(apples));
    const std::string verify = "/usr/bin/codesign --verify --strict \"" + app.string() + "\" 2>/dev/null";
    CHECK(std::system(verify.c_str()) == 0);
    WriteFile(contents / "Resources/Game.raypack", "changed");
    CHECK(std::system(verify.c_str()) != 0);

    // What can't be signed: said, not passed over.
    CHECK_FALSE(SignMacApp(folder / "Nothing.app", error));
    CHECK_FALSE(error.empty());
}
#endif

TEST_CASE("Game builds: a run's messages written to its log file, the run before's kept")
{
    TempFolder folder;
    const fs::path file = folder / "Logs/Game.log";
    REQUIRE(StartLogFile(file));
    CHECK(LogFilePath() == file);
    donut::log::info("first run");
    StopLogFile();
    CHECK(ReadFile(file).find("INFO: first run") != std::string::npos);
    REQUIRE(StartLogFile(file));
    donut::log::warning("second run");
    StopLogFile();
    CHECK(LogFilePath().empty());
    CHECK(ReadFile(file).find("WARNING: second run") != std::string::npos);
    CHECK(ReadFile(file).find("first run") == std::string::npos);
    CHECK(ReadFile(folder / "Logs/Game-previous.log").find("first run") != std::string::npos);
    donut::log::info("not written");   // (stopped)
    CHECK(ReadFile(file).find("not written") == std::string::npos);
}

#ifndef _WIN32
TEST_CASE("Game builds: a program run in the background, its output read a line at a time")
{
    BackgroundCommand command;
    command.Start("/bin/sh", { "-c", "echo first; echo second; exit 3" });
    for (int i = 0; i < 500 && command.Running(); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    command.Wait();
    CHECK(command.TakeOutput() == std::vector<std::string>{ "first", "second" });
    CHECK(command.TakeExitCode() == 3);
    CHECK_FALSE(command.TakeExitCode());   // (once)
}
#endif

TEST_CASE("Game graphics settings: the game's defaults in Project.json, a player's file, values kept in range")
{
    GameGraphics g;
    g.display = GameGraphics::Display::Windowed;
    g.vsync = false;
    g.resolution = 3;
    g.bounces = 2;
    g.fogQuality = 1;
    g.lightPicking = 16;
    g.resolutionScale = 75;
    g.textureQuality = 1;
    GameGraphics read;
    REQUIRE(ParseGraphicsFile(FormatGraphicsFile(g), read));
    CHECK(read == g);
    CHECK(FormatGraphicsFile(g).find("\"resolution\" : \"Performance\"") != std::string::npos);
    CHECK(FormatGraphicsFile(g).find("smokeDetail") == std::string::npos);   // (no Smoke Detail since 2026-11-02)
    // What's missing keeps its value; nonsense isn't read.
    GameGraphics partial;
    // (bounceReuseOverTime, a setting 2026-11-05 to 11-07, is ignored now: a debug switch.)
    REQUIRE(ParseGraphicsFile("{ \"vsync\": false, \"bounces\": 9, \"fogQuality\": \"Extreme\", \"smokeDetail\": \"Low\", \"bounceReuseOverTime\": true }", partial));
    CHECK_FALSE(partial.vsync);
    CHECK(partial.bounces == 4);
    CHECK(partial.fogQuality == 2);   // (the default: High)
    CHECK(partial.lightPicking == 8); // (the default; files from before it had none)
    CHECK(FormatGraphicsFile(g).find("\"lightPicking\" : 16") != std::string::npos);
    CHECK(partial.textureQuality == 0);   // (the default: Full; files from before it had none)
    CHECK(FormatGraphicsFile(g).find("\"textureQuality\" : \"Half\"") != std::string::npos);
    CHECK(partial.resolution == 2);
    CHECK(partial.resolutionScale == 100);   // (the default; files from before it had none)
    REQUIRE(ParseGraphicsFile("{ \"resolutionScale\": 20 }", partial));
    CHECK(partial.resolutionScale == 50);    // (no smaller than half)
    CHECK(FormatGraphicsFile(g).find("bounceReuse") == std::string::npos);
    CHECK_FALSE(ParseGraphicsFile("not json", partial));
    GameGraphics wild;
    wild.resolution = 7;
    wild.bounces = 9;
    wild.fogQuality = 9;
    wild.lightPicking = 90;
    wild.textureQuality = 9;
    wild.resolutionScale = 140;
    CHECK(wild.Clamped().resolution == 3);
    CHECK(wild.Clamped().resolutionScale == 100);
    CHECK(wild.Clamped().bounces == 4);
    // Bounces 0 is no bounce light (there is no separate switch), and kept as it is.
    GameGraphics direct;
    direct.bounces = 0;
    CHECK(direct.Clamped().bounces == 0);
    GameGraphics readDirect;
    REQUIRE(ParseGraphicsFile(FormatGraphicsFile(direct), readDirect));
    CHECK(readDirect.bounces == 0);
    CHECK(FormatGraphicsFile(direct).find("bounceLight") == std::string::npos);
    CHECK(GameGraphics().bounces == 3);
    CHECK(wild.Clamped().fogQuality == 3);
    CHECK(wild.Clamped().lightPicking == 32);
    CHECK(wild.Clamped().textureQuality == 2);
    CHECK(std::string(TextureQualityName(1)) == "Half");
    CHECK(TextureQualityHelp(2).find("sixteenth") != std::string::npos);

    TempFolder folder;
    std::string error;
    std::optional<Project> project = Project::Create(folder / "Forest", error);
    REQUIRE(project);
    CHECK(project->GraphicsDefaults() == GameGraphics());
    project->SetGraphicsDefaults(g);
    REQUIRE(project->Save(error));
    CHECK(Project::Open(folder / "Forest", error)->GraphicsDefaults() == g);
    project->SetGraphicsDefaults(GameGraphics());
    REQUIRE(project->Save(error));
    CHECK(ReadFile(folder / "Forest/Project.json").find("graphics") == std::string::npos);   // (the defaults: not written)
}

TEST_CASE("Light Picking: 2 to 32 lights weighed up for each pixel; 8, the default, as before it was a setting")
{
    CHECK(GameGraphics().lightPicking == 8);
    CHECK(ClampedLightSamples(0) == 2);
    CHECK(ClampedLightSamples(5) == 4);     // (down to a step)
    CHECK(ClampedLightSamples(16) == 16);
    CHECK(ClampedLightSamples(90) == 32);
    for (uint32_t s = 0; s < kLightSamplesSteps; ++s)
        CHECK(LightSamplesStep(LightSamplesAt(s)) == s);
    CHECK(LightSamplesAt(2) == 8);
    GameGraphics low;
    low.lightPicking = 1;
    CHECK(low.Clamped().lightPicking == 2);
    // The renderer's own default is the same, and no measurement's count stands in for it.
    const PathTraceSettings settings;
    CHECK(settings.lightSamples == 8);
    CHECK(settings.lightCandidates == 0);
    CHECK(LightSamplesHelp(2).find(": 2.") != std::string::npos);
    CHECK(LightSamplesHelp(2).find("dimmer") != std::string::npos);
    CHECK(LightSamplesHelp(99).find(": 32.") != std::string::npos);
    // Every value says it's for scenes with many lights (2026-12-20).
    for (uint32_t n = kLightSamplesLeast; n <= kLightSamplesMost; n *= 2)
        CHECK(LightSamplesHelp(n).find("in a scene with few lights it may not make any difference") != std::string::npos);
}

TEST_CASE("Graphics settings' tooltips: Fog Quality's memory at the size rendered")
{
    // High at 1920 x 1080 rendered: about 226 MB (its grid, as FogPass counts it: 225.7 MB).
    const std::string high = FogQualityHelp(2, 1920, 1080);
    CHECK(high.find("225.7 MB") != std::string::npos);
    CHECK(high.find("1920 x 1080") != std::string::npos);
    CHECK(high.find("Global") != std::string::npos);
    // No size known: no memory figure.
    CHECK(FogQualityHelp(3, 0, 0).find("MB") == std::string::npos);
    CHECK(std::string(FogQualityName(9)) == "Ultra");
    // Resolution: the share and the size rendered; without a denoiser that enlarges, why it stays Native.
    const std::string balanced = ResolutionHelp(2, 1920, 1080, true);
    CHECK(balanced.find("58%") != std::string::npos);
    CHECK(balanced.find("1920x1080") != std::string::npos);
    CHECK(ResolutionHelp(2, 1920, 1080, false).find("a denoiser that enlarges") != std::string::npos);
    // Resolution Scale: called a major performance setting, with the picture's size and share of the pixels.
    const std::string threeQuarters = ResolutionScaleHelp(75, 1920, 1080);
    CHECK(threeQuarters.find("major performance setting") != std::string::npos);
    CHECK(threeQuarters.find("1440x810") != std::string::npos);
    CHECK(threeQuarters.find("56%") != std::string::npos);
    CHECK(ResolutionScaleHelp(100, 1920, 1080).find("own size") != std::string::npos);
    // Bounces: says it's expensive at every value (2026-11-25), and that 0 is no bounce light.
    for (uint32_t bounces = 0; bounces <= 4; ++bounces)
        CHECK(BouncesHelp(bounces).find("most expensive settings") != std::string::npos);
    CHECK(BouncesHelp(0).find("direct light only") != std::string::npos);
    CHECK(BouncesHelp(3).find("default") != std::string::npos);
    CHECK(BouncesHelp(9).find("4 times") != std::string::npos);
}
