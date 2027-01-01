// RayEngine - entry point.
// Copyright (c) 2026 RayEngine contributors.

#include <donut/app/ApplicationBase.h>
#include <donut/app/DeviceManager.h>
#include <donut/core/log.h>
#include <nvrhi/utils.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Benchmark.h"
#include "BuildPaths.h"
#include "ProgramFolder.h"
#include "capture/Capture.h"
#include "Version.h"
#include "ClosingSteps.h"
#include "DeformBench.h"
#include "render/RayDenoiserCheck.h"
#include "render/DeviceFeatures.h"
#include "render/VulkanPipelineCache.h"
#include "ConsoleWindow.h"
#include "CrashHandler.h"
#include "WindowDevice.h"
#include "WindowErrors.h"
#include "LogFile.h"
#include "project/RecentProjects.h"
#include "EngineLaunch.h"
#include "Options.h"
#include "agents/McpBridge.h"
#include "play/CodeCheck.h"
#include "render/D3D12Messages.h"
#include "render/ShaderPrecompile.h"
#include "GameBuild.h"
#include "MacApp.h"
#include "project/AssetDatabase.h"
#include "project/AssetMeta.h"
#include "GamePack.h"
#include "Viewer.h"
#include "render/DenoiserPlugin.h"
#include "editor/Editor.h"
#include "editor/IdleWait.h"

#include <GLFW/glfw3.h>

#ifdef _WIN32
// Ask hybrid-graphics laptops to run on the discrete NVIDIA / AMD GPU.
extern "C"
{
    __declspec(dllexport) unsigned long NvOptimusEnablement = 0x00000001;
    __declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
#ifdef RAY_D3D12_AGILITY_SDK_VERSION
    // D3D12 loads the Agility SDK's runtime from D3D12/ beside the exe (DXR 1.2, SM 6.9: the
    // micromaps of performance P4) instead of the one in Windows.
    __declspec(dllexport) extern const unsigned int D3D12SDKVersion = RAY_D3D12_AGILITY_SDK_VERSION;
    __declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\";
#endif
}
#endif

using namespace donut;

namespace
{
    // The editor closing because the project couldn't open: its errors in a box (the Console that
    // showed them goes with the window).
    void ShowWhyItClosed(const ray::ConsoleLog& console, const ray::Options& options)
    {
        if (options.headless)
            return;
        std::string errors;
        for (const ray::ConsoleLog::Message& message : console.Snapshot())
            if (message.level == ray::ConsoleLog::Level::Error)
                errors += "\n" + message.text;
        if (errors.size() > 1500)
            errors = "\n..." + errors.substr(errors.size() - 1500);
        log::EnableOutputToMessageBox(true);
        log::error("The editor couldn't open the project:%s", errors.c_str());
        log::EnableOutputToMessageBox(false);
    }
}

int main(int argc, char** argv)
{
    // An agent's bridge to the editor already running (agents/McpBridge: the Claude desktop app starts
    // its tools as programs it talks to over their input and output): nothing else is loaded or shown,
    // and nothing but its messages goes to its output.
    if (const int port = ray::McpBridgePort(argc, argv); port > 0)
        return ray::RunMcpBridge(port);

    // A project switch's new editor: the old one finishes closing first (its log file, its console, its
    // DLSS), up to a minute (a slow driver's shutdown; 2026-11-17: 9.3 s).
    ray::WaitForEarlierEngine(argc, argv, 60.0);
    ray::SetUpConsole();   // (no console window when double-clicked)
    ray::QuitAtOnceOnConsoleClose();
    // Donut sends log messages on Windows only to an attached debugger by default; print them in
    // the terminal too, so asset messages, errors and timings show up in PowerShell.
    log::EnableOutputToConsole(true);
    ray::InstallCrashHandler();   // a crash says where it happened instead of closing silently

    ray::Options options;
    if (!ray::ParseOptions(argc, argv, options))
        return 1;
    // The engine's own assets (the cube and sphere meshes every project sees): beside the program
    // when installed, else the repository's.
    {
        std::error_code ec;
        const std::filesystem::path installed = ray::ResourceFolder() / "assets";
        ray::SetEngineAssetsFolder(std::filesystem::exists(installed / "meshes", ec) ? installed
            : ray::ThisBuild().source / "assets");
    }
    // The commands without a window (run from a terminal, or by the editor in the background: File >
    // Build Game): an error goes to their output, never a pop-up box nobody sees, waiting for a click.
    const bool command = options.buildCode || options.compileShaders || !options.writePack.empty() || !options.buildGame.empty();
    if (command)
        log::EnableOutputToMessageBox(false);
    // The editor's messages in a file too (Help > Show Log File): started by double-clicking, it has no
    // console. (Not the commands: File > Build Game's would overwrite the running editor's.)
    else if (!options.headless)
        if (const std::filesystem::path settings = ray::UserSettingsFolder(); !settings.empty())
            ray::StartLogFile(settings / "Logs" / "Editor.log");

    // A coding agent's build check (agents plan A1): no window, no GPU, just the build.
    if (options.buildCode)
        return ray::BuildCodeForAgent(options.projectPath, std::cout);
    // The project's shaders for every graphics API, ahead of playing it in RayPlayer (game builds GB3):
    // no window, no GPU, just the compile.
    // The whole game, built into a folder (game builds GB4: File > Build Game runs this).
    if (!options.buildGame.empty())
    {
        ray::GameBuildSettings build;
        build.projectFolder = ray::FromUtf8(options.projectPath);
        build.outputFolder = ray::FromUtf8(options.buildGame);
        build.engineFolder = ray::ResourceFolder();
        build.sourceFolder = ray::ThisBuild().source;
        build.compileShaders = [&](std::ostream& out) {
            return ray::CompileShadersForGame(build.projectFolder, build.engineFolder / "shaders", out);
        };
        build.textureUse = ray::TexturePropertyUses(build.projectFolder, build.engineFolder / "shaders");
        build.texturePacks = ray::MaterialTexturePacks(build.projectFolder, build.engineFolder / "shaders");
#ifdef __APPLE__
        build.signApp = ray::SignMacApp;
#endif
        return ray::BuildGame(build, std::cout);
    }
    // A built game's data in one pack file (game builds GB4).
    if (!options.writePack.empty())
    {
        std::string error;
        ray::GamePackOptions packing;
        packing.useOf = ray::TexturePropertyUses(ray::FromUtf8(options.projectPath), ray::ResourceFolder() / "shaders");
        packing.packsOf = ray::MaterialTexturePacks(ray::FromUtf8(options.projectPath), ray::ResourceFolder() / "shaders");
        packing.pluginNotice = ray::InstalledDenoiserPluginNotice(ray::ResourceFolder() / "plugins");
        if (ray::WriteGamePack(options.projectPath, options.writePack, std::cout, error, packing))
            return 0;
        std::cout << "The pack wasn't written: " << error << "\n";
        return 1;
    }
    if (options.compileShaders)
        return ray::CompileShadersForGame(options.projectPath, ray::ResourceFolder() / "shaders", std::cout);

    // Headless runs are scripted: an error goes to the terminal and the exit code instead of a
    // pop-up box that waits for a click. (Windowed runs keep the pop-up, which you'd see even
    // when starting the exe by double-clicking.)
    if (options.headless)
        log::EnableOutputToMessageBox(false);

    app::DeviceManager* deviceManager = ray::CreateDeviceManager(options.api);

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
    params.vsyncEnabled = false;
    params.enableDebugRuntime = options.debugLayer;
    params.enableNvrhiValidationLayer = options.debugLayer;
    params.enableGPUValidation = options.gpuValidation;
    params.headlessDevice = options.headless && !options.headlessWindow;
    ray::RequestDeviceFeatures(params);   // (Vulkan: its network's cooperative matrices, where the driver has them)
    // The editor opens maximized, like Unity (it remembers nothing about the window yet).
    params.startMaximized = !options.headless;
    // (--headless-window: a window only so DLSS-RR will start; the frames are still rendered off screen.)

    // A denoiser plugin, if one is installed in the program's `plugins` folder (render/DenoiserPlugin.h): started
    // before the device is made, as some vendors' SDKs ask. --no-dlss: none is loaded.
    if (options.dlss)
        ray::StartDenoiserPlugin(ray::ResourceFolder() / "plugins", options.api, !options.headless || options.headlessWindow, options.dlssLog, options.dlssPreset);
#if DONUT_WITH_VULKAN
    // (Vulkan: the extensions the plugin asks for, turned on where the driver has them.)
    ray::AddDenoiserPluginVulkanExtensions(params.optionalVulkanInstanceExtensions, params.optionalVulkanDeviceExtensions);
#endif

    const char* title = "RayEngine";
    const bool created = options.headless && !options.headlessWindow
        ? deviceManager->CreateHeadlessDevice(params)
        : ray::OpenWindow(*deviceManager, params, title);
    if (created && !params.headlessDevice)
        ray::LogWindowErrors();
    if (!created)
    {
        log::fatal("Couldn't create the graphics device (%s).", ray::GraphicsApiName(options.api));
        return 1;
    }

    int exitCode = 0;
    std::vector<std::string> launchOnExit;   // File > Open Project: the engine again, on that project
    {
        // In a window, everything logged from here on also goes to the editor's Console panel.
        ray::ConsoleLog console;
        std::optional<ray::ConsoleLog::Capture> capture;
        if (!options.headless)
        {
            capture.emplace(console);
            // From here, errors go to the Console (and the log file), never a box to click away: a game's
            // error each frame would bring one a frame (2026-11-12). Opening the project failing
            // still shows one, below, as the editor closes.
            log::EnableOutputToMessageBox(false);
        }

        // The engine's version, first in the Console and the log file (what a report should say it came from).
        log::info("RayEngine %s", ray::EngineVersionText().c_str());

        // DirectX 12's own messages (--debug, --gpu-validation) in the Console and the log file.
        if (options.debugLayer)
        {
            if (ray::ForwardD3D12Messages(deviceManager->GetDevice()))
                log::info("DirectX 12 debug layer%s on: its warnings and errors go to the Console and the log file.",
                    options.gpuValidation ? " and GPU-based validation" : "");
            else if (std::string_view(ray::GraphicsApiName(options.api)) == "DirectX 12")
                log::warning("DirectX 12's messages can't be shown here (no debug layer, or Windows too old); they go to a debugger.");
        }

        // The capture's targets (docs/capture.md): the real-time renderer as it converges, so at native
        // resolution and with no denoiser, whatever else was asked.
        if (!options.captureTargetsPath.empty())
        {
            options.denoiser = false;
            options.dlss = false;
            options.resolution = "native";
        }
        ray::Viewer viewer(deviceManager, options);
        // In the editor the project's assets and scene load a step a frame behind its loading screen;
        // everything else (headless renders, benchmarks) waits for them here.
        const bool editorRun = !options.headless && options.deformBenchPath.empty() && options.benchmarkPath.empty();
        if (!viewer.Init(editorRun))
        {
            exitCode = 1;
            ShowWhyItClosed(console, options);
        }
        else if (options.rayDenoiserKernels)
        {
            if (!ray::RunRayDenoiserKernels(viewer, options.rayDenoiser))
                exitCode = 1;
        }
        else if (!options.rayDenoiserCheckNetwork.empty())
        {
            if (!ray::RunRayDenoiserCheck(viewer, options.rayDenoiserCheckNetwork, options.rayDenoiserCheckFrame,
                                          options.rayDenoiserHalf))
                exitCode = 1;
        }
        else if (!options.deformBenchPath.empty())
        {
            if (!ray::RunDeformBench(viewer, *deviceManager, options.deformBenchPath))
                exitCode = 1;
        }
        else if (!options.benchmarkPath.empty())
        {
            if (!ray::RunBenchmark(viewer, *deviceManager, options.benchmarkPath))
                exitCode = 1;
        }
        else if (!options.captureTargetsPath.empty())
        {
            if (!ray::RunCaptureTargets(viewer, options))
                exitCode = 1;
        }
        else if (options.headless)
        {
            // (--output-last: the last frames each saved, numbered, to measure how the image changes
            // from frame to frame: README, "Measuring against the reference".)
            const uint32_t last = std::min(options.outputLast, (options.frames + std::max(options.outputEvery, 1u) - 1) / std::max(options.outputEvery, 1u));
            const std::filesystem::path output(options.outputPath);
            for (uint32_t i = 0; i < options.frames; ++i)
            {
                viewer.RenderOffscreenFrame();
                if (options.headlessWindow)
                    glfwPollEvents();   // (the window answering, so Windows doesn't call it frozen)
                if (!ray::CaptureInputsFrame(viewer, options, i))   // (--capture: docs/capture.md)
                {
                    exitCode = 1;
                    break;
                }
                // (--output-every k: the last `last` frames k apart, the final frame among them.)
                const uint32_t fromEnd = options.frames - 1 - i;
                const uint32_t every = std::max(options.outputEvery, 1u);
                if (last > 0 && fromEnd % every == 0 && fromEnd / every < last)
                {
                    char suffix[16];
                    std::snprintf(suffix, sizeof(suffix), "_%03u", last - 1 - fromEnd / every);
                    std::filesystem::path numbered = output;
                    numbered.replace_filename(output.stem().string() + suffix + output.extension().string());
                    if (!viewer.SaveOutput(numbered.string()))
                    {
                        log::error("Failed to save %s", numbered.string().c_str());
                        exitCode = 1;
                    }
                }
            }

            if (!options.capturePath.empty())
                log::info("Captured %u frames into %s", options.frames > options.captureSkip ? options.frames - options.captureSkip : 0u,
                    options.capturePath.c_str());
            else if (last > 0)
                log::info("Saved the last %u frames as %s_000 and on (%s, %u frames)", last, options.outputPath.c_str(),
                    ray::RenderModeName(options.mode), options.frames);
            else if (viewer.SaveOutput(options.outputPath))
                log::info("Saved %s (%s, %u frames)", options.outputPath.c_str(), ray::RenderModeName(options.mode), options.frames);
            else
            {
                log::error("Failed to save %s", options.outputPath.c_str());
                exitCode = 1;
            }
            if (!options.statsPath.empty() && !viewer.WriteStats(options.statsPath))
                exitCode = 1;
        }
        else
        {
            // The editor draws after the viewer: the viewer renders the scene into a texture, the
            // editor shows it in its Scene panel, with the other panels around it.
            ray::Editor editor(deviceManager, viewer, console, options);
            if (!editor.Init())
            {
                log::error("The editor couldn't start (ImGui).");
                exitCode = 1;
            }
            else
            {
                deviceManager->AddRenderPassToBack(&viewer);
                deviceManager->AddRenderPassToBack(&editor);
                // In the background, wait for input instead of spinning (editor/IdleWait.h).
                deviceManager->m_callbacks.beforeFrame = [&viewer](app::DeviceManager& manager, uint32_t) {
                    GLFWwindow* window = manager.GetWindow();
                    const double wait = ray::IdleWaitSeconds(glfwGetWindowAttrib(window, GLFW_FOCUSED) != 0,
                        glfwGetWindowAttrib(window, GLFW_ICONIFIED) != 0, viewer.DrawsUnfocused());
                    if (wait > 0.0)
                        glfwWaitEventsTimeout(wait);
                };
                ray::RunWindow(*deviceManager);
                // The window goes at once: what's left (a background shader load the driver is still
                // finishing, up to a minute; 2026-11-04: Alt+F4 then left it not responding for
                // 10 to 20 s) finishes out of sight.
                if (GLFWwindow* window = deviceManager->GetWindow())
                    glfwHideWindow(window);
                ray::ClosingStep("the window's loop ended (window hidden)");
                deviceManager->RemoveRenderPass(&editor);
                deviceManager->RemoveRenderPass(&viewer);
                if (viewer.LoadFailed())
                {
                    exitCode = 1;
                    ShowWhyItClosed(console, options);
                }
                launchOnExit = editor.LaunchOnExit();
            }
            if (!options.statsPath.empty() && !viewer.Loading())   // (closed while still loading: nothing to report)
                viewer.WriteStats(options.statsPath);
        }
        if (editorRun)
            ray::ClosingStep("the editor's panels closed");
    }
    if (!options.headless)
        ray::ClosingStep("the renderer closed");

    // (The graphics card finished with everything first: a plugin frees what it made on the device.)
    if (ray::LoadedDenoiserPlugin() && deviceManager->GetDevice())
        deviceManager->GetDevice()->waitForIdle();
    ray::StopDenoiserPlugin();
    ray::EndVulkanPipelines();
    deviceManager->Shutdown();
    if (!options.headless)
        ray::ClosingStep("the graphics device closed");
    delete deviceManager;
    // File > Open Project or New Project: the engine again, on the other project, which waits for this one
    // to be gone before it starts (--after).
    if (!launchOnExit.empty())
    {
        std::string error;
        launchOnExit.push_back("--after");
        launchOnExit.push_back(std::to_string(ray::CurrentProcessId()));
        if (!ray::LaunchEngine(launchOnExit, error))
            std::fprintf(stderr, "Couldn't start the engine on the other project: %s\n", error.c_str());
    }
    ray::EndProcessAfterDenoiserPlugin(exitCode);   // (where a plugin ran: render/DenoiserPlugin.h)
    return exitCode;
}
