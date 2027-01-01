// RayEngine - RayPlayer, the game without the editor (game builds GB2, docs/plans/game-build.md).
// For now it plays a project folder as the editor left it (the code it last built, the shaders it
// last compiled); File > Build Game (GB4) will pack a game for it.
//   RayPlayer --project <folder> [--windowed] [--quality native|quality|balanced|performance] [--api dx12|vulkan]
//             [--width W --height H]
//   RayPlayer <folder>            (the same, the folder alone: a shortcut's target)
//   RayPlayer --pack <file>       a built game's pack (RayEngine --write-pack), its code's library beside it
//   RayPlayer                     a built game (File > Build Game): Game.raypack beside the program
// Copyright (c) 2026 RayEngine contributors.

#include <donut/app/DeviceManager.h>
#include <donut/core/log.h>
#include "ClosingSteps.h"
#include "ProgramFolder.h"
#include <nvrhi/utils.h>

#include <GLFW/glfw3.h>

#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ConsoleWindow.h"
#include "CrashHandler.h"
#include "WindowDevice.h"
#include "WindowErrors.h"
#include "LogFile.h"
#include "Version.h"
#include "project/PlayerSettings.h"
#include "project/RecentProjects.h"
#include "GameBuild.h"
#include "Options.h"
#include "render/DenoiserPlugin.h"
#include "render/DeviceFeatures.h"
#include "render/VulkanPipelineCache.h"
#include "Viewer.h"
#include "player/Player.h"
#include "project/AssetMeta.h"
#include "project/ContentFiles.h"
#include "project/GameGraphics.h"
#include "project/Project.h"
#include "play/PlayerQuality.h"
#include "render/DeviceCheck.h"

#ifdef _WIN32
// Ask hybrid-graphics laptops to run on the discrete NVIDIA / AMD GPU.
extern "C"
{
    __declspec(dllexport) unsigned long NvOptimusEnablement = 0x00000001;
    __declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
#ifdef RAY_D3D12_AGILITY_SDK_VERSION
    // D3D12 loads the Agility SDK's runtime from D3D12/ beside the exe (as RayEngine does).
    __declspec(dllexport) extern const unsigned int D3D12SDKVersion = RAY_D3D12_AGILITY_SDK_VERSION;
    __declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\";
#endif
}
#endif

using namespace donut;

namespace
{
    bool ParsePlayerOptions(int argc, char** argv, ray::Options& options, bool& apiGiven)
    {
        for (int i = 1; i < argc; ++i)
        {
            const std::string_view arg = argv[i];
            const char* next = i + 1 < argc ? argv[i + 1] : nullptr;
            if (arg == "--project" && next)
                options.projectPath = argv[++i];
            else if (arg == "--pack" && next)
                options.packPath = argv[++i];
            else if (arg == "--windowed")
                options.windowed = true;
            else if (arg == "--width" && next)
                options.width = uint32_t(std::atoi(argv[++i]));
            else if (arg == "--height" && next)
                options.height = uint32_t(std::atoi(argv[++i]));
            else if (arg == "--api" && next)
            {
                const std::string_view api = argv[++i];
                apiGiven = true;
#ifdef __APPLE__
                if (api != "metal")
                {
                    log::error("--api %s: a Mac has only metal.", argv[i]);
                    return false;
                }
#else
                if (api == "dx12")
                    options.api = nvrhi::GraphicsAPI::D3D12;
                else if (api == "vulkan")
                    options.api = nvrhi::GraphicsAPI::VULKAN;
                else
                {
                    log::error("Unknown API '%s' (dx12 or vulkan).", argv[i]);
                    return false;
                }
#endif
            }
            else if (arg == "--quality" && next)
                options.playerQuality = argv[++i];
            else if (arg == "--debug")
                options.debugLayer = true;
            else if (!arg.empty() && arg[0] != '-' && options.projectPath.empty())
                options.projectPath = argv[i];
            else
            {
                log::error("RayPlayer --project <folder> | --pack <file> [--windowed] [--quality native|quality|balanced|performance] [--api dx12|vulkan] [--width W --height H]\n(unknown: %s)", argv[i]);
                return false;
            }
        }
        if (options.projectPath.empty() && options.packPath.empty())
        {
            // A built game started by itself (File > Build Game): its pack beside the program.
            std::error_code ec;
            const std::filesystem::path pack = ray::ResourceFolder() / ray::kGamePackName;
            if (!std::filesystem::exists(pack, ec))
            {
                log::error("RayPlayer plays a project or a built game: RayPlayer --project <folder> (the folder with Project.json), "
                           "or RayPlayer --pack <file>. (A game built with File > Build Game has its %s beside the program; "
                           "it isn't there.)", ray::kGamePackName);
                return false;
            }
            options.packPath = ray::ToUtf8(pack);
        }
        return true;
    }

    // The window and the graphics device: DirectX 12, or Vulkan where DirectX 12 can't run the engine
    // (no device, or a driver too old for its shaders: Vulkan's shaders don't need DirectX's shader
    // model), unless --api chose. Null, with the reason shown, if neither can.
    app::DeviceManager* CreateDevice(const app::DeviceCreationParameters& params, const std::string& title, nvrhi::GraphicsAPI& api,
        bool fallBack)
    {
        std::vector<nvrhi::GraphicsAPI> tries = { api };
#ifndef __APPLE__   // (a Mac has only Metal)
        if (fallBack && api == nvrhi::GraphicsAPI::D3D12)
            tries.push_back(nvrhi::GraphicsAPI::VULKAN);
#endif
        for (size_t i = 0; i < tries.size(); ++i)
        {
            const bool last = i + 1 == tries.size();
            const char* name = ray::GraphicsApiName(tries[i]);
            // (A try that may fail quietly: its errors go to the log, not to a box on screen.)
            log::EnableOutputToMessageBox(false);
            // (A denoiser plugin, if the game ships one, started before each try's device: render/DenoiserPlugin.h.)
            ray::StartDenoiserPlugin(ray::ResourceFolder() / "plugins", tries[i], true, false, 0);
            app::DeviceCreationParameters tryParams = params;
#if DONUT_WITH_VULKAN
            // (Vulkan: the extensions the plugin asks for, turned on where the driver has them.)
            ray::AddDenoiserPluginVulkanExtensions(tryParams.optionalVulkanInstanceExtensions, tryParams.optionalVulkanDeviceExtensions);
#endif
            app::DeviceManager* manager = ray::CreateDeviceManager(tries[i]);
            std::string problem;
            if (!manager)
                problem = std::string("This build has no ") + name + ".";
            else if (!ray::OpenWindow(*manager, tryParams, title.c_str()))
                problem = std::string("Couldn't create the graphics device (") + name + ").";
            else
                problem = ray::DeviceProblem(manager->GetDevice());
#ifdef _WIN32
            log::EnableOutputToMessageBox(true);
#endif
            if (problem.empty())
            {
                ray::LogWindowErrors();
                if (i > 0)
                    log::info("Running on %s.", name);
                api = tries[i];
                return manager;
            }
            if (manager)
            {
                manager->Shutdown();
                delete manager;
            }
            if (last)
            {
                log::error("%s", problem.c_str());
                return nullptr;
            }
            log::warning("%s Trying %s.", problem.c_str(), ray::GraphicsApiName(tries[i + 1]));
        }
        return nullptr;
    }
}

int main(int argc, char** argv)
{
    ray::SetUpConsole();   // (no console window when double-clicked)
    log::EnableOutputToConsole(true);
    ray::InstallCrashHandler();

    ray::Options options;
#if !defined(_WIN32) && !defined(__APPLE__)   // (a Mac's Metal goes by D3D12's name: WindowDevice.h)
    options.api = nvrhi::GraphicsAPI::VULKAN;
#endif
    options.player = true;
    options.showStats = false;
    bool apiGiven = false;
    if (!ParsePlayerOptions(argc, argv, options, apiGiven))
        return 1;
    // A built game (game builds GB4): its pack stands in for a project folder beside it that doesn't
    // exist on disk; everything the engine reads from there comes from the pack (project/ContentFiles.h).
    if (!options.packPath.empty())
    {
        auto pack = std::make_shared<ray::PackReader>();
        std::string error;
        if (!pack->Open(options.packPath, error))
        {
            log::error("%s", error.c_str());
            return 1;
        }
        std::error_code ec;
        const std::filesystem::path root = std::filesystem::weakly_canonical(
            std::filesystem::absolute(std::filesystem::path(options.packPath), ec).parent_path() / "GameData", ec);
        ray::ContentFiles::Mount(root, pack);
        options.projectPath = root.string();
        log::info("Playing %s (%zu files), with RayEngine %s", options.packPath.c_str(), pack->Count(), ray::EngineVersionText().c_str());
    }
    // The window's title: the game's name (Build Settings); its graphics settings: the game's defaults
    // (Build Settings > Graphics), then the player's own from the last time (game builds GB5).
    std::string title = "RayEngine";
    ray::GameGraphics graphics;
    {
        std::string error;
        if (const std::optional<ray::Project> project = ray::Project::Open(ray::FromUtf8(options.projectPath), error))
        {
            title = project->GameName();
            graphics = project->GraphicsDefaults();
        }
    }
    // The player's own folder for this game (%LOCALAPPDATA%\<Game>): its log (started by double-clicking,
    // a game has no console) and its settings; not the game's folder, which may not be writable.
    std::filesystem::path playerFolder;
    if (const std::filesystem::path settings = ray::UserSettingsFolder(); !settings.empty())
    {
        const std::string name = ray::GameProgramName(title);
        playerFolder = settings.parent_path() / name;
        ray::StartLogFile(playerFolder / (name + ".log"));
    }
    const std::filesystem::path settingsFile = playerFolder.empty() ? std::filesystem::path() : playerFolder / "Settings.json";
    // (Both written back together as either changes: one file.)
    auto saved = std::make_shared<ray::PlayerSettings>();
    saved->graphics = graphics;
    bool playerChose = false;
    if (std::string text; !settingsFile.empty() && ray::ReadTextFile(settingsFile, text))
    {
        if (!ray::ParsePlayerSettings(text, *saved))
            log::warning("%s isn't readable: the game's default settings are used.", ray::ToUtf8(settingsFile).c_str());
        graphics = saved->graphics;
        playerChose = saved->graphicsChosen;
    }
    graphics = graphics.Clamped();
    // The command line, for this run.
    if (options.windowed)
        graphics.display = ray::GameGraphics::Display::Windowed;
    if (!options.playerQuality.empty())
    {
        ray::QualityResolution resolution = ray::QualityResolution::Balanced;
        if (ray::ParseQualityResolution(options.playerQuality, resolution))
            graphics.resolution = uint32_t(resolution);
        else
            log::warning("--quality %s: native, quality, balanced or performance.", options.playerQuality.c_str());
    }
    log::info("Graphics: %s, vsync %s, resolution scale %u%%, %s resolution, %u bounces, light picking %d, fog %s, textures %s.",
        graphics.display == ray::GameGraphics::Display::Windowed ? "windowed" : "full screen", graphics.vsync ? "on" : "off",
        graphics.resolutionScale, ray::QualityResolutionName(ray::QualityResolution(graphics.resolution)), graphics.bounces,
        ray::GraphicsToJson(graphics)["lightPicking"].asInt(), ray::GraphicsToJson(graphics)["fogQuality"].asCString(), ray::GraphicsToJson(graphics)["textureQuality"].asCString());

    app::DeviceCreationParameters params;
    params.backBufferWidth = options.width;
    params.backBufferHeight = options.height;
    params.swapChainFormat = nvrhi::Format::RGBA8_UNORM;   // the renderer writes sRGB-encoded output itself
    // Drawn at the display's own pixels at any Windows display scaling (125%, 150%), not at 100% and
    // stretched by Windows, which blurred everything, the picture included (2026-11-09, at 125%).
    // Explicit: positions are pixels, and the fonts are made for the scale (Editor::Init, Player).
    params.enablePerMonitorDPI = true;
    params.supportExplicitDisplayScaling = true;
    params.enableRayTracingExtensions = true;
    params.vsyncEnabled = graphics.vsync;                   // (the game's setting; the editor runs without)
    params.enableDebugRuntime = options.debugLayer;
    params.enableNvrhiValidationLayer = options.debugLayer;
    params.startFullscreen = graphics.display == ray::GameGraphics::Display::Fullscreen;
    params.startMaximized = false;
    ray::RequestDeviceFeatures(params);   // (Vulkan: its network's cooperative matrices, where the driver has them)
    app::DeviceManager* deviceManager = CreateDevice(params, title, options.api, !apiGiven);
    if (!deviceManager)
        return 1;

    int exitCode = 0;
    {
        ray::Viewer viewer(deviceManager, options);
        // Loading a step a frame, behind the splash (as the editor's loading screen).
        if (!viewer.Init(true))
            exitCode = 1;
        else
        {
            // The settings applied (the renderer's now; full screen and vsync were the window's), and the
            // game's code changing them: the window follows, and they're kept for the next start.
            if (viewer.BouncesFromCommandLine())
                graphics.bounces = viewer.CurrentGraphics().bounces;
            viewer.ApplyGraphics(graphics);
            viewer.SetPlayerChoseGraphics(playerChose);
            viewer.SetPlayerVolumes(saved->volumes);
            viewer.SetVolumesChangedHandler([settingsFile, saved](const std::map<std::string, float>& volumes) {
                saved->volumes = volumes;
                if (!settingsFile.empty() && !ray::WriteTextFile(settingsFile, ray::FormatPlayerSettings(*saved)))
                    log::warning("Couldn't save the volumes to %s.", ray::ToUtf8(settingsFile).c_str());
            });
            viewer.SetGraphicsChangedHandler([deviceManager, settingsFile, saved](const ray::GameGraphics& changed) {
                GLFWwindow* window = deviceManager->GetWindow();
                const bool fullscreen = window && glfwGetWindowMonitor(window) != nullptr;
                if (window && fullscreen != (changed.display == ray::GameGraphics::Display::Fullscreen))
                    deviceManager->SetFullscreen(fullscreen ? nullptr : glfwGetPrimaryMonitor());
                deviceManager->SetVsyncEnabled(changed.vsync);
                saved->graphics = changed;
                saved->graphicsChosen = true;
                if (!settingsFile.empty() && !ray::WriteTextFile(settingsFile, ray::FormatPlayerSettings(*saved)))
                    log::warning("Couldn't save the graphics settings to %s.", ray::ToUtf8(settingsFile).c_str());
            });
            ray::Player player(deviceManager, viewer, options);
            if (!player.Init())
            {
                log::error("The player couldn't start (ImGui).");
                exitCode = 1;
            }
            else
            {
                deviceManager->AddRenderPassToBack(&viewer);
                deviceManager->AddRenderPassToBack(&player);
                ray::RunWindow(*deviceManager);
                // The window goes at once: what's left (a background shader load the driver is still
                // finishing, up to a minute; 2026-11-04: Alt+F4 then left it not responding for
                // 10 to 20 s) finishes out of sight.
                if (GLFWwindow* window = deviceManager->GetWindow())
                    glfwHideWindow(window);
                ray::ClosingStep("the window's loop ended (window hidden)");
                deviceManager->RemoveRenderPass(&player);
                deviceManager->RemoveRenderPass(&viewer);
                if (viewer.LoadFailed())
                    exitCode = 1;
            }
        }
        ray::ClosingStep("the game's screens closed");
    }
    ray::ClosingStep("the renderer closed");
    // (The graphics card finished with everything first: a plugin frees what it made on the device.)
    if (ray::LoadedDenoiserPlugin() && deviceManager->GetDevice())
        deviceManager->GetDevice()->waitForIdle();
    ray::StopDenoiserPlugin();
    ray::EndVulkanPipelines();
    deviceManager->Shutdown();
    ray::ClosingStep("the graphics device closed");
    delete deviceManager;
    ray::EndProcessAfterDenoiserPlugin(exitCode);   // (where a plugin ran: render/DenoiserPlugin.h)
    return exitCode;
}
