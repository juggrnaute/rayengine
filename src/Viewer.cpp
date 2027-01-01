// RayEngine - the scene viewer.
// Copyright (c) 2026 RayEngine contributors.

#include "audio/SoundScene.h"
#include "SystemWords.h"
#include "BuildPaths.h"
#include "ProgramFolder.h"
#include "project/ThirdParty.h"
#include "audio/SoundPrepare.h"
#include "scene/SoundComponents.h"
#include "scene/UiComponents.h"
#include "Viewer.h"
#include "WindowDevice.h"
#include "project/AssetSource.h"
#include "project/LicenseReport.h"
#include <rayengine/Input.h>
#include "render/PostShaderPass.h"
#include "render/VolumePass.h"
#include "render/ComputePasses.h"
#include "render/CausticsView.h"
#include "render/BindlessTable.h"
#include "play/PlayerQuality.h"
#include "render/Zeroed.h"
#include "render/SceneDecals.h"
#include "scene/DecalGrid.h"
#include "../shaders/DecalParameters.h"

#include "agents/ImageEncode.h"
#include "Screenshots.h"
#include "ClosingSteps.h"
#include "play/GameCamera.h"
#include "project/AgentGuide.h"
#include "play/ProjectComponents.h"
#include "project/AssetFiles.h"
#include "project/ContentFiles.h"
#include "project/GameAssets.h"
#include "project/RecentProjects.h"
#include "GameBuild.h"
#include "assets/ReducedTextureFiles.h"
#include "assets/PreviewStage.h"

#include <chrono>
#include <thread>
#include <donut/app/DeviceManager.h>
#include <donut/core/log.h>
#include <donut/core/vfs/VFS.h>
#include <donut/engine/CommonRenderPasses.h>
#include <donut/engine/DescriptorTableManager.h>
#include <donut/engine/Scene.h>
#include <donut/engine/ShaderFactory.h>
#include <donut/engine/TextureCache.h>
#include <donut/engine/ThreadPool.h>
#include <nvrhi/utils.h>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <fstream>
#include <iterator>
#include <cstring>
#include <map>
#include <unordered_set>

#include "assets/BlendShapes.h"
#include "assets/MeshCache.h"
#include "assets/MeshImport.h"
#include "project/AssetMeta.h"
#include "project/AssetRefresh.h"
#include "assets/TextureCompress.h"
#include "render/DeviceCheck.h"
#include "render/DeviceFeatures.h"
#include "render/VulkanMicromaps.h"
#include "render/VulkanPipelineCache.h"
#include "render/RayDenoiserSupport.h"
#include "assets/CubeLut.h"
#include "render/SceneFog.h"
#include "render/SceneOcean.h"
#include "render/SceneSun.h"
#include "render/SceneSky.h"
#include "render/SceneLights.h"
#include "render/SceneWind.h"
#include "render/SceneUpload.h"
#include "TerrainEdits.h"
#include "WaterContent.h"
#include "stats/ProcessMemory.h"
#include "stats/Stopwatch.h"

using namespace donut;
using namespace donut::math;

namespace ray
{
    // The frame's command list's memory for what it sends the GPU (uploads: in the computer's memory)
    // and for ray tracing builds' scratch (on the card). NVRHI makes a piece of each just the size of a
    // request too big for the current one, and keeps every piece for good, reusing one only when a
    // later request fits it: with its 64 KB default, requests of many sizes (the TLAS, Deform
    // refits, instance writes) piled up about 650 MB in a big scene (the author's laptop, 2026-11-05).
    // Bigger pieces let requests share them; a ceiling on the scratch makes it reuse the oldest piece
    // (after the GPU is done with it) instead of making another. Measured on the author's laptop
    // (2026-11-05, Scene maximized, "Not counted"): 8 MB uploads and 32 MB scratch: 349 -> 387 MB in
    // an empty scene (each frame in flight holds a piece), 604 MB in the big one; 4 MB and 8 MB: 349 MB
    // empty but 995 MB big (the TLAS's scratch, over 8 MB, back to pieces of its own). The first.
    static nvrhi::CommandListParameters FrameCommandListParameters()
    {
        nvrhi::CommandListParameters params;
        params.uploadChunkSize = 8 * 1024 * 1024;
        params.scratchChunkSize = 32 * 1024 * 1024;
        params.scratchMaxMemory = 384 * 1024 * 1024;
        return params;
    }

    namespace
    {
        // What the water the engine makes depends on (water W3): each Water's mode and shader and, for a
        // Plane, its place, turn and scale (an Ocean's height, and whether one is on, are SyncMadeOwners'). A change makes the
        // tiles again (once it has settled: a scale drag applies when it ends). Its shader's
        // settings aren't in it: those are written in place (Viewer::UpdateWaterLooks).
        uint64_t WaterSignature(SceneWorld& world)
        {
            // Each Water hashed on its own and the hashes added, so the order flecs visits them in
            // (which can change when entities move between tables) doesn't matter.
            // (On or off, and an Ocean's height, aren't in it: its tiles are hidden, shown and moved up and
            // down in place, Viewer::SyncMadeOwners. Which Ocean is the one made is.)
            uint64_t total = ProjectContent::ChosenOcean(world) * 0x2545f4914f6cdd1dull;
            world.World().each([&](flecs::entity entity, const Water& water) {
                if (!water.present || !world.InCurrentStage(entity))
                    return;
                uint64_t hash = 1469598103934665603ull;
                auto mix = [&](const void* data, size_t bytes) {
                    const uint8_t* p = static_cast<const uint8_t*>(data);
                    for (size_t i = 0; i < bytes; ++i)
                        hash = (hash ^ p[i]) * 1099511628211ull;
                };
                const uint64_t id = entity.id();
                mix(&id, sizeof(id));
                mix(&water.mode, sizeof(water.mode));
                const std::string shader = water.shader.ToString();
                mix(shader.data(), shader.size());
                if (const WorldTransform* transform = entity.try_get<WorldTransform>())
                {
                    if (water.mode != Water::Mode::Ocean)
                    {
                        mix(&water.width, sizeof(float));
                        mix(&water.length, sizeof(float));
                        mix(&transform->value, sizeof(transform->value));
                    }
                }
                total += hash * 0x9e3779b97f4a7c15ull;
            });
            return total;
        }
    }

    static std::filesystem::path FindAssetsFolder()
    {
        // The editor's fonts. Development builds run from build/bin; the repository's assets folder is
        // known at compile time.
        std::filesystem::path candidates[] = {
            ResourceFolder() / "assets",
            ThisBuild().source / "assets",
        };
        for (const auto& path : candidates)
            if (std::filesystem::exists(path / "fonts"))
                return path;
        return {};
    }

    Viewer::Viewer(app::DeviceManager* deviceManager, const Options& options)
        : ApplicationBase(deviceManager)
        , m_options(options)
        , m_bindingCache(deviceManager->GetDevice())
    {
        m_settings.maxBounces = options.mode == RenderMode::RealTimeDirect ? 0u : std::min(options.maxBounces, 4u);
        if (m_settings.maxBounces == 0 && m_options.mode == RenderMode::RealTime)
            m_options.mode = RenderMode::RealTimeDirect;   // (--bounces 0: direct light only)
        m_settings.diEnvironmentSamples = options.diEnvironmentSamples;
        m_settings.diBrdfSamples = options.diBrdfSamples;
        m_settings.lightPicking = options.lightPicking;
        m_settings.captureJitter = !options.captureTargetsPath.empty();   // (targets: anti-aliased, frames added up)
        m_settings.lightCandidates = options.lightCandidates;
        m_settings.testNoMirrorPaths = options.testNoMirrorPaths;
        m_settings.testRandomFirstBounce = options.testRandomFirstBounce;
        m_settings.testLeavesStopBounces = options.testLeavesStopBounces;
        m_settings.testPlainBounces = options.testPlainBounces;
        if (options.testBounceCompute || options.testBouncePipeline)
            m_settings.ptPipeline = !options.testBounceCompute;
        m_settings.testNoLampsFirstGlass = options.testNoLampsFirstGlass;
        m_settings.testNoLampsLaterGlass = options.testNoLampsLaterGlass;
        m_settings.testNoLampsTurnedBack = options.testNoLampsTurnedBack;
        if (options.testCameraCompute)
            m_settings.gbufferPipeline = false;
        if (!options.resolution.empty() && !ParseQualityResolution(options.resolution, m_resolution))
            log::warning("--resolution %s: native, quality, balanced or performance.", options.resolution.c_str());
        m_mode = options.player ? RenderMode::RealTime : options.mode;   // (a game: no reference path tracer)
        m_denoiser = options.denoiser;
        m_settings.debugView = uint32_t(options.view);
        m_settings.primarySurfaceReplacement = options.mirrors;
        m_settings.rayTracingPipeline = options.rayTracingPipeline;
        if (!options.player)
        {
            // (What ray::Graphics::Get says in the editor: a window, no vsync.)
            m_graphics.display = GameGraphics::Display::Windowed;
            m_graphics.vsync = false;
        }
    }

    Viewer::~Viewer()
    {
        if (m_soundStart.joinable())
            m_soundStart.join();   // (the audio device still opening: finished before anything goes)
        // A game still playing (the player quitting, or the editor closed mid-play) stops first,
        // while the scene it puts back is still there: members go in reverse order, and the scene's
        // document went before the game runtime, which then wrote into freed memory on the way out
        // (2026-10-26: a crash quitting RayPlayer).
        if (m_gameRuntime && m_gameRuntime->Playing())
            m_gameRuntime->End();
        m_soundScene.End(m_sound);
        // (Closed while the pipelines were being made: they finish before what they fill goes.)
        if (m_loadTask.valid())
            m_loadTask.wait();
        if (m_shaderLoadThread.joinable())
        {
            ClosingStep("waiting for the shaders being loaded");
            m_shaderLoadThread.join();
        }
        if (m_shaderBuild.Running())
            ClosingStep("waiting for the shader compile to finish");
        if (!m_options.headless)
            ClosingStep("the renderer's own parts going");
        SetThemeLoader({});   // (it reads through this Viewer)
    }

    bool Viewer::Init(bool deferLoading)
    {
        // Sound: the default audio device (none for a headless render). With none, a Console line and
        // silence; nothing else changes. Started on a thread of its own: opening the device can take most
        // of a second (2026-11-17: the white window before the loading screen came back with
        // sound), and nothing needs it before the editor is up.
        // A streamed sound (S4a) is named by its path in Assets/: the project's file, or its part of a
        // built game's pack (sounds are packed uncompressed for this: GamePack).
        m_sound.SetStreamLocator([this](const std::string& name, SoundStreamSpan& span) {
            if (!m_project)
                return false;
            std::filesystem::path file;
            if (!ContentFiles::Locate(m_project->AssetsFolder() / FromUtf8(name), file, span.offset, span.size))
                return false;
            span.file = ToUtf8(file);
            return true;
        });
        m_soundStart = std::thread([this, device = !m_options.headless] {
            std::string error;
            if (m_sound.Start(device, error))
                log::info("Sound: playing through the default audio device.");
            else if (!error.empty())
                log::warning("Sound: %s.", error.c_str());
            m_soundStarted = true;
        });
        // The Themes links read (game UI U4b): their asset's file, read the first time one's asked for
        // (from the project's folder, or a built game's pack).
        SetThemeLoader([this](const Guid& theme, ThemeData& data) {
            const AssetRecord* record = m_assets ? m_assets->Find(theme) : nullptr;
            if (!record || record->type != AssetType::Theme || !m_rootFs)
                return false;
            const std::shared_ptr<vfs::IBlob> blob = m_rootFs->readFile(std::filesystem::path("/project") / FromUtf8(record->path));
            if (!blob || !blob->data())
                return false;
            std::string error;
            if (!ParseTheme(std::string(static_cast<const char*>(blob->data()), blob->size()), data, error))
            {
                log::warning("Theme %s: %s", record->path.c_str(), error.c_str());
                return false;
            }
            if (!error.empty())
                log::warning("Theme %s: %s", record->path.c_str(), error.c_str());
            return true;
        });
        nvrhi::IDevice* device = GetDevice();
        if (const std::string problem = DeviceProblem(device); !problem.empty())
        {
            log::error("%s", problem.c_str());
            return false;
        }
        // (Vulkan: the shaders' versions for this graphics card, kept between starts. Before the first pipeline.)
        if (m_options.pipelineCache)
            KeepVulkanPipelines(device);
        // Opacity micromaps (DXR 1.2, performance P4): cutout leaves cheaper to trace where the GPU and
        // driver have them.
        if (!device->queryFeatureSupport(nvrhi::Feature::RayTracingOpacityMicromap))
            log::info("Opacity micromaps: not supported by this GPU or driver (cutouts are traced without them, a little slower).");
        else if (device->getGraphicsAPI() == nvrhi::GraphicsAPI::VULKAN)
        {
            // (Before the first shader is made: render/VulkanMicromaps.)
            const bool declared = m_options.declareVulkanMicromaps && DeclareVulkanMicromaps(device);
            log::info("Opacity micromaps: on%s.", declared ? ", declared to Vulkan" : m_options.declareVulkanMicromaps ? "" : "; not declared to Vulkan (--vulkan-undeclared-micromaps)");
        }
        if (device->getGraphicsAPI() == nvrhi::GraphicsAPI::VULKAN)
            log::info("Ray reordering: %s.", VulkanRayReordering(device) ? "on for bounce light"
                : "not supported by this GPU or driver (bounce light costs more)");
        // RayDenoiser (raydenoiser-engine): its network runs on Shader Model 6.10's matrix operations, which only some
        // drivers have yet; everything else runs without them.
        log::info("RayDenoiser: %s.", QueryRayDenoiserSupport(device).Describe().c_str());

        const char* shaderType = app::GetShaderTypeName(device->getGraphicsAPI());
        const std::filesystem::path exeDir = ResourceFolder();
        const std::filesystem::path assets = FindAssetsFolder();
        if (assets.empty())
        {
            log::error("Couldn't find the assets folder.");
            return false;
        }

        m_rootFs = std::make_shared<vfs::RootFileSystem>();
        m_rootFs->mount("/shaders/donut", exeDir / "shaders/framework" / shaderType);
        m_rootFs->mount("/shaders/rayengine", exeDir / "shaders/rayengine" / shaderType);
        // (RayDenoiser's Shader Model 6.10 shaders: D3D12 only, so only a dxil folder.)
        m_rootFs->mount("/shaders/raydenoiser", exeDir / "shaders/raydenoiser" / shaderType);
        m_rootFs->mount("/assets", assets);

        m_shaderFactory = std::make_shared<engine::ShaderFactory>(device, m_rootFs, "/shaders");
        m_CommonPasses = std::make_shared<engine::CommonRenderPasses>(device, m_shaderFactory);

        // Bindless tables: vertex/index buffers in space 1, textures in space 2.
        nvrhi::BindlessLayoutDesc bindlessDesc;
        bindlessDesc.visibility = nvrhi::ShaderType::All;
        bindlessDesc.firstSlot = 0;
        bindlessDesc.maxCapacity = kBindlessCapacity;
        bindlessDesc.registerSpaces = {
            nvrhi::BindingLayoutItem::RawBuffer_SRV(1),
            nvrhi::BindingLayoutItem::Texture_SRV(2),
            nvrhi::BindingLayoutItem::Texture_SRV(3),   // (the same textures read as 3D: the clouds' baked noise)
        };
        m_bindlessLayout = device->createBindlessLayout(bindlessDesc);
        m_descriptorTable = std::make_shared<engine::DescriptorTableManager>(device, m_bindlessLayout);
        m_TextureCache = std::make_shared<engine::TextureCache>(device, m_rootFs, m_descriptorTable);


        // The surface shaders' headers: the order they're numbered in matches the compiled switch
        // (shaders/surface/SurfaceShaders.generated.hlsli, made from the same files).
        {
            std::vector<std::string> warnings;
            m_libraryFolder = exeDir / "shaders/library";
            m_engineShaders.Load(m_libraryFolder, "library/", warnings);
            for (const std::string& warning : warnings)
                log::warning("Shaders: %s", warning.c_str());
            m_surfaceShaders = m_engineShaders;
            m_shaderSetup = ShaderBuildSetup::FromBuild(exeDir, exeDir / "shaders/rayengine" / shaderType,
                device->getGraphicsAPI() == nvrhi::GraphicsAPI::VULKAN);
            if (m_surfaceShaders.StandardIndex() < 0)
                log::warning("Shaders: the engine's shader library (shaders/library beside the executable) has no Standard shader; "
                             "materials will draw with defaults.");
        }

        m_commandList = device->createCommandList(FrameCommandListParameters());
        m_assetsFolder = assets;

        if (!m_options.projectPath.empty() && !OpenProject())
            return false;
        // The rest (the assets, the project's shaders, the scene) step by step: in the editor one step
        // a frame, so its loading screen shows what's happening and the window stays responsive
        // (2026-10-18: it showed a white box and stopped responding while a project loaded);
        // here and now otherwise (headless, benchmarks).
        m_loadStep = 0;
        m_loadingText = m_options.player ? "Preparing the renderer" : "Preparing the renderer: the reference path tracer's shaders";
        m_loadingShownText = m_loadingText;
        m_loadStepStart = std::chrono::steady_clock::now();
        if (!deferLoading)
            while (Loading())
                if (!ContinueLoading())
                    return false;
        return true;
    }

    bool Viewer::ContinueLoading()
    {
        nvrhi::IDevice* device = GetDevice();
        // Each step logged as it starts and with how long it took: after a shader change the driver
        // compiles the pipelines anew, minutes with nothing else logged (2026-10-25: "its
        // started hanging at this step for over 10 min"), and this says which step is slow.
        const auto stepStart = std::chrono::steady_clock::now();
        const std::string stepText = m_loadingText;
        // (Only the slow steps, said after; while one runs the loading screen says which: the author,
        // 2026-11-03, fewer Console lines.)
        auto timed = [](const char* what, auto&& make) {
            const auto start = std::chrono::steady_clock::now();
            const bool made = make();
            if (const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(); took >= 2.0)
                log::info("Start: %s took %.1f s", what, took);
            return made;
        };
        switch (m_loadStep)
        {
        case 0:
            // The renderers' pipelines (compiling them is most of a start's wait before a project
            // opens; 2026-10-18: the white window lasted until the denoiser was ready).
            // A game has no reference path tracer (2026-10-27: its pipelines were most of a
            // built game's first start, a minute or more, for a view only the editor offers).
            if (m_options.player)
            {
                m_settings.rayTracingPipeline = false;
                m_loadingText = "Preparing the renderer: real-time lighting, the denoisers, the sky";
                break;
            }
            // The reference's pipeline made here, while the loading screen shows, not when it's first
            // ticked (2026-11-01: "no need to hang the editor mid-use"; about a second once the
            // driver has it cached). Its compute version only if that's wanted (MakeReference).
            m_pathTrace = std::make_unique<PathTracePass>(device, m_shaderFactory, m_bindlessLayout);
            if (!timed("the reference's pipeline", [&] { return MakeReference(); }))
            {
                log::error("Failed to create the path tracing pipeline (are the shaders built?).");
                return false;
            }

            m_loadingText = "Preparing the renderer: real-time lighting, the denoisers, the sky";
            break;
        case 1:
            m_lighting = std::make_unique<LightingPass>(device, m_shaderFactory, m_bindlessLayout);
            if (!timed("the real-time lighting's pipelines", [&] { return m_lighting->CreatePipelines(); }))
            {
                log::error("Failed to create the real-time renderer's pipelines (are the shaders built?).");
                return false;
            }
            // Bounce light's paths through a ray tracing pipeline (the default since 2026-10-30, but on a
            // Mac: kBounceLightPipeline), else the compute versions.
            // (Their compute versions made only where these can't be: SetPathPipeline, SetCameraPipeline.)
            SetPathPipeline(m_settings.ptPipeline);
            SetCameraPipeline(m_settings.gbufferPipeline);

            // Post effects (2026-10-15): exposure, bloom and tone mapping for both renderers.
            m_post = std::make_unique<PostPass>(device, m_shaderFactory);
            if (!m_post->CreatePipelines())
            {
                log::error("Failed to create the post effects' pipelines (are the shaders built?).");
                return false;
            }
            // The bad pixel finder (a debugging aid: without it, the rest works).
            m_badValues = std::make_unique<BadValueCheck>(device, m_shaderFactory);
            if (!m_badValues->CreatePipeline())
                log::warning("The bad pixel finder didn't load (View > Debug > Find Bad Pixels won't report).");

            // Leaning (Deform D1): without it, nothing leans (a warning, not a failure).
            m_lean = std::make_unique<LeanPass>(device, m_shaderFactory);
            if (!m_lean->CreatePipeline())
                log::warning("The lean pass's shader didn't load: nothing will lean in the wind.");
            m_deform = std::make_unique<DeformPass>(device, m_shaderFactory, m_bindlessLayout);
            m_deform->SetTextures(m_descriptorTable->GetDescriptorTable());
            if (!m_deform->CreatePipeline())
                log::warning("The deform pass's shader didn't load: no mesh will bend.");

            // The sky (lights and sky K2): without its shaders, scenes have a black sky.
            m_sky = std::make_unique<SkyPass>(device, m_shaderFactory, m_bindlessLayout);
            if (!m_sky->CreatePipelines())
                log::warning("The sky's shaders didn't load: the sky will be black.");
            // A project's own full-screen effect (post shaders): nothing drawn without its shader.
            m_postShader = std::make_unique<PostShaderPass>(device, m_shaderFactory, m_bindlessLayout);
            if (!m_postShader->CreatePipeline())
                log::warning("The Post Shader pass's shader didn't load: Post Shader components do nothing.");
            // The scene's Volumes (decision 0025, step 2): their shader made when a scene first has one.
            m_volumes = std::make_unique<VolumePass>(device, m_shaderFactory, m_bindlessLayout);
            // A project's own compute passes (decision 0024): their kernels come with the project's shaders.
            m_computePasses = std::make_unique<ComputePasses>(device, m_shaderFactory, m_bindlessLayout, m_descriptorTable);
            m_computeBlock = NoComputeTexturesBlock();
            // The sky without clouds, for every pass that draws the clouds over it (lights and sky K4a).
            m_clearSkyDescriptor = m_descriptorTable->CreateDescriptorHandle(nvrhi::BindingSetItem::Texture_SRV(0, m_sky->ClearSky()));
            m_cloudShadowDescriptor = m_descriptorTable->CreateDescriptorHandle(nvrhi::BindingSetItem::Texture_SRV(0, m_sky->CloudShadows()));
            m_cloudPanoramaDescriptor = m_descriptorTable->CreateDescriptorHandle(nvrhi::BindingSetItem::Texture_SRV(0, m_sky->CloudPanorama()));
            m_cloudShapeDescriptor = m_descriptorTable->CreateDescriptorHandle(nvrhi::BindingSetItem::Texture_SRV(0, m_sky->CloudShapeNoise()));
            m_cloudDetailDescriptor = m_descriptorTable->CreateDescriptorHandle(nvrhi::BindingSetItem::Texture_SRV(0, m_sky->CloudDetailNoise()));
            for (int i = 0; i < 2; ++i)
                m_cloudCoverDescriptors[i] = m_descriptorTable->CreateDescriptorHandle(nvrhi::BindingSetItem::Texture_SRV(0, m_sky->CloudCoverTexture(i)));

            // The simulated ocean (the Water shader, R1): without its shaders, that water stays flat.
            m_ocean = std::make_unique<OceanPass>(device, m_shaderFactory);
            if (!m_ocean->CreatePipelines())
                log::warning("The ocean's shaders didn't load: water on the Water shader will be flat.");
            for (int set = 0; set < 2; ++set)
                for (int c = 0; c < OCEAN_CASCADES; ++c)
                {
                    m_oceanDisplacement[set][c] = m_descriptorTable->CreateDescriptorHandle(nvrhi::BindingSetItem::Texture_SRV(0, m_ocean->Displacement(set, c)));
                    m_oceanSlopes[set][c] = m_descriptorTable->CreateDescriptorHandle(nvrhi::BindingSetItem::Texture_SRV(0, m_ocean->Slopes(set, c)));
                }
            m_oceanGlitter = m_descriptorTable->CreateDescriptorHandle(nvrhi::BindingSetItem::Texture_SRV(0, m_ocean->GlitterTable()));
            // Its living foam (R3): without its shader, the Water shader's crests stay clear.
            // Waves feeling the bottom (R4a): without its shaders, the open sea's waves run up to the shore.
            m_shore = std::make_unique<ShorePass>(device, m_shaderFactory);
            if (!m_shore->CreatePipelines())
                log::warning("The shore map's shaders didn't load: the Water shader's waves won't feel the bottom.");
            for (int which = 0; which < 2; ++which)
                m_shoreDescriptors[which] = m_descriptorTable->CreateDescriptorHandle(nvrhi::BindingSetItem::Texture_SRV(0, m_shore->ShaderMap(which)));
            // The swash (R4b): without its shaders, the water's edge has the waves washing up the beach instead.
            m_swash = std::make_unique<SwashPass>(device, m_shaderFactory,
                std::array<nvrhi::ITexture*, 2>{ m_shore->ShaderMap(0), m_shore->ShaderMap(1) });
            if (!m_swash->CreatePipelines())
                log::warning("The swash's shaders didn't load: the Water shader's Surf won't run up the beach.");
            for (int which = 0; which < 2; ++which)
            {
                m_swashDescriptors[which] = m_descriptorTable->CreateDescriptorHandle(nvrhi::BindingSetItem::Texture_SRV(0, m_swash->ShaderMap(which)));
                m_wetDescriptors[which] = m_descriptorTable->CreateDescriptorHandle(nvrhi::BindingSetItem::Texture_SRV(0, m_swash->WetMap(which)));
            }
            // Caustics (R6): without their shaders, the sea's bottom takes even light.
            m_caustics = std::make_unique<CausticsPass>(device, m_shaderFactory, m_bindlessLayout);
            if (!m_caustics->CreatePipelines())
                log::warning("The caustics' shaders didn't load: the light on the sea's bottom won't move with the waves.");
            for (int which = 0; which < 2; ++which)
                m_causticDescriptors[which] = m_descriptorTable->CreateDescriptorHandle(nvrhi::BindingSetItem::Texture_SRV(0, m_caustics->Map(which)));
            // Spray and mist over the surf (R5): without its shader, the surf throws up none.
            m_spray = std::make_unique<SprayPass>(device, m_shaderFactory,
                std::array<nvrhi::ITexture*, 2>{ m_shore->ShaderMap(0), m_shore->ShaderMap(1) });
            if (!m_spray->CreatePipeline())
                log::warning("The spray's shader didn't load: the Water shader's breaking waves won't throw up spray.");
            if (m_lighting && m_lighting->Fog())
                m_lighting->Fog()->SetSpray(m_spray->Result());   // (the fog draws it)
            // Particles (P1): without their shaders, emitters give off nothing.
            m_particles = std::make_unique<ParticlePass>(device, m_shaderFactory, m_bindlessLayout);
            if (!m_particles->CreatePipelines())
                log::warning("The particles' shaders didn't load: Particle Emitters give off nothing.");
            m_ripples = std::make_unique<RipplePass>(device, m_shaderFactory);
            if (!m_ripples->CreatePipeline())
                log::warning("The wakes' shader didn't load: things moving through water leave no wake.");
            for (int which = 0; which < 2; ++which)
                m_rippleDescriptors[which] = m_descriptorTable->CreateDescriptorHandle(nvrhi::BindingSetItem::Texture_SRV(0, m_ripples->ShaderMap(which)));
            m_foam = std::make_unique<FoamPass>(device, m_shaderFactory, *m_ocean,
                std::array<nvrhi::ITexture*, 2>{ m_shore->ShaderMap(0), m_shore->ShaderMap(1) },
                std::array<nvrhi::ITexture*, 2>{ m_swash->ShaderMap(0), m_swash->ShaderMap(1) },
                std::array<nvrhi::ITexture*, 2>{ m_ripples->ShaderMap(0), m_ripples->ShaderMap(1) });
            if (!m_foam->CreatePipeline())
                log::warning("The foam's shader didn't load: water on the Water shader will have no foam on its crests.");
            for (int which = 0; which < 2; ++which)
                m_foamDescriptors[which] = m_descriptorTable->CreateDescriptorHandle(nvrhi::BindingSetItem::Texture_SRV(0, m_foam->Texture(which)));

            // Game UI (docs/plans/ui.md), in the editor and in games.
            m_ui = std::make_unique<UiPass>(device, m_shaderFactory);
            if (!m_ui->CreatePipelines())
            {
                log::warning("The game UI's shaders didn't load: Screens won't show.");
                m_ui.reset();
            }

            // (The editor's: a game has no clicking to select, nor a selection to outline. Their shaders
            // aren't in a game's folder.)
            if (!m_options.headless && !m_options.player)
            {
                m_pick = std::make_unique<PickPass>(device, m_shaderFactory, m_bindlessLayout);
                m_surfacePick = std::make_unique<PickPass>(device, m_shaderFactory, m_bindlessLayout);
                if (!m_pick->CreatePipeline() || !m_surfacePick->CreatePipeline())
                {
                    log::warning("Picking isn't available (the editor's Pick shader didn't load); clicking won't select.");
                    m_pick.reset();
                    m_surfacePick.reset();
                }
                m_outline = std::make_unique<SelectionOutlinePass>(device, m_shaderFactory);
                if (!m_outline->CreatePipelines())
                {
                    log::warning("The selection outline isn't available (its shaders didn't load).");
                    m_outline.reset();
                }
            }

            m_profiler = std::make_unique<Profiler>(device);
            m_gpuMemory = std::make_unique<GpuMemory>(device);
            m_lighting->SetProfiler(m_profiler.get());
            break;
        case 2:
            // (On the main thread: steps 0 and 1 may run on another, only making pipelines and textures.)
            // The denoiser plugin, if one is installed (found and started before the device was made: main): whether
            // it can run on this device.
            m_dlss = LoadedDenoiserPlugin();
            if (m_dlss)
            {
                m_dlss->AfterDevice(GetDevice());
                log::info("%s", m_dlss->Status().c_str());
            }
            m_lighting->SetDlss(m_dlss && m_dlss->Available() ? m_dlss : nullptr);
            {
                // RayDenoiser's network (--raydenoiser, or raydenoiser.rdnn beside the program), where it can run. (Here, on the
                // main thread: loading uploads its weights.)
                const std::filesystem::path weights = m_options.rayDenoiser.empty()
                    ? ResourceFolder() / "raydenoiser.rdnn" : std::filesystem::path(m_options.rayDenoiser);
                m_rayDenoiser = std::make_unique<RayDenoiserStage>();
                const std::string why = m_rayDenoiser->Load(GetDevice(), *m_shaderFactory, weights.string(), m_options.rayDenoiserHalf, m_options.rayDenoiserHalfLayers, m_options.rayDenoiserJoinedInput, m_options.rayDenoiserWatch, m_options.rayDenoiserExposureFloor, m_options.rayDenoiserInputDither);
                if (why.empty())
                    log::info("RayDenoiser: ready (%s).", m_rayDenoiser->Status().c_str());
                else
                    log::info("RayDenoiser off: %s.", why.c_str());
                m_lighting->SetRayDenoiser(m_rayDenoiser.get());
            }
            // An installed denoiser plugin denoises where it can run (2026-12-08: "set the preferred denoiser to
            // DLSS for now, if it is installed (since it is better)"; with RayDenoiser first, as it was since 2026-12-06,
            // no built game would ever have run the plugin it ships). Else RayDenoiser wherever it can run (its network
            // found, a driver with Shader Model 6.10). Elsewhere nothing denoises: the picture is the noisy light.
            // (--raydenoiser <file> asks for RayDenoiser by name, and --no-denoiser-plugin for no plugin: RayDenoiser
            // first then, as the capture and scoring scripts expect.)
            m_settings.dlssRR = m_options.dlss && m_options.rayDenoiser.empty() && m_dlss && m_dlss->Available();
            m_settings.rayDenoiser = !m_settings.dlssRR && RayDenoiserAvailable();
            m_loadingText = m_project && HasCode() ? "Building the project's code" : m_project ? "Reading the project's assets" : "Loading the scene";
            break;
        case 3:
            // The project's code (gameplay G2): built now, loaded before the prefabs are read, so
            // the components it adds are known when they are.
            if (m_project && HasCode() && m_options.player)
            {
                // The player (game builds GB2): the code as the editor last built it, not built again
                // (a game's player has no compiler).
                // (A built game's beside its pack: a library can't be loaded from inside one.)
                const std::filesystem::path library = !m_options.packPath.empty()
                    ? FromUtf8(m_options.packPath).parent_path() / GameCode::LibraryFileName()
                    : CodeBuild::ForProject(m_project->Root()).outputFolder / GameCode::LibraryFileName();
                std::error_code ec;
                if (std::filesystem::exists(library, ec))
                    ReloadCode(library, true);
                else
                    log::error("The project's code hasn't been built: open the project in the editor once (it builds it), then play it here.");
            }
            else if (m_project && HasCode())
            {
                m_codeBuildAtLoad = true;
                m_codeBuild.Start(CodeBuild::ForProject(m_project->Root()));
            }
            break;
        case 4:
            if (m_codeBuild.Running())
            {
                PumpCodeBuild();
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                return true;   // (this step again next frame)
            }
            PumpCodeBuild();
            m_loadingText = m_project ? "Reading the project's assets" : "Loading the scene";
            if (m_project && !LoadProjectAssets())
                return false;
            m_loadingText = m_project && !ProjectShaderFiles().empty() ? "Compiling the project's shaders" : "Loading the scene";
            break;
        case 5:
            // A project's own shaders: compiled into the passes before anything is drawn when headless,
            // in the background otherwise (materials using them draw as Standard until it's done).
            if (m_project && !ProjectShaderFiles().empty())
            {
                StartShaderBuild();
                if (m_options.headless)
                {
                    m_shaderBuild.Wait();
                    if (std::optional<ShaderBuildResult> result = m_shaderBuild.Take())
                        ApplyShaderBuild(*result);
                }
            }
            m_loadingText = m_openScene.empty() ? std::string("Loading the scene")
                : "Loading " + ToUtf8(FromUtf8(m_openScene).filename()) + " (meshes, textures, terrain)";
            break;
        case 6:
            if (!BuildContent())
                return false;
            PlaceDefaultCamera();
            UpdateStats();
            ApplicationBase::SceneLoaded();   // tells Donut's app loop it can start rendering
            m_loadingText.clear();
            break;
        default:
            break;
        }
        if (const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - stepStart).count(); !stepText.empty() && took >= 2.0)
            log::info("Start: %s took %.1f s", stepText.c_str(), took);
        ++m_loadStep;
        return true;
    }

    bool Viewer::OpenProject()
    {
        std::string error;
        m_project = m_options.newProject ? Project::Create(m_options.projectPath, error) : Project::Open(m_options.projectPath, error);
        if (!m_project)
        {
            log::error("%s", error.c_str());
            return false;
        }
        if (m_options.newProject)
            log::info("Created project '%s' at %s", m_project->Name().c_str(), ToUtf8(m_project->Root()).c_str());
        // (Code lives in Assets since 2026-12-22, decision 0028: a Code folder from before isn't built.)
        if (std::error_code ec; !m_options.player && std::filesystem::is_directory(m_project->Root() / "Code", ec))
            log::warning("This project has a Code folder beside Assets, which isn't built any more: move its .cpp and .h files into Assets.");
        // AGENTS.md (agents plan A1): a new project gets one; an older one with one gets its
        // "This machine" paths brought up to date.
        if (!m_options.headless && !m_options.player)
        {
            std::string guideError;
            if (!WriteAgentGuide(m_options.newProject, guideError))
                log::warning("%s.", guideError.c_str());
        }

        // File > Open Recent lists it first from now on (not for the player: it's the game, not editing).
        if (const std::filesystem::path settings = UserSettingsFolder(); !settings.empty() && !m_options.player)
        {
            RecentProjects recent;
            recent.Load(settings / "RecentProjects.txt");
            recent.Add(m_project->Root());
            recent.Save(settings / "RecentProjects.txt");
        }

        return true;
    }

    bool Viewer::LoadProjectAssets()
    {
        m_assets = std::make_unique<AssetDatabase>(m_project->AssetsFolder(), m_project->CacheFolder() / "AssetHashes.json");
        ForgetThemes();   // (another project's, read before)
        if (ContentFiles::InPack(m_project->Root()))
        {
            // A built game (game builds GB4): its assets as the pack's table lists them, read from the pack.
            std::string table, tableError;
            std::vector<AssetRecord> records;
            if (!ReadTextFile(m_project->CacheFolder() / "AssetTable.json", table) || !ParseAssetTable(table, records, tableError))
            {
                log::error("The game's pack has no readable asset table%s.", tableError.empty() ? "" : (": " + tableError).c_str());
                return false;
            }
            m_assets->SetFrozen(records);
            m_rootFs->mount("/project", ContentFiles::PackFileSystem(m_project->AssetsFolder()));
            m_rootFs->mount("/cache", ContentFiles::PackFileSystem(m_project->CacheFolder()));
            MountReducedTextures();
        }
        else
        {
            m_rootFs->mount("/project", m_project->AssetsFolder());   // textures load through Donut's file system
            m_rootFs->mount("/cache", m_project->CacheFolder());       // (and their compressed copies)
            MountReducedTextures();
            // Sources kept the old way (a Source.json for a whole folder) moved into each file's sidecar,
            // once (2026-11-20), before the files' sidecars are read.
            if (!m_options.player)
            {
                std::vector<std::string> problems;
                if (const size_t converted = ConvertSourceFiles(m_project->AssetsFolder(), problems))
                    log::info("Moved %zu Source.json %s into each of their files' sidecars.", converted, converted == 1 ? "file" : "files");
                for (const std::string& problem : problems)
                    log::warning("Couldn't move a source into its file: %s", problem.c_str());
            }
        }
        m_assets->Refresh();
        std::map<std::string, uint32_t> counts;
        for (const auto& [path, guid] : m_assets->Paths())
            ++counts[AssetTypeName(m_assets->Find(guid)->type)];
        std::string summary;
        for (const auto& [type, count] : counts)
            summary += (summary.empty() ? "" : ", ") + std::to_string(count) + " " + type;
        log::info("Project '%s': %zu assets (%s) in %s", m_project->Name().c_str(), m_assets->Count(),
            summary.empty() ? "none yet" : summary.c_str(), ToUtf8(m_project->AssetsFolder()).c_str());
        for (const std::string& warning : m_assets->TakeWarnings())
            log::warning("Assets: %s", warning.c_str());

        // Decision 0017: a project from before objects faced +Z has its cameras and lights turned once.
        if (!ContentFiles::InPack(m_project->Root()) && !m_project->FrontIsPlusZ())
        {
            ProjectContent project(*m_project, *m_assets);
            std::vector<std::string> turned;
            std::string error;
            if (!project.TurnToFrontPlusZ(turned, error))
                log::error("Couldn't turn the project's cameras and lights to face +Z (decision 0017): %s. Nothing was changed; "
                           "they may look and shine the wrong way until it can be.", error.c_str());
            else
            {
                m_project->SetFrontIsPlusZ();
                std::string saveError;
                if (!m_project->Save(saveError))
                    log::warning("%s", saveError.c_str());
                if (turned.empty())
                    log::info("Objects now face +Z (their front, as Blender's and glTF's files do): nothing in this project needed turning.");
                else
                {
                    log::info("Objects now face +Z (their front, as Blender's and glTF's files do). Turned %zu cameras and lights half "
                              "round so they look and shine where they did (a scene open in another editor should be reloaded):",
                        turned.size());
                    for (const std::string& line : turned)
                        log::info("  %s", line.c_str());
                }
                m_assets->Refresh();
            }
        }

        // Project commands (until the editor has them).
        m_openScene = m_options.openScene;
        if (m_options.createPrefabs || !m_options.createScene.empty())
        {
            ProjectContent project(*m_project, *m_assets);
            if (m_options.createPrefabs && project.CreatePrefabs().empty() && project.warnings.empty())
                log::debug("Assets: every mesh already has a prefab");
            if (!m_options.createScene.empty())
            {
                std::string error;
                if (project.CreateScene(m_options.createScene, error, m_options.scatter))
                    m_openScene = m_options.createScene;
                else
                    log::warning("Couldn't make the scene: %s", error.c_str());
            }
            for (const std::string& message : project.messages)
                log::info("Assets: %s", message.c_str());
            for (const std::string& warning : project.warnings)
                log::warning("Assets: %s", warning.c_str());
            // The new files exist on disk; the database adds them (and their sidecars) now.
            m_assets->Refresh();
            m_assets->Refresh();
            m_assets->Refresh();
            m_assets->TakeWarnings();
        }

        // A new project starts with a cube on a standard material in SampleScene (2026-10-12).
        if (m_options.newProject && m_openScene.empty())
        {
            ProjectContent project(*m_project, *m_assets);
            std::string scene, error;
            if (project.CreateStarterContent(scene, error))
            {
                m_openScene = scene;
                // The game's first scene (File > Build Settings).
                if (const AssetRecord* record = m_assets->FindByPath(scene); record && m_project->GameScenes().empty())
                    SetGameScenes({ record->guid });
            }
            else
                log::warning("Assets: couldn't make the new project's starting content: %s", error.c_str());
            for (const std::string& message : project.messages)
                log::info("Assets: %s", message.c_str());
            for (const std::string& warning : project.warnings)
                log::warning("Assets: %s", warning.c_str());
            m_assets->TakeWarnings();
        }

        // The fog test scene (after a new project's cube exists), opened.
        if (m_options.createFogSample)
        {
            ProjectContent project(*m_project, *m_assets);
            std::string scene, error;
            if (project.CreateFogSample(scene, error))
                m_openScene = scene;
            else
                log::warning("Couldn't make the fog test scene: %s", error.c_str());
            for (const std::string& message : project.messages)
                log::info("Assets: %s", message.c_str());
            for (const std::string& warning : project.warnings)
                log::warning("Assets: %s", warning.c_str());
            m_assets->TakeWarnings();
        }

        // The wind test scene (Deform D1), the same way.
        if (m_options.createWindSample)
        {
            ProjectContent project(*m_project, *m_assets);
            std::string scene, error;
            if (project.CreateWindSample(scene, error))
                m_openScene = scene;
            else
                log::warning("Couldn't make the wind test scene: %s", error.c_str());
            for (const std::string& message : project.messages)
                log::info("Assets: %s", message.c_str());
            for (const std::string& warning : project.warnings)
                log::warning("Assets: %s", warning.c_str());
            m_assets->TakeWarnings();
        }

        // The deform test scene (Deform D2), the same way.
        if (m_options.createDeformSample)
        {
            ProjectContent project(*m_project, *m_assets);
            std::string scene, error;
            if (project.CreateDeformSample(scene, error))
                m_openScene = scene;
            else
                log::warning("Couldn't make the deform test scene: %s", error.c_str());
            for (const std::string& message : project.messages)
                log::info("Assets: %s", message.c_str());
            for (const std::string& warning : project.warnings)
                log::warning("Assets: %s", warning.c_str());
            m_assets->TakeWarnings();
        }

        // The wave test scene (Deform D5), the same way.
        if (m_options.createWaveSample)
        {
            ProjectContent project(*m_project, *m_assets);
            std::string scene, error;
            if (project.CreateWaveSample(scene, error))
                m_openScene = scene;
            else
                log::warning("Couldn't make the wave test scene: %s", error.c_str());
            for (const std::string& message : project.messages)
                log::info("Assets: %s", message.c_str());
            for (const std::string& warning : project.warnings)
                log::warning("Assets: %s", warning.c_str());
            m_assets->TakeWarnings();
        }

        // The field test scene (Deform D6), the same way.
        if (m_options.createFieldSample)
        {
            ProjectContent project(*m_project, *m_assets);
            std::string scene, error;
            if (project.CreateFieldSample(scene, error))
                m_openScene = scene;
            else
                log::warning("Couldn't make the field test scene: %s", error.c_str());
            for (const std::string& message : project.messages)
                log::info("Assets: %s", message.c_str());
            for (const std::string& warning : project.warnings)
                log::warning("Assets: %s", warning.c_str());
            m_assets->TakeWarnings();
        }

        // The physics test scene (physics PH1), the same way.
        if (m_options.createPhysicsSample)
        {
            ProjectContent project(*m_project, *m_assets);
            std::string scene, error;
            if (project.CreatePhysicsSample(scene, error))
                m_openScene = scene;
            else
                log::warning("Couldn't make the physics test scene: %s", error.c_str());
            for (const std::string& message : project.messages)
                log::info("Assets: %s", message.c_str());
            for (const std::string& warning : project.warnings)
                log::warning("Assets: %s", warning.c_str());
            m_assets->TakeWarnings();
        }

        // The bounce light test scene (performance P6), the same way.
        if (m_options.createBounceSample)
        {
            ProjectContent project(*m_project, *m_assets);
            std::string scene, error;
            if (project.CreateBounceSample(scene, error))
                m_openScene = scene;
            else
                log::warning("Couldn't make the bounce light test scene: %s", error.c_str());
            for (const std::string& message : project.messages)
                log::info("Assets: %s", message.c_str());
            for (const std::string& warning : project.warnings)
                log::warning("Assets: %s", warning.c_str());
            m_assets->TakeWarnings();
        }

        // The water test scene (water W1), the same way.
        if (m_options.createWaterSample)
        {
            ProjectContent project(*m_project, *m_assets);
            std::string scene, error;
            if (project.CreateWaterSample(scene, error))
                m_openScene = scene;
            else
                log::warning("Couldn't make the water test scene: %s", error.c_str());
            for (const std::string& message : project.messages)
                log::info("Assets: %s", message.c_str());
            for (const std::string& warning : project.warnings)
                log::warning("Assets: %s", warning.c_str());
            m_assets->TakeWarnings();
        }

        // The ocean test scene (water W3), the same way.
        if (m_options.createOceanSample)
        {
            ProjectContent project(*m_project, *m_assets);
            std::string scene, error;
            if (project.CreateOceanSample(scene, error))
                m_openScene = scene;
            else
                log::warning("Couldn't make the ocean test scene: %s", error.c_str());
            for (const std::string& message : project.messages)
                log::info("Assets: %s", message.c_str());
            for (const std::string& warning : project.warnings)
                log::warning("Assets: %s", warning.c_str());
            m_assets->TakeWarnings();
        }

        // The beach test scene (water realism R1), the same way.
        if (m_options.createBeachSample)
        {
            ProjectContent project(*m_project, *m_assets);
            std::string scene, error;
            if (project.CreateBeachSample(scene, error))
                m_openScene = scene;
            else
                log::warning("Couldn't make the beach test scene: %s", error.c_str());
            for (const std::string& message : project.messages)
                log::info("Assets: %s", message.c_str());
            for (const std::string& warning : project.warnings)
                log::warning("Assets: %s", warning.c_str());
            m_assets->TakeWarnings();
        }

        // The terrain test scene (terrain T1), the same way.
        if (m_options.createTerrainSample)
        {
            ProjectContent project(*m_project, *m_assets);
            std::string scene, error;
            if (project.CreateTerrainSample(scene, error))
                m_openScene = scene;
            else
                log::warning("Couldn't make the terrain test scene: %s", error.c_str());
            for (const std::string& message : project.messages)
                log::info("Assets: %s", message.c_str());
            for (const std::string& warning : project.warnings)
                log::warning("Assets: %s", warning.c_str());
            m_assets->TakeWarnings();
        }

        // The glass test scene (master shaders S5a), the same way.
        if (m_options.createGlassSample)
        {
            ProjectContent project(*m_project, *m_assets);
            std::string scene, error;
            if (project.CreateGlassSample(scene, error))
                m_openScene = scene;
            else
                log::warning("Couldn't make the glass test scene: %s", error.c_str());
            for (const std::string& message : project.messages)
                log::info("Assets: %s", message.c_str());
            for (const std::string& warning : project.warnings)
                log::warning("Assets: %s", warning.c_str());
            m_assets->TakeWarnings();
        }

        // The player: the game's first scene (File > Build Settings).
        if (m_openScene.empty() && m_options.player)
        {
            m_openScene = FirstGameScene(m_project->GameScenes(), ProjectScenes());
            if (m_openScene.empty())
                log::warning("The game has no scenes (File > Build Settings, in the editor): playing the scene the editor had open last.");
        }
        // Without --open: the scene open last time, else one the project has, else a new
        // Scenes/SampleScene.scene, as Unity does.
        if (m_openScene.empty())
        {
            std::string last;
            ReadTextFile(LastSceneFile(), last);
            while (!last.empty() && (last.back() == '\n' || last.back() == '\r'))
                last.pop_back();
            ProjectContent project(*m_project, *m_assets);
            m_openScene = project.StartupScene(last);
            for (const std::string& message : project.messages)
                log::info("Assets: %s", message.c_str());
            for (const std::string& warning : project.warnings)
                log::warning("Assets: %s", warning.c_str());
            m_assets->Refresh({ m_openScene });   // a scene made just now is listed at once
            m_assets->TakeWarnings();
        }
        return true;
    }

    std::filesystem::path Viewer::LastSceneFile() const
    {
        return m_project->Root() / "UserSettings" / "LastScene.txt";
    }

    void Viewer::RefreshAssetsNow(const std::vector<std::string>& paths)
    {
        if (!m_assets)
            return;
        // (A scene's assets being listed on a worker: the database stays as it is until it's done.)
        if (m_openListing.valid())
        {
            m_refreshAfterListing.insert(m_refreshAfterListing.end(), paths.begin(), paths.end());
            return;
        }
        PollAssets(paths);
        m_assetPollTimer = 0.f;
    }

    void Viewer::PollAssets(const std::vector<std::string>& trusted)
    {
        CpuScope timing(m_profiler.get(), "Asset watch");
        HandleAssetEvents(m_assets->Refresh(trusted));
    }

    void Viewer::HoldAssetWatch(bool hold)
    {
        m_assetWatchHolds = std::max(0, m_assetWatchHolds + (hold ? 1 : -1));
        if (!hold && m_assetWatchHolds == 0)
            RefreshAssetsNow({});
    }

    void Viewer::WatchAssets(float elapsedSeconds)
    {
        if (m_assetWatchHolds > 0)
            return;
        // The folder is listed on another thread twice a second, and only what changed is handled here
        // (2026-11-09: "Asset watch" 33 to 37 ms every half second on the laptop, a stutter
        // while working, all of it listing the folder). A listing that a poll here overtook (the
        // editor's own writes are polled at once: RefreshAssetsNow) is dropped; the next picks it up.
        if (m_assetScan.valid())
        {
            if (m_assetScan.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                return;
            AssetDatabase::Listing listing = m_assetScan.get();
            CpuScope timing(m_profiler.get(), "Asset watch");
            if (std::optional<std::vector<AssetEvent>> events = m_assets->Refresh(std::move(listing)))
            {
                // Art copied in from outside the editor (Windows' own Explorer): for the Import
                // Assistant's notice (the editor's own copies are polled at once, RefreshAssetsNow).
                for (const AssetEvent& event : *events)
                {
                    const AssetType type = AssetTypeFromPath(event.path);
                    if (event.kind == AssetEvent::Kind::Added && (type == AssetType::Mesh || type == AssetType::Texture || type == AssetType::Sound))
                        m_addedArt.push_back(event.path);
                }
                HandleAssetEvents(*events);
            }
            return;
        }
        m_assetPollTimer += elapsedSeconds;
        if (m_assetPollTimer < 0.5f)
            return;
        m_assetPollTimer = 0.f;
        m_assetScan = std::async(std::launch::async, m_assets->ScanForRefresh());
    }

    void Viewer::HandleAssetEvents(const std::vector<AssetEvent>& events)
    {
        if (!events.empty())
            m_creditsText.clear();   // (worked out again when next shown)
        bool listChanged = false;
        for (const AssetEvent& event : events)
        {
            const AssetRecord* record = m_assets->Find(event.guid);
            const AssetType type = record ? record->type : AssetTypeFromPath(event.path);
            // Code: built again (WatchCode). One saved changes nothing else, so nothing else is looked at again.
            if (type == AssetType::Code || AssetTypeFromPath(event.oldPath) == AssetType::Code)
            {
                if (event.kind == AssetEvent::Kind::SidecarChanged)
                    continue;
                m_codeDirty = true;
                m_codeChangedAt = m_codeClock;
                if (event.kind == AssetEvent::Kind::Changed)
                    continue;
            }
            listChanged = true;
            // The Inspector's own writes were applied when made (see WriteMaterial): nothing to log or redo.
            const bool own = (event.kind == AssetEvent::Kind::Changed || event.kind == AssetEvent::Kind::SidecarChanged)
                && m_ownWrites.erase(event.path) != 0;
            if (own)
                ;   // the Inspector's own edit: the undo history says what changed
            else if (event.kind == AssetEvent::Kind::Renamed)
                log::info("Assets: renamed %s -> %s (%s, GUID %s kept)", event.oldPath.c_str(), event.path.c_str(), AssetTypeName(type),
                    event.guid.ToString().c_str());
            else
                log::info("Assets: %s %s (%s, GUID %s)", AssetEventName(event.kind), event.path.c_str(), AssetTypeName(type),
                    event.guid.ToString().c_str());
            // Meshes, materials, textures, prefabs and the open scene all feed the view; a hand edit
            // to a mesh's sidecar can change its material assignments. Notes, .bin buffers and
            // other scenes don't. Prefab and asset edits update the open scene in place; a deleted
            // prefab, or an edit to the scene file itself, reloads the scene.
            // (Moving, renaming, or deleting what nothing drawn uses, redoes nothing: project/AssetRefresh.h.)
            // (A drawn asset moved stays drawn, under its new path.)
            if (event.kind == AssetEvent::Kind::Renamed && m_contentSources.erase(event.oldPath))
                m_contentSources.insert(event.path);
            const bool unread = type == AssetType::Prefab && m_document && !m_document->Prefab(event.guid);
            const AssetRefreshNeed need = RefreshForAssetEvent(event, type, m_contentSources.count(event.path) != 0, m_stageDocument != nullptr, unread);
            Refresh needed = Refresh(int(need.refresh));
            if (type == AssetType::Scene && !m_openScene.empty())
            {
                if (event.kind == AssetEvent::Kind::Renamed && event.oldPath == m_openScene)
                    m_openScene = event.path;   // follow the open scene when it's renamed or moved
                else if (event.path == m_openScene && event.kind != AssetEvent::Kind::SidecarChanged)
                    needed = SceneFileChanged() ? Refresh::Everything : Refresh::None;
            }
            if (!own && needed != Refresh::None)
            {
                m_refresh = std::max(m_refresh, needed);
                m_quietUpdate = false;
            }
            if (need.texturesStale)
                m_texturesDirty = true;
            // A Theme changed by hand (the Inspector's own writes did this as they were made): linked
            // fields follow.
            if (type == AssetType::Theme && !own)
            {
                ForgetTheme(event.guid);
                ReapplyThemes();
            }
            // A shader saved, added, renamed or removed: the passes are compiled again.
            if (type == AssetType::Shader || AssetTypeFromPath(event.oldPath) == AssetType::Shader)
                m_shadersDirty = true;
        }
        for (const std::string& warning : m_assets->TakeWarnings())
            log::warning("Assets: %s", warning.c_str());
        if (listChanged)
        {
            ++m_assetsVersion;
            UpdateWindowTitle();
        }
    }

    bool Viewer::SceneFileChanged()
    {
        // Our own save, or a touch that changed nothing, isn't worth a reload.
        std::string text;
        if (m_project && ReadTextFile(m_project->AssetsFolder() / FromUtf8(m_openScene), text)
            && ProjectContent::SceneTextHash(text) == m_sceneFileHash)
            return false;
        if (m_unsaved)
        {
            log::warning("Scene: %s changed on disk, but you have unsaved changes here, so it wasn't reloaded. Save (" RAY_CTRL "+S) to "
                "overwrite the file with yours, or right-click it in the Explorer > Reopen Scene > Don't Save to take the file's version.",
                m_openScene.c_str());
            return false;
        }
        return true;
    }

    bool Viewer::SaveScene(std::string& error)
    {
        if (!m_project || !m_sceneLoaded || !m_document)
        {
            error = "no scene is open";
            return false;
        }
        // Never the game's state: what it spawned (its singletons) and changed would be saved into the
        // scene for good. Every way to save stops the game first; this is the last guard.
        if (Playing())
        {
            error = "the game is playing (Stop first: what it changed would be saved into the scene)";
            return false;
        }
        Stopwatch timer;
        ProjectContent project(*m_project, *m_assets);
        std::string written;
        if (!project.SaveScene(m_openScene, *m_document, written, error))
            return false;
        m_sceneFileHash = ProjectContent::SceneTextHash(written);
        // The terrains' sculpting, beside the scene (decision 0007): written for the data the
        // scene's Terrains name; files no Terrain names any more are removed.
        {
            std::vector<std::string> names;
            m_world.World().each([&](flecs::entity entity, const Terrain& terrain) {
                if (!terrain.data.empty() && !entity.has<Stage>())
                    names.push_back(terrain.data);
            });
            // And any data file the scene's text names (a Terrain whose prefab is missing keeps
            // its override in the file but has no component to ask): never removed while named.
            const std::filesystem::path folder = project.TerrainDataFolderOf(m_openScene);
            std::error_code ec;
            if (std::filesystem::is_directory(folder, ec))
                for (const auto& item : std::filesystem::directory_iterator(folder, ec))
                    if (item.path().extension() == ".bin")
                        if (const std::string stem = item.path().stem().string(); written.find("\"" + stem + "\"") != std::string::npos)
                            names.push_back(stem);
            std::string terrainError;
            if (!Terrains().Save(folder, names, terrainError))
            {
                error = "the scene was saved, but its terrains' sculpting wasn't: " + terrainError;
                return false;
            }
        }
        m_unsaved = false;
        UpdateWindowTitle();
        log::info("Saved %s (%zu instances) in %.0f ms", m_openScene.c_str(), m_document->InstanceCount(), timer.Milliseconds());
        return true;
    }

    void Viewer::SetUnsavedChanges(bool unsaved)
    {
        if (unsaved == m_unsaved)
            return;
        m_unsaved = unsaved;
        UpdateWindowTitle();
    }

    bool Viewer::LoadScene(std::shared_ptr<vfs::IFileSystem>, const std::filesystem::path&)
    {
        return false;   // unused: content is imported by BuildContent, not Donut's loader
    }

    bool Viewer::CollectContent(Content& content)
    {
        // No project open: nothing to show (the editor offers to open or make one).
        if (!m_project)
            return true;

        ProjectContent project(*m_project, *m_assets);
        project.SetScenePath(m_openScene);   // (terrains' data files lie beside it: terrain T2)
        // (The Ocean's rings at View > Debug > Ocean Detail's; also UpdateSceneInPlace: both make it.)
        project.oceanDetail = m_oceanDetail;
        m_oceanDetailBuilt = m_oceanDetail;
        bool collected = false;
        Stopwatch timer;
        if (!m_openScene.empty())
        {
            std::string error;
            collected = project.CollectScene(m_openScene, m_world, *m_document, m_variants, content, error,
                m_editsToKeep ? &*m_editsToKeep : nullptr);
            if (!m_editsToKeep)
                m_sceneFileHash = project.sceneFileHash;
            if (!collected)
            {
                log::warning("Scene: %s. Nothing is shown; fix the file and it reopens (or open another scene).", error.c_str());
                m_world.Clear();
                m_document = std::make_unique<SceneDocument>(m_world);
                content = Content();
            }
        }
        m_sceneLoaded = collected;
        if (collected)
        {
            log::debug("Scene: loaded in %.0f ms", timer.Milliseconds());
            // Remembered (personally, in the git-ignored UserSettings/) for the next start; not a
            // scene the game loaded while playing (Stop goes back to the one Play was pressed in).
            if (!m_playOrigin && !m_options.player)
            {
                std::error_code ec;
                std::filesystem::create_directories(LastSceneFile().parent_path(), ec);
                WriteTextFile(LastSceneFile(), m_openScene + "\n");
            }
        }
        else if (content.bounds.isempty())
            content.bounds = box3(float3(-5.f, 0.f, -5.f), float3(5.f, 2.f, 5.f));   // somewhere to look
        for (const std::string& message : project.messages)
            log::info("Assets: %s", message.c_str());
        for (const std::string& warning : project.warnings)
            log::warning("Assets: %s", warning.c_str());
        return true;
    }

    bool Viewer::BuildContent()
    {
        // Start from scratch: fresh entities, then everything uploaded again. A game playing stops
        // first (its document is about to go; the editor sees the new scene and stops play too),
        // unless this is the game loading another scene (ray::Scene::Load): then only the scene it
        // was in goes, put back as it was, and the game goes on in the new one.
        const bool playLoad = m_playSceneLoad && Playing();
        m_playSceneLoad = false;
        if (playLoad)
            m_gameRuntime->LeaveScene();
        else
            EndPlay();   // (in another scene: sets the scene Play was pressed in to open again)
        GetDevice()->waitForIdle();
        if (playLoad)
        {
            HoldFrame();   // (shown until the new scene settles: no noisy or half-placed frames)
            StartSettling();
        }
        m_resetPostExposure = true;   // (Automatic exposure measures the new scene afresh)
        Stopwatch total;
        ++m_sceneGeneration;   // the editor starts a new undo history
        // The scene Play was pressed in, left for the first time: what Stop needs to open it again
        // as it was, unsaved changes and terrain sculpting included (put back as they were by
        // LeaveScene just now).
        if (playLoad && m_playOrigin && !m_playOrigin->captured && m_document)
        {
            m_playOrigin->captured = true;
            m_playOrigin->unsaved = m_unsaved;
            m_playOrigin->fileHash = m_sceneFileHash;
            if (m_unsaved)
                m_playOrigin->edits = m_document->SaveScene();
            m_playOrigin->terrains = std::make_unique<TerrainEditStore>(std::move(Terrains()));
            Terrains() = TerrainEditStore();
        }
        // Unsaved changes survive a reload of the same scene (a deleted prefab reloads from
        // scratch); opening another scene drops them (the editor asked first).
        m_editsToKeep.reset();
        if (m_sceneLoaded && m_unsaved && !m_switchingScene && m_document)
            m_editsToKeep = m_document->SaveScene();
        m_reloadedWithEdits = m_editsToKeep.has_value();
        // Terrains' sculpting goes with the scene's other edits: kept on a reload that keeps them,
        // else read from the data files again (terrain T2). Their tiles are made again with them.
        if (!m_reloadedWithEdits)
        {
            Terrains().Clear();   // (names are only unique within a scene's folder; files may have changed)
            ProjectContent::ClearTerrainTiles();
        }
        m_unsaved = m_reloadedWithEdits;
        // Back from the game's other scenes (Stop): the scene Play was pressed in, as it was.
        if (m_returningToOrigin && m_playOrigin)
        {
            m_returningToOrigin = false;
            if (m_playOrigin->captured)
            {
                m_editsToKeep = std::move(m_playOrigin->edits);
                m_reloadedWithEdits = m_editsToKeep.has_value();
                m_unsaved = m_playOrigin->unsaved;
                if (m_editsToKeep)
                    m_sceneFileHash = m_playOrigin->fileHash;   // (read from the file otherwise)
                if (m_playOrigin->terrains)
                    Terrains() = std::move(*m_playOrigin->terrains);
            }
            m_playOrigin.reset();
            m_playReturnGeneration = m_sceneGeneration;
        }
        // Another scene: the textures the last one loaded are let go (the texture cache holds them
        // otherwise for good; 2026-11-04: "the texture memory doesnt seem to be released ...
        // when changing scenes"). Those the new one shares are read again (from their compressed copies).
        if (m_switchingScene)
        {
            m_texturesDirty = true;
            // The frame's command list keeps the memory its builds and uploads have needed (NVRHI's
            // scratch and upload pools only grow): a fresh one, so a big scene's doesn't stay with the
            // next (2026-11-05: "Not counted" 930 MB in a big scene, still 994 MB back in an
            // empty one, against 282 MB from a fresh start).
            m_freshCommandList = true;
        }
        m_switchingScene = false;
        // Prefab edit mode's stage goes with the world (the editor sees the new generation and
        // leaves prefab mode).
        if (m_stageDocument)
        {
            m_stageDocument.reset();
            m_world.SetStageMode(false);
            if (m_cameraBeforeStage)
                m_camera = *m_cameraBeforeStage;
            m_cameraBeforeStage.reset();
        }
        m_world.Clear();
        m_placements.clear();
        m_document = std::make_unique<SceneDocument>(m_world);
        m_variants = RenderVariants();

        Content content;
        Stopwatch reading;
        if (!CollectContent(content))
            return false;
        m_stats.sceneLoadParts = {};
        m_stats.sceneLoadParts.readMs = reading.Milliseconds();
        m_editsToKeep.reset();
        m_contentBounds = content.bounds;
        UploadContent(content);
        m_refresh = Refresh::None;
        m_quietUpdate = false;
        m_appliedLookVersion = m_document->LookVersion();
        m_stats.sceneLoadMs = total.Milliseconds();
        const EngineStats::LoadParts& parts = m_stats.sceneLoadParts;
        log::info("Scene: %u entities in %u storage tables, ready in %.0f ms (reading the scene and its meshes %.0f ms; meshes and "
                  "textures to the graphics card %.0f ms, %.0f ms of it opacity micromaps; ray-tracing structures %.0f ms; the rest %.0f ms)",
            m_world.EntityCount(), m_world.TableCount(), m_stats.sceneLoadMs, parts.readMs, parts.uploadMs, parts.micromapMs, parts.blasMs,
            std::max(0.0, m_stats.sceneLoadMs - parts.readMs - parts.uploadMs - parts.blasMs));
        UpdateWindowTitle();
        // The game's load: it goes on in the new scene (its systems, physics, its camera).
        if (playLoad && m_gameRuntime->BetweenScenes())
        {
            m_gameRuntime->EnterScene(*m_document, m_world);
            FollowGameCamera();
        }
        return true;
    }

    void Viewer::UpdateSceneInPlace(bool prefabsChanged)
    {
        GetDevice()->waitForIdle();
        Stopwatch total;
        ProjectContent project(*m_project, *m_assets);
        Stopwatch timer;
        if (prefabsChanged)
        {
            project.ReloadPrefabs(*m_document);
            if (m_stageDocument)
                project.ReloadPrefabs(*m_stageDocument);
        }
        m_world.UpdateTransforms();
        const double prefabMs = timer.Milliseconds();

        timer.Restart();
        Content content;
        project.SetScenePath(m_openScene);
        project.SetDocument(m_document.get());   // (the prefabs a terrain's grass names: every document has them all)
        project.oceanDetail = m_oceanDetail;
        m_oceanDetailBuilt = m_oceanDetail;   // (what the shaders meet its rings by)
        project.CollectRenderMeshes(m_world, m_variants, content);
        if (m_stageDocument)
        {
            // Prefab edit mode: a floor and a light panel fitted around the prefab (from its meshes'
            // own bounds, before anything is uploaded).
            box3 bounds = box3::empty();
            m_world.ForEachStaged([&](flecs::entity entity, const WorldTransform& world) {
                const uint32_t variant = m_variants.VariantOf(entity);
                if (variant >= content.variantItems.size() || content.variantItems[variant] < 0 || !SceneWorld::ActiveInHierarchy(entity))
                    return;
                bounds = bounds | (content.items[size_t(content.variantItems[variant])].mesh.bounds * world.value);
            });
            if (bounds.isempty())
                bounds = box3(float3(-0.5f, 0.f, -0.5f), float3(0.5f, 1.f, 0.5f));   // an empty prefab: somewhere to look
            m_stageBounds = bounds;
            PreviewStage stage;
            BuildStageAround(bounds, stage);
            content.placements.push_back({ "Stage floor", uint32_t(content.items.size()), float3(0.f) });
            content.items.push_back({ std::move(stage.floor), {} });
            content.placements.push_back({ "Stage light", uint32_t(content.items.size()), float3(0.f) });
            content.items.push_back({ std::move(stage.light), {} });
        }
        const double collectMs = timer.Milliseconds();
        for (const std::string& message : project.messages)
            log::info("Assets: %s", message.c_str());
        for (const std::string& warning : project.warnings)
            log::warning("Assets: %s", warning.c_str());

        // The stage (floor, light) is rebuilt to fit; the instances stay.
        for (flecs::entity_t id : m_placements)
            flecs::entity(m_world.World(), id).destruct();
        m_placements.clear();
        timer.Restart();
        UploadContent(content);
        const double uploadMs = timer.Milliseconds();
        m_refresh = Refresh::None;
        m_appliedLookVersion = m_document->LookVersion();
        if (m_stageDocument)
            m_appliedStageLookVersion = m_stageDocument->LookVersion();
        if (m_frameStage && m_stageDocument)
        {
            m_camera.Frame(m_stageBounds);
            m_frameStage = false;
        }

        m_stats.lastUpdateMs = total.Milliseconds();
        m_stats.lastUpdateWhat = prefabsChanged ? "prefab edit" : "asset or override edit";
        if (std::exchange(m_countPlainTextures, false))
            CountPlainTextures();
        if (std::exchange(m_swapRefreshTimed, false) && m_stats.lastUpdateMs >= 200.0)
            log::info("Shaders: the scene updated for them in %.0f ms (meshes and materials %.0f ms, upload %.0f ms)", m_stats.lastUpdateMs,
                collectMs, uploadMs);
        const bool quiet = std::exchange(m_quietUpdate, false);
        if (m_stats.lastUpdateMs >= 500.0)   // (slow enough to notice: the first placement of a big prefab, say)
            log::info("Scene: %s applied in %.0f ms (prefabs %.0f ms; meshes and materials %.0f ms; to the graphics card %.0f ms, of it "
                      "ray-tracing structures %.0f ms and opacity micromaps %.0f ms)", m_stats.lastUpdateWhat.c_str(), m_stats.lastUpdateMs,
                prefabMs, collectMs, uploadMs, m_stats.sceneLoadParts.blasMs, m_stats.sceneLoadParts.micromapMs);
        else if (!quiet)
            log::debug("Scene: %s applied in place to %zu instances in %.0f ms (prefabs %.0f ms, meshes and materials %.0f ms, upload %.0f ms)",
            m_stats.lastUpdateWhat.c_str(), m_document->InstanceCount(), m_stats.lastUpdateMs, prefabMs, collectMs, uploadMs);
        UpdateWindowTitle();
    }

    void Viewer::UpdateDecals()
    {
        if (!m_surfaces.buffer || m_surfaces.decalsAt == 0)
        {
            m_decalsAt = 0;
            m_decalStats = {};
            return;
        }
        const std::vector<DecalSeen> seen = SceneDecals(m_world);
        // (Made again only when a decal moved, changed, came or went; a new upload starts over: its
        // blocks' numbers are its own.)
        const uint64_t stamp = DecalsStamp(seen) | 1ull;
        if (stamp == m_decalsStamp)
            return;
        m_decalsStamp = stamp;

        std::unordered_map<std::string, uint32_t> blockOf;   // a placed material's asset path -> its block's number
        for (const PlacedMaterial& placed : m_surfaces.materials)
            if (!placed.asset.empty())
                blockOf.emplace(placed.asset, placed.number);
        std::vector<DecalInput> inputs;
        m_decalStats = {};
        for (const DecalSeen& decal : seen)
        {
            const AssetRecord* record = m_assets ? m_assets->Find(decal.material) : nullptr;
            const auto block = record ? blockOf.find(record->path) : blockOf.end();
            if (block == blockOf.end())
            {
                // Its material has no block (the first decal with it, since the scene was last made): the
                // scene's content is made again for it, asked once a material (ProjectContent's
                // CollectDecalMaterials gives it one; an unreadable material never gets one).
                ++m_decalStats.notDrawn;
                if (record && m_decalMaterialsAsked.insert(decal.material).second)
                    m_refresh = std::max(m_refresh, Refresh::RenderMeshes);
                continue;
            }
            inputs.push_back({ decal.boxToWorld, block->second, decal.opacity, decal.angleFade, decal.priority });
        }
        if (inputs.empty())
        {
            m_decalsAt = 0;
            return;
        }
        const DecalGridData grid = BuildDecalGrid(inputs);
        const std::vector<uint32_t> words = PackDecalGrid(grid);
        if (words.size() * sizeof(uint32_t) > kDecalRoomBytes)
        {
            log::warning("Decals: %zu decals are more than fit (about %zu do): none are drawn. Fewer, or tell us: the room is a "
                         "fixed size for now.", inputs.size(), inputs.size() * size_t(kDecalRoomBytes) / (words.size() * sizeof(uint32_t)));
            m_decalStats.notDrawn += uint32_t(inputs.size());
            m_decalsAt = 0;
            return;
        }
        m_commandList->writeBuffer(m_surfaces.buffer, words.data(), words.size() * sizeof(uint32_t), m_surfaces.decalsAt);
        m_decalsAt = m_surfaces.decalsAt;
        m_decalStats.drawn = uint32_t(inputs.size());
        m_decalStats.mostInCell = grid.mostInCell;
        if (grid.mostInCell > uint32_t(DECAL_MAX_AT_POINT))
            log::warning("Decals: %u decals touch one 2 m cell; at most %d are drawn at a point (the first in the scene's order).",
                grid.mostInCell, DECAL_MAX_AT_POINT);
        if (grid.largeLeftOut > 0)
        {
            log::warning("Decals: %u very large decals (each over more than %d cells of 2 m) are more than the %d that are drawn.",
                grid.largeLeftOut + uint32_t(DECAL_MAX_LARGE), DECAL_MAX_CELLS, DECAL_MAX_LARGE);
            m_decalStats.notDrawn += grid.largeLeftOut;
        }
    }

    void Viewer::UploadContent(const Content& content)
    {
        // (Decals: the new upload's blocks have their own numbers, and its buffer is empty of them.)
        m_decalsStamp = 0;
        m_decalsAt = 0;
        m_decalMaterialsAsked.clear();
        // Animation A2: the skinned meshes' skeletons, for the Animator (matched to clips again: they
        // may have been imported again).
        m_skeletons = content.skeletons;
        m_shapes = content.shapes;
        m_humanoids = content.humanoids;
        m_skinnedMeshes = content.skinnedMeshes;
        m_stillSkinned = false;
        for (const RenderVariant& variant : m_variants.List())
            m_stillSkinned = m_stillSkinned || (!variant.animated && content.skinnedMeshes.count(variant.mesh));
        m_animation.ForgetMatches();
        // What's drawn, by asset: a mesh, material or texture deleted or changed that isn't, changes
        // nothing on screen (PollAssets).
        m_contentSources = content.sources;
        for (const ContentItem& item : content.items)
            for (const ResolvedMaterial& material : item.materials)
            {
                if (!material.material.empty())
                    m_contentSources.insert(material.material);
                for (const auto& [property, path] : material.textures)
                    m_contentSources.insert(path);
            }
        m_skyMaterial.dirty = true;   // (its textures may be loaded again)
        m_cloudMaterial.dirty = true;
        if (!m_micromapCache)
            m_micromapCache = std::make_unique<MicromapCache>([fs = m_rootFs](const std::string& path) {
                std::vector<uint8_t> bytes;
                if (const std::shared_ptr<vfs::IBlob> blob = fs->readFile(std::filesystem::path("/project") / FromUtf8(path)))
                    if (blob->data() && blob->size())
                        bytes.assign(static_cast<const uint8_t*>(blob->data()), static_cast<const uint8_t*>(blob->data()) + blob->size());
                return bytes;
            }, MicromapSettings{}, [this](const std::string& path) -> uint64_t {
                // (By the asset's content hash: a built game's pack has no pictures to read, only their
                // compressed copies, but has the bakes.)
                const AssetRecord* record = m_assets ? m_assets->FindByPath(path) : nullptr;
                return record ? record->contentHash : 0;
            });
        if (m_texturesDirty)
        {
            m_micromapCache->Forget();
            m_skyMaterial.texturesReloaded = true;
            m_particleLooks.clear();   // (their flipbooks' bindless indices: made again, with the textures)
            m_TextureCache->Reset();   // forget cached textures so changed files are read again
            m_texturesDirty = false;
            m_texturesSwap = false;
            m_texturesFinished.clear();
        }
        else if (m_texturesSwap)
        {
            // Compressed copies made: their plain pictures forgotten (each as colour and as data), so the
            // copies are read in their place; every other texture stays loaded.
            m_micromapCache->Forget();
            m_skyMaterial.texturesReloaded = true;
            m_particleLooks.clear();
            const std::filesystem::path assets = m_project ? m_project->AssetsFolder() : std::filesystem::path();
            std::error_code ec;
            for (const std::filesystem::path& source : m_texturesFinished)
            {
                const std::filesystem::path plain = std::filesystem::path("/project") / std::filesystem::relative(source, assets, ec);
                // (A miss leaves an empty entry, which the next load treats as not loaded and fills.)
                for (const bool srgb : { true, false })
                    if (const auto loaded = m_TextureCache->GetLoadedTexture(plain, engine::TextureLoadOptions{ engine::SRGBModeFromBool(srgb) }))
                        m_TextureCache->UnloadTexture(loaded);
            }
            m_texturesFinished.clear();
            m_texturesSwap = false;
        }

        // A fresh Donut scene for the buffers, and fresh BLASes.
        m_scene = std::make_shared<engine::Scene>(GetDevice(), *m_shaderFactory, m_rootFs, m_TextureCache, m_descriptorTable, nullptr);
        std::vector<UploadItem> items;
        for (const ContentItem& item : content.items)
            items.push_back({ &item.mesh, item.materials });
        for (const ContentPlacement& placement : content.placements)   // (terrain T2: tiles are sculpted in place)
            if (placement.terrainTile >= 0 && placement.item < items.size())
                items[placement.item].editable = true;
        // How many instances draw each item (Deform D5: a Per Instance material makes a copy each).
        {
            const std::vector<uint32_t> drawn = m_variants.CountDrawn(m_world);
            for (size_t v = 0; v < content.variantItems.size() && v < drawn.size(); ++v)
                if (content.variantItems[v] >= 0 && size_t(content.variantItems[v]) < items.size())
                    items[size_t(content.variantItems[v])].instances += drawn[v];
            for (const ContentPlacement& placement : content.placements)
                if (placement.item < items.size())
                    ++items[placement.item].instances;
        }
        std::vector<const engine::MeshInfo*> uploaded;
        std::vector<std::string> warnings;
        // P4: Cutout parts' opacity micromaps, where the GPU has them (and they aren't turned off to compare).
        m_micromapClipPending = false;   // (baked now with every material's Alpha Clip as it is)
        const bool micromaps = !m_micromapsOff && GetDevice()->queryFeatureSupport(nvrhi::Feature::RayTracingOpacityMicromap);
        if (micromaps)
        {
            m_micromapCache->SetFolder(m_project ? m_project->CacheFolder() / "Micromaps" : std::filesystem::path());
            m_micromapCache->BeginUpload();
        }
        m_stats.sceneLoadParts.micromapMs = 0.0;
        Stopwatch uploading;
        UploadMeshes(GetDevice(), *m_scene, *m_TextureCache, *m_CommonPasses, "/project", m_surfaceShaders, items, uploaded,
            m_surfaces, warnings, m_descriptorTable.get(), micromaps ? m_micromapCache.get() : nullptr,
            [this](const std::string& path, TextureUse use) { return TextureFile(path, use); },
            [this](const ShaderHeader& header, const MaterialValues& values) { return PackedTextures(header, values); });
        m_stats.sceneLoadParts.uploadMs = uploading.Milliseconds();
        if ((m_surfaces.skin && !m_shadersPasses.skin) || (m_surfaces.hair && !m_shadersPasses.hair))
            WantPasses();   // (the first skin or hair: its pass compiled with the project's shaders too)
        // (Said here, where it can still be read: what the frames after it would do is crash.)
        if (const uint32_t used = m_descriptorTable->GetUsage().allocated;
            BindlessTableOverflows(GetDevice()->getGraphicsAPI() == nvrhi::GraphicsAPI::VULKAN, used))
            log::error("Scene: its meshes and textures need %u places in the graphics card's table, more than the %u there are; "
                       "what doesn't fit draws wrong or stops the graphics card.", used, kBindlessCapacity);
        if (micromaps)
        {
            m_micromapCache->EndUpload();
            const MicromapCache::Stats& made = m_micromapCache->LastUpload();
            m_stats.sceneLoadParts.micromapMs = made.milliseconds;
            if (made.baked > 0 || made.loaded > 0)
                log::debug("Opacity micromaps: %zu mesh parts, %zu triangles (%.0f%% wholly solid, %.0f%% wholly holes; %.0f%% of "
                    "the rest unsure, asked of the material), %.1f MB; %zu baked, %zu read from the project's Cache, in %.0f ms "
                    "(%.0f ms of it reading textures)",
                    made.parts, made.triangles, 100.0 * double(made.opaqueTriangles) / double(std::max<size_t>(made.triangles, 1)),
                    100.0 * double(made.transparentTriangles) / double(std::max<size_t>(made.triangles, 1)),
                    100.0 * double(made.unknownMicroTriangles) / double(std::max<size_t>(made.microTriangles, 1)),
                    double(made.bytes) / (1024.0 * 1024.0), made.baked, made.loaded, made.milliseconds, made.imageMilliseconds);
        }
        const bool compiling = m_shaderBuild.Running() || m_shadersDirty;
        for (const std::string& warning : warnings)
            if (!compiling || warning.find("uses a shader this engine doesn't have") == std::string::npos)   // (not yet: compiling)
                log::warning("Assets: %s", warning.c_str());
        std::unordered_set<const engine::MeshInfo*> deforming;   // (Deform D2: refittable BLASes)
        for (const DeformUpload& deform : m_surfaces.deforms)
            deforming.insert(deform.mesh.get());
        std::unordered_set<const engine::MeshInfo*> rebuildable;   // (terrain T2: sculpted tiles)
        for (const EditableUpload& editable : m_surfaces.editables)
            rebuildable.insert(editable.mesh.get());
        Stopwatch building;
        m_meshes.Build(GetDevice(), *m_scene->GetSceneGraph(), deforming, rebuildable, &m_surfaces.micromaps);
        m_stats.sceneLoadParts.blasMs = building.Milliseconds();
        m_meshPartSlots.clear();
        for (size_t i = 0; i < content.items.size() && i < uploaded.size(); ++i)
        {
            const MeshData& mesh = content.items[i].mesh;
            std::vector<std::string>& slots = m_meshPartSlots[m_meshes.IndexOf(uploaded[i])];
            for (const MeshPart& part : mesh.parts)
                slots.push_back(part.slot < mesh.slots.size() ? mesh.slots[part.slot].name : std::string());
        }

        // Scene: each prefab (and each instance with its own look) gets its render mesh.
        std::vector<uint32_t> variantMeshes;
        for (int32_t item : content.variantItems)
            variantMeshes.push_back(item >= 0 ? m_meshes.IndexOf(uploaded[size_t(item)]) : UINT32_MAX);
        m_variants.Apply(m_world, variantMeshes);

        // Preview row, floor and light: plain entities.
        m_oceanTiles.clear();
        m_tileOwners.clear();
        m_madeOwners.clear();
        m_terrainsOnGpu.clear();
        std::unordered_map<size_t, size_t> editableOfItem;
        for (size_t e = 0; e < m_surfaces.editables.size(); ++e)
            editableOfItem[m_surfaces.editables[e].item] = e;
        for (const auto& [owner, source] : content.terrains)
        {
            TerrainOnGpu& gpu = m_terrainsOnGpu[flecs::entity_t(owner)];
            gpu.stepsKey = source.stepsKey;
            gpu.data = source.data;
        }
        m_oceanCentre = OceanCentre(DetailPosition());
        for (const ContentPlacement& placement : content.placements)
        {
            Transform transform;
            transform.position = placement.position;
            transform.rotation = rotationQuat(float3(0.f, 1.f, 0.f), radians(placement.yaw));
            if (placement.followsCamera)   // (an Ocean's tile: around the camera, FollowOcean)
                transform.position += float3(m_oceanCentre.x, 0.f, m_oceanCentre.y);
            flecs::entity entity = m_world.CreateEntity(placement.name, transform);
            entity.add<EngineMade>();   // (not the scene's: a project's code doesn't see it)
            if (placement.followsCamera)
                m_oceanTiles.push_back({ entity.id(), placement.position });
            if (placement.owner)
            {
                if (flecs::entity(m_world.World(), flecs::entity_t(placement.owner)).has<Water>())
                    entity.add<WaterTile>();
                m_tileOwners[entity.id()] = placement.owner;
                // (A Water or Terrain switched off: made all the same, hidden. Where it stood, so a move
                // up or down moves its tiles: SyncMadeOwners.)
                auto made = m_madeOwners.find(flecs::entity_t(placement.owner));
                if (made == m_madeOwners.end())
                    made = m_madeOwners.emplace(flecs::entity_t(placement.owner), MadeOwnerNow(flecs::entity(m_world.World(), flecs::entity_t(placement.owner)))).first;
                if (!made->second.drawn)
                    entity.add<Inactive>();
            }
            if (m_stageDocument)
                entity.add<Stage>();   // prefab edit mode's floor and light
            const uint32_t mesh = m_meshes.IndexOf(uploaded[placement.item]);
            if (mesh != UINT32_MAX)
                m_world.SetMesh(entity, mesh);
            if (placement.terrainTile >= 0 && mesh != UINT32_MAX)
                if (const auto editable = editableOfItem.find(placement.item); editable != editableOfItem.end())
                    if (const auto gpu = m_terrainsOnGpu.find(flecs::entity_t(placement.owner)); gpu != m_terrainsOnGpu.end())
                        gpu->second.tiles.push_back({ placement.terrainTile, mesh, editable->second });
            m_placements.push_back(entity.id());
        }
        // T7: each Terrain's grass: the meshes its types place (its clumps come with the next frames).
        // P4: each Particle Emitter's Prefab's mesh, for its solid particles.
        m_particleMeshes.clear();
        for (const auto& [owner, item] : content.particleMeshes)
            if (item < uploaded.size())
                if (const uint32_t mesh = m_meshes.IndexOf(uploaded[item]); mesh != UINT32_MAX)
                    m_particleMeshes[owner] = mesh;
        m_grass.clear();
        m_trees.clear();
        m_grassWarnings.clear();
        auto scatter = [&](const std::map<uint64_t, std::vector<Content::GrassMeshes>>& from,
                           std::unordered_map<flecs::entity_t, GrassOnGpu>& to, bool trees) {
            for (const auto& [owner, types] : from)
            {
                GrassOnGpu& grass = to[flecs::entity_t(owner)];
                grass.trees = trees;
                grass.parts.resize(types.size());
                grass.pool.resize(types.size());
                for (size_t k = 0; k < types.size(); ++k)
                    for (const Content::GrassPart& part : types[k].parts)
                        if (part.item < uploaded.size())
                            if (const uint32_t mesh = m_meshes.IndexOf(uploaded[part.item]); mesh != UINT32_MAX)
                                grass.parts[k].push_back({ mesh, part.local });
            }
        };
        scatter(content.grass, m_grass, false);
        scatter(content.trees, m_trees, true);   // (T6b)
        m_world.UpdateTransforms();
        // T4: each Terrain's layer weights, from its rules, in its material's weight slots.
        if (!m_terrainsOnGpu.empty() && m_project && m_assets)
        {
            ProjectContent project(*m_project, *m_assets);
            project.SetScenePath(m_openScene);
            m_terrainRuleWarnings.clear();
            nvrhi::CommandListHandle commandList = GetDevice()->createCommandList();
            commandList->open();
            for (auto& [owner, gpu] : m_terrainsOnGpu)
            {
                RebuildTerrainRules(commandList, owner, gpu, project);
                if (const TerrainTileSet* set = ProjectContent::FindTerrainTiles(gpu.stepsKey, gpu.data))
                    UpdateTerrainWeights(commandList, gpu, *set);
            }
            commandList->close();
            GetDevice()->executeCommandList(commandList);
        }
        m_appliedWaterSignature = MadeContentSignature();
        m_waterLooks.clear();   // (the looks as uploaded)
        m_world.World().each([&](flecs::entity entity, const Water& water) { m_waterLooks[entity.id()] = water.settings; });
        m_terrainLooks.clear();
        m_world.World().each([&](flecs::entity entity, const Terrain& terrain) { m_terrainLooks[entity.id()] = ProjectContent::TerrainLook(terrain); });
        m_pendingWaterSignature = m_appliedWaterSignature;

        // The meshes' BLASes are new, so the TLAS is built from scratch (a refit needs the old ones).
        m_gpuScene = std::make_unique<GpuScene>(GetDevice(), m_surfaces.buffer);
        // The ray tracing pipeline's hit groups: each geometry's surface shader.
        {
            std::unordered_map<uint32_t, uint32_t> shaderOfMaterial;
            for (const PlacedMaterial& placed : m_surfaces.materials)
                shaderOfMaterial[placed.number] = uint32_t(placed.shaderIndex);
            std::vector<uint32_t> shaderOfGeometry(m_scene->GetSceneGraph()->GetGeometryCount(), 0u);
            for (const auto& mesh : m_scene->GetSceneGraph()->GetMeshes())
                for (const auto& geometry : mesh->geometries)
                    if (geometry->material && size_t(geometry->globalGeometryIndex) < shaderOfGeometry.size())
                        if (auto found = shaderOfMaterial.find(uint32_t(geometry->material->materialID)); found != shaderOfMaterial.end())
                            shaderOfGeometry[size_t(geometry->globalGeometryIndex)] = found->second;
            if (m_pathTrace)
                m_pathTrace->SetGeometryShaders(shaderOfGeometry);
            if (m_lighting)
                m_lighting->SetGeometryShaders(shaderOfGeometry);

            // Which meshes lean (Deform D1): those with a material whose shader has a Lean function.
            std::vector<uint8_t> meshLeans(m_meshes.Table().size(), 0);
            size_t leaning = 0;
            for (const auto& mesh : m_scene->GetSceneGraph()->GetMeshes())
            {
                const uint32_t index = m_meshes.IndexOf(mesh.get());
                if (index >= meshLeans.size())
                    continue;
                for (const auto& geometry : mesh->geometries)
                {
                    const size_t global = size_t(geometry->globalGeometryIndex);
                    const uint32_t shaderIndex = global < shaderOfGeometry.size() ? shaderOfGeometry[global] : 0u;
                    if (shaderIndex < m_surfaceShaders.Shaders().size() && m_surfaceShaders.Shaders()[shaderIndex].header.lean)
                        meshLeans[index] = 1;
                }
                leaning += meshLeans[index];
            }
            if (leaning > 0 && !m_options.testStill)   // (--test-still: nothing moves, Deform D6)
                m_gpuScene->SetLeaning(m_lean.get(), std::move(meshLeans), m_scene->GetGeometryBuffer());

            // The meshes that deform (Deform D2): one job per copy (D3); each instance of a deforming
            // mesh is given one of its copies by the GPU scene.
            std::vector<DeformPass::Job> jobs;
            std::unordered_map<uint32_t, std::vector<uint32_t>> copies;
            std::unordered_set<uint32_t> perInstance;   // (D5: meshes whose copies go one per instance)
            for (const DeformUpload& deform : m_surfaces.deforms)
            {
                const uint32_t index = m_meshes.IndexOf(deform.mesh.get());
                const nvrhi::rt::AccelStructDesc* desc = index != UINT32_MAX ? m_meshes.UpdatableDesc(index) : nullptr;
                if (!desc || (deform.passes.empty() && !deform.skinned))
                    continue;
                if (deform.vertexCount > 65535u * DEFORM_GROUP_SIZE)
                {
                    log::warning("Deform: a mesh of %u vertices is more than one pass can move (%u); it stays still.",
                        deform.vertexCount, 65535u * DEFORM_GROUP_SIZE);
                    continue;
                }
                DeformPass::Job job;
                job.vertices = deform.vertices;
                job.rest = deform.rest;
                job.blas = m_meshes.Blas(index);
                job.blasDesc = *desc;
                shader::DeformConstants& c = job.constants;
                c = {};
                c.vertexCount = deform.vertexCount;
                c.positionOffset = deform.positionOffset;
                c.prevPositionOffset = deform.prevPositionOffset;
                c.normalOffset = deform.normalOffset;
                c.tangentOffset = deform.tangentOffset;
                c.texCoordOffset = deform.texCoordOffset;
                c.maskOffset = DEFORM_NO_OFFSET;
                c.boundsMin = float4(deform.bounds.m_mins, 0.f);
                c.boundsMax = float4(deform.bounds.m_maxs, 0.f);
                for (const DeformUpload::Pass& pass : deform.passes)
                    if (pass.material)
                        job.passes.push_back({ uint32_t(pass.shaderIndex), uint32_t(SurfaceBlockOffset(uint32_t(pass.material->materialID))),
                            pass.maskOffset == ~0u ? DEFORM_NO_OFFSET : pass.maskOffset });
                // Each shared copy stands somewhere else in the wind field (gusts reach them at
                // different times) and has its own phase; copy 0 stands at the origin. A Per Instance
                // copy (D5) is placed by the GPU scene each frame, where its instance stands.
                const float turn = 2.39996f * float(deform.copy);   // (the golden angle: spread evenly)
                const float radius = deform.copy == 0 ? 0.f : 4.f + 2.f * std::sqrt(float(deform.copy));
                c.toWorld0 = float4(1.f, 0.f, 0.f, std::cos(turn) * radius);
                c.toWorld1 = float4(0.f, 1.f, 0.f, 0.f);
                c.toWorld2 = float4(0.f, 0.f, 1.f, std::sin(turn) * radius);
                c.phase = float(deform.copy) / float(std::max(deform.copyCount, 1u));
                job.mesh = index;
                job.perInstance = deform.perInstance;
                // Animation A2: a skinned copy, moved by its instance's pose.
                job.skinned = deform.skinned;
                job.skinOffset = deform.skinOffset;
                job.inverseBind = deform.inverseBind;
                job.shapeOffset = deform.shapeOffset;
                job.shapeScales = deform.shapeScales;
                job.shapePoints = deform.shapePoints;
                jobs.push_back(std::move(job));
                const uint32_t base = m_meshes.IndexOf(deform.base.get());
                if (base != UINT32_MAX)
                {
                    if (deform.perInstance)
                        perInstance.insert(base);
                    std::vector<uint32_t>& list = copies[base];
                    if (list.size() <= deform.copy)
                        list.resize(deform.copy + 1, UINT32_MAX);
                    list[deform.copy] = index;
                }
            }
            for (auto it = copies.begin(); it != copies.end();)   // (a copy that couldn't be made: its mesh gets none)
            {
                const bool complete = std::find(it->second.begin(), it->second.end(), UINT32_MAX) == it->second.end();
                it = complete ? std::next(it) : copies.erase(it);
            }
            m_gpuScene->SetCopies(std::move(copies), std::move(perInstance));
            m_deform->SetJobs(std::move(jobs));
            if (!m_options.testStill)
                m_gpuScene->SetDeformPass(m_deform.get());
        }
        if (m_pathTrace)
            m_pathTrace->InvalidateBindings();
        m_lighting->InvalidateBindings();
        // (Passes that may not run in the new scene let go of the old one's TLAS, and so its BLASes.)
        if (m_particles)
            m_particles->ForgetScene();
        if (m_shore)
            m_shore->ForgetScene();
        if (m_swash)
            m_swash->ForgetScene();
        StartSteadyAverages();
    }

    Guid Viewer::OwnShaderOf(const std::string& componentType)
    {
        return ComponentOwnShader(componentType);
    }

    std::vector<std::pair<std::string, Guid>> Viewer::ShaderChoices(const std::string& fits) const
    {
        std::vector<std::pair<std::string, Guid>> choices;
        const Guid own = OwnShaderOf(fits);
        for (const SurfaceShader& shader : m_surfaceShaders.Shaders())
        {
            const ShaderHeader& header = shader.header;
            const bool fitting = fits == "Sky" ? header.model == ShadingModel::Sky
                : fits == "Clouds"             ? header.model == ShadingModel::Clouds
                : fits == "Post"               ? header.model == ShadingModel::Post
                : fits == "Volume"             ? header.model == ShadingModel::Volume
                : fits == "Compute"            ? header.model == ShadingModel::Compute
                : fits == "SurfaceEffect"      ? header.model == ShadingModel::SurfaceEffect
                : fits == "Particles"          ? header.model == ShadingModel::Particles
                : fits == "Water"              ? header.model == ShadingModel::Transparent && header.deform
                : fits == "Terrain"            ? header.terrain
                                               : false;
            if (!fitting || header.id.IsNull())
                continue;
            if (header.id == own)
                choices.insert(choices.begin(), { header.name, header.id });
            else
                choices.push_back({ header.name, header.id });
        }
        return choices;
    }

    std::vector<Viewer::ShaderPresetFields> Viewer::ShaderPresetsOf(const std::string& componentType, const Guid& shader) const
    {
        std::vector<ShaderPresetFields> presets;
        const SurfaceShader* found = m_surfaceShaders.Find(shader.IsNull() ? OwnShaderOf(componentType) : shader);
        if (!found)
            return presets;
        for (const ShaderPreset& preset : found->header.presets)
        {
            ShaderPresetFields made;
            made.label = preset.label;
            for (const auto& [name, value] : preset.values)
            {
                // A Particles shader's preset may set its emitter's own numbers ("Emitter.rate=40").
                if (name.rfind(kEmitterPresetPrefix, 0) == 0)
                {
                    const std::string field = name.substr(std::string(kEmitterPresetPrefix).size());
                    const ValueType* type = FindValueType(componentType);
                    const ValueField* spec = nullptr;
                    if (type)
                        for (const ValueField& candidate : type->fields)
                            if (field == candidate.name)
                                spec = &candidate;
                    if (spec && spec->kind == ValueKind::Number)
                        made.fields.emplace_back(field, Json::Value(std::clamp(value.x, spec->min, spec->max)));
                    else if (spec && spec->kind == ValueKind::Whole)
                        made.fields.emplace_back(field, Json::Value(int(std::clamp(std::round(value.x), spec->min, spec->max))));
                    else if (spec && spec->kind == ValueKind::Choice)
                    {
                        // (A choice by its number in the list: Emitter.lights=1, One for the Emitter.)
                        const std::vector<std::string> names = ChoiceNames(*spec);
                        const int index = int(std::round(value.x));
                        if (index >= 0 && index < int(names.size()))
                            made.fields.emplace_back(field, Json::Value(names[size_t(index)]));
                    }
                    continue;
                }
                const ShaderProperty* property = found->header.Find(name);
                if (!property)
                    continue;
                Json::Value json;
                if (property->type == ShaderPropertyType::Color)
                {
                    json = Json::Value(Json::arrayValue);
                    json.append(value.x);
                    json.append(value.y);
                    json.append(value.z);
                }
                else if (property->type == ShaderPropertyType::Toggle)
                    json = value.x != 0.f;
                else if (property->type == ShaderPropertyType::Float)
                    json = property->hasRange ? std::clamp(value.x, property->min, property->max) : value.x;
                else
                    continue;
                made.fields.emplace_back(std::string(kShaderFieldPrefix) + name, json);
            }
            presets.push_back(std::move(made));
        }
        return presets;
    }

    std::vector<ShaderFieldSpec> Viewer::ShaderSettingsOf(const std::string& componentType, const Guid& shader) const
    {
        std::vector<ShaderFieldSpec> specs;
        // (A Blend Shapes component's: one for each of its mesh's shapes, in groups by their first word.)
        if (componentType == "BlendShapes")
        {
            const auto names = m_shapes.find(shader);
            if (names == m_shapes.end())
                return specs;
            for (const auto& [group, members] : GroupShapes(names->second))
                for (const std::string& name : members)
                {
                    ShaderFieldSpec spec;
                    spec.property = name;
                    spec.label = name;
                    spec.defaultValue = 0.f;
                    spec.max = 1.f;
                    spec.tooltip = "How much of the mesh's blend shape " + name + " (0 none, 1 all of it), added to what the "
                        "Animator's clip gives it. In code: ray::BlendShapes, Set(\"" + name + "\", 1.f).";
                    if (&name == &members.front())
                    {
                        spec.section = group;
                        spec.sectionClosed = names->second.size() > 30 && !specs.empty();
                    }
                    specs.push_back(std::move(spec));
                }
            return specs;
        }
        const SurfaceShader* found = m_surfaceShaders.Find(shader.IsNull() ? OwnShaderOf(componentType) : shader);
        if (!found)
            return specs;
        for (const ShaderProperty& property : found->header.properties)
        {
            if (property.engine)
                continue;   // (a Terrain shader's layers: the Terrain's Layers list sets them)
            ShaderFieldSpec spec;
            spec.property = property.name;
            spec.label = property.label.empty() ? property.name : property.label;
            spec.ignoredWith = property.ignoredWith;
            spec.ignoredWhen = property.ignoredWhen;
            spec.ignoredUnless = property.ignoredUnless;
            spec.section = property.section;
            spec.sectionClosed = property.sectionClosed;
            spec.sectionSwitch = property.sectionSwitch;
            spec.isSectionSwitch = found->header.IsSectionSwitch(property.name);
            spec.tooltip = (property.tooltip.empty() ? std::string() : property.tooltip + "\n\n") + found->header.name + "'s "
                + spec.label + " (" + property.name + " in the shader). This " + componentType
                + "'s own: right-click to go back to the prefab's.";
            switch (property.type)
            {
            case ShaderPropertyType::Color:
                spec.kind = FieldKind::Colour;
                spec.defaultValue = Json::Value(Json::arrayValue);
                for (int i = 0; i < 3; ++i)
                    spec.defaultValue.append((&property.defaults.x)[i]);
                break;
            case ShaderPropertyType::Toggle:
                spec.kind = FieldKind::Toggle;
                spec.defaultValue = property.defaults.x != 0.f;
                break;
            case ShaderPropertyType::Texture:
                spec.kind = FieldKind::TextureAsset;
                spec.defaultValue = "";
                break;
            case ShaderPropertyType::Float:
            default:
                spec.kind = FieldKind::Number;
                spec.defaultValue = property.defaults.x;
                if (property.hasRange)
                {
                    spec.min = property.min;
                    spec.max = property.max;
                }
                break;
            }
            specs.push_back(std::move(spec));
        }
        return specs;
    }

    void Viewer::UpdateWaterLooks()
    {
        // A Water's shader settings changed (the Inspector, undo; decision 0006): its tiles' blocks
        // written in place, as a material asset's are; what can't be (another shader) uploads again.
        if (!m_sceneLoaded || m_refresh != Refresh::None || !m_scene)
            return;
        m_world.World().each([&](flecs::entity entity, const Water& water) {
            Json::Value& applied = m_waterLooks[entity.id()];
            if (applied == water.settings)
                return;
            // (A Water that isn't drawn has no tiles to write: nothing to do until it is.)
            const bool drawn = water.enabled && water.present && m_world.InCurrentStage(entity) && SceneWorld::ActiveInHierarchy(entity);
            applied = water.settings;
            MaterialAsset look;
            look.shader = water.shader.IsNull() ? kWaterSimpleShader : water.shader;
            look.perInstance = true;
            std::string error;
            if (water.settings.isObject() && !ReadMaterialValues(water.settings, look.values, error))
                return;
            const std::string key = WaterMaterialKey(entity.id());
            bool placed = false;
            for (const PlacedMaterial& material : m_surfaces.materials)
                placed = placed || material.asset == key;
            if (drawn && placed && !UpdateMaterialInPlace(key, look))
                m_refresh = std::max(m_refresh, Refresh::RenderMeshes);
        });
    }

    uint64_t Viewer::TerrainSignature()
    {
        // Each Terrain: its entity, its size and resolution, and its shader (not whether it's on, nor
        // where it stands: SyncMadeOwners). Hashed on its own and added, as the water's.
        uint64_t total = 0;
        m_world.World().each([&](flecs::entity entity, const Terrain& terrain) {
            // (On or off and where it stands aren't in it: its tiles are hidden, shown and moved in place,
            // SyncMadeOwners.)
            if (!terrain.present || !m_world.InCurrentStage(entity))
                return;
            // (Not its height steps or Height: those are rewritten in place, UpdateSculptedTerrain. Its
            // size and resolution change how many tiles there are and where they stand.)
            uint64_t hash = 1469598103934665603ull;
            auto mix = [&](const void* data, size_t bytes) {
                const uint8_t* p = static_cast<const uint8_t*>(data);
                for (size_t i = 0; i < bytes; ++i)
                    hash = (hash ^ p[i]) * 1099511628211ull;
            };
            const uint64_t id = entity.id();
            mix(&id, sizeof(id));
            mix(&terrain.width, sizeof(terrain.width));
            mix(&terrain.length, sizeof(terrain.length));
            mix(&terrain.heightResolution, sizeof(terrain.heightResolution));
            const std::string shader = terrain.shader.ToString();
            mix(shader.data(), shader.size());
            // Its grass types and their prefabs (T7): the meshes to upload. (Their other fields
            // change the grass in place: UpdateGrass.)
            for (const Json::Value* list : { &terrain.grass, &terrain.trees })   // (T6b: and its trees)
                for (Json::ArrayIndex i = 0; list->isArray() && i < list->size(); ++i)
                {
                    const Json::Value& entry = (*list)[i];
                    const std::string text = (entry["id"].isString() ? entry["id"].asString() : std::string()) + "/"
                        + (entry["prefab"].isString() ? entry["prefab"].asString() : std::string()) + ";";
                    mix(text.data(), text.size());
                }
            total += hash * 0x9e3779b97f4a7c15ull;
        });
        return total;
    }

    uint64_t Viewer::MadeContentSignature()
    {
        return WaterSignature(m_world) + TerrainSignature() + HeldPoseSignature() + ParticlePrefabSignature();
    }

    uint64_t Viewer::ParticlePrefabSignature()
    {
        // A Particle Emitter's Prefab chosen, changed or cleared, or the emitter switched on or off:
        // the content made again (once it has held for a moment), its mesh with it.
        uint64_t signature = 0;
        m_world.World().each([&](flecs::entity entity, const ParticleEmitter& emitter) {
            if (emitter.prefab.IsNull())
                return;
            const bool drawn = emitter.enabled && emitter.present && m_world.InCurrentStage(entity) && SceneWorld::ActiveInHierarchy(entity);
            signature += (std::hash<std::string>()(emitter.prefab.ToString()) ^ (entity.id() * 1099511628211ull)) + (drawn ? 1 : 0);
        });
        return signature;
    }

    uint64_t Viewer::HeldPoseSignature()
    {
        // Animation A3: a still skinned mesh (Animated off) is bent into its Animator's held pose when
        // the meshes are made, so a change of the Animators makes them again (once it has held for a
        // moment, as water's). Only while there is such a mesh.
        if (!m_stillSkinned)
            return 0;
        uint64_t signature = 1469598103934665603ull;
        auto mix = [&](uint64_t value) { signature = (signature ^ value) * 1099511628211ull; };
        m_world.World().each([&](flecs::entity entity, const Animator& animator) {
            mix(entity.id());
            mix(std::hash<std::string>()(animator.clip));
            uint32_t moment = 0;
            std::memcpy(&moment, &animator.moment, sizeof(moment));
            mix(moment);
            mix(uint64_t(animator.mode) * 4 + (animator.loop ? 2 : 0) + (animator.enabled && animator.present ? 1 : 0));
        });
        return signature;
    }

    void Viewer::UpdateTerrainLooks()
    {
        // A Terrain's shader settings or layers changed (the Inspector, undo): its tiles' blocks
        // written in place when only numbers changed; a new texture or shader uploads again.
        if (!m_sceneLoaded || m_refresh != Refresh::None || !m_scene)
            return;
        m_world.World().each([&](flecs::entity entity, const Terrain& terrain) {
            const Json::Value look = ProjectContent::TerrainLook(terrain);
            Json::Value& applied = m_terrainLooks[entity.id()];
            if (applied == look)
                return;
            const bool drawn = terrain.enabled && terrain.present && m_world.InCurrentStage(entity) && SceneWorld::ActiveInHierarchy(entity);
            applied = look;
            MaterialAsset material;
            material.shader = terrain.shader.IsNull() ? kTerrainShader : terrain.shader;
            std::string error;
            if (!ReadMaterialValues(look, material.values, error))
                return;
            const std::string key = TerrainMaterialKey(entity.id());
            bool placed = false;
            for (const PlacedMaterial& made : m_surfaces.materials)
                placed = placed || made.asset == key;
            if (drawn && placed && !UpdateMaterialInPlace(key, material))
                m_refresh = std::max(m_refresh, Refresh::RenderMeshes);
            else if (drawn && placed)
                if (const auto gpu = m_terrainsOnGpu.find(entity.id()); gpu != m_terrainsOnGpu.end())
                {
                    // (The block was written again from the look, its engine-filled weight slots
                    // empty: pointed back at the weight textures, T4.)
                    nvrhi::CommandListHandle commandList = GetDevice()->createCommandList();
                    commandList->open();
                    PatchTerrainWeightSlots(commandList, entity.id(), gpu->second);
                    commandList->close();
                    GetDevice()->executeCommandList(commandList);
                }
        });
    }

    const TerrainTileSet* Viewer::TerrainTilesOf(flecs::entity_t terrain) const
    {
        const auto gpu = m_terrainsOnGpu.find(terrain);
        return gpu != m_terrainsOnGpu.end() ? ProjectContent::FindTerrainTiles(gpu->second.stepsKey, gpu->second.data) : nullptr;
    }

    void Viewer::WriteTerrainTile(const SculptedTile& tile, const TerrainTileSet& set, std::vector<const SculptedTile*>& written, bool& rebuilt)
    {
        if (size_t(tile.tile) >= set.tiles.size() || tile.editable >= m_surfaces.editables.size())
            return;
        const MeshData& mesh = set.tiles[size_t(tile.tile)].mesh;
        const EditableUpload& target = m_surfaces.editables[tile.editable];
        if (mesh.positions.size() != target.vertexCount)
            return;
        m_commandList->writeBuffer(target.vertices, mesh.positions.data(), mesh.positions.size() * sizeof(float3), target.positionOffset);
        std::vector<uint32_t> packed;
        if (target.normalOffset != ~0u && mesh.normals.size() == mesh.positions.size())
        {
            packed.resize(mesh.normals.size());
            for (size_t i = 0; i < packed.size(); ++i)
                packed[i] = vectorToSnorm8(mesh.normals[i]);
            m_commandList->writeBuffer(target.vertices, packed.data(), packed.size() * sizeof(uint32_t), target.normalOffset);
        }
        if (target.tangentOffset != ~0u && mesh.tangents.size() == mesh.positions.size())
        {
            packed.resize(mesh.tangents.size());
            for (size_t i = 0; i < packed.size(); ++i)
                packed[i] = vectorToSnorm8(mesh.tangents[i]);
            m_commandList->writeBuffer(target.vertices, packed.data(), packed.size() * sizeof(uint32_t), target.tangentOffset);
        }
        rebuilt = m_meshes.RebuildBlas(m_commandList, tile.mesh) || rebuilt;
        written.push_back(&tile);
    }

    namespace
    {
        // Whether a layer's rule reads the ground (its weights change when the heights do).
        bool ReadsGround(const LayerRule& rule)
        {
            for (const RuleFilter& f : rule.filters)
                if (f.input == RuleInput::Height || f.input == RuleInput::Slope || f.input == RuleInput::Direction
                    || f.input == RuleInput::Curvature)
                    return true;
            return false;
        }

        uint32_t MipCount(int size)
        {
            uint32_t levels = 1;
            while ((size >> levels) > 0)
                ++levels;
            return levels;
        }

        constexpr int kStagingSize = 256;   // texels a side of the staging texture a brush's part goes through

        // A layer's weights as shown (its rules' with its painting) in `rect`, into level 0 of
        // `levels`, then each mip level's part above it (each texel a 2x2 average of the level
        // before). Returns each level's changed rect.
        std::vector<SampleRect> UpdateShown(std::vector<std::vector<uint8_t>>& levels, const std::vector<uint8_t>& rules,
            const TerrainLayerPaint* paint, int size, SampleRect rect)
        {
            const uint32_t count = MipCount(size);
            if (levels.size() != count || levels[0].size() != size_t(size) * size_t(size))
            {
                levels.assign(count, {});
                for (uint32_t m = 0; m < count; ++m)
                    levels[m].assign(size_t(std::max(size >> m, 1)) * size_t(std::max(size >> m, 1)), 0);
                rect = { 0, 0, size, size };
            }
            std::vector<SampleRect> rects;
            // (Painted at another Splat Resolution: read between its texels, which is rare: a stroke
            // brings the layer it paints to this size.)
            const bool same = paint && paint->resolution == size && paint->values.size() == size_t(size) * size_t(size);
            const std::vector<float> resampled = paint && !same && !paint->values.empty() ? paint->At(size) : std::vector<float>();
            const std::vector<float>* values = same ? &paint->values : resampled.empty() ? nullptr : &resampled;
            for (int z = rect.z0; z < rect.z1; ++z)
                for (int x = rect.x0; x < rect.x1; ++x)
                {
                    const size_t t = size_t(z) * size_t(size) + size_t(x);
                    levels[0][t] = values ? PaintedWeight(rules[t], (*values)[t]) : rules[t];
                }
            rects.push_back(rect);
            int width = size;
            for (uint32_t m = 1; m < count; ++m)
            {
                const int half = std::max(width / 2, 1);
                const SampleRect r{ rect.x0 / 2, rect.z0 / 2, std::min((rect.x1 + 1) / 2, half), std::min((rect.z1 + 1) / 2, half) };
                const std::vector<uint8_t>& above = levels[m - 1];
                std::vector<uint8_t>& level = levels[m];
                for (int z = r.z0; z < r.z1; ++z)
                    for (int x = r.x0; x < r.x1; ++x)
                    {
                        auto at = [&](int px, int pz) { return int(above[size_t(std::min(pz, width - 1)) * size_t(width) + size_t(std::min(px, width - 1))]); };
                        level[size_t(z) * size_t(half) + size_t(x)] =
                            uint8_t((at(2 * x, 2 * z) + at(2 * x + 1, 2 * z) + at(2 * x, 2 * z + 1) + at(2 * x + 1, 2 * z + 1) + 2) / 4);
                    }
                rects.push_back(r);
                rect = r;
                width = half;
            }
            return rects;
        }
    }

    void Viewer::UploadWeights(nvrhi::ICommandList* commandList, nvrhi::ITexture* texture, const std::vector<std::vector<uint8_t>>& levels,
        const std::vector<SampleRect>& rects, int size)
    {
        const uint32_t count = std::min(uint32_t(levels.size()), texture->getDesc().mipLevels);
        // Most of it changed (rules worked out again): every level whole.
        const SampleRect& first = rects.empty() ? SampleRect{ 0, 0, size, size } : rects[0];
        if (int64_t(first.x1 - first.x0) * int64_t(first.z1 - first.z0) * 4 >= int64_t(size) * int64_t(size))
        {
            for (uint32_t m = 0; m < count; ++m)
                commandList->writeTexture(texture, 0, m, levels[m].data(), size_t(std::max(size >> m, 1)));
            return;
        }
        // A brush's part: each level's changed texels, in blocks through the staging texture (a
        // whole level of a big Splat Resolution would be megabytes a frame).
        if (!m_weightStaging)
        {
            nvrhi::TextureDesc desc;
            desc.width = desc.height = kStagingSize;
            desc.format = nvrhi::Format::R8_UNORM;
            desc.debugName = "TerrainWeightsStaging";
            desc.initialState = nvrhi::ResourceStates::CopyDest;
            desc.keepInitialState = true;
            m_weightStaging = GetDevice()->createTexture(desc);
        }
        std::vector<uint8_t> block(size_t(kStagingSize) * size_t(kStagingSize));
        for (uint32_t m = 0; m < count && m < rects.size(); ++m)
        {
            const int width = std::max(size >> m, 1);
            const SampleRect& r = rects[m];
            if (width <= kStagingSize)
            {
                // (No bigger than the staging texture: as cheap to send whole.)
                if (!r.Empty())
                    commandList->writeTexture(texture, 0, m, levels[m].data(), size_t(width));
                continue;
            }
            for (int bz = r.z0; bz < r.z1; bz += kStagingSize)
                for (int bx = r.x0; bx < r.x1; bx += kStagingSize)
                {
                    const int w = std::min(kStagingSize, r.x1 - bx), h = std::min(kStagingSize, r.z1 - bz);
                    for (int z = 0; z < h; ++z)
                        std::memcpy(&block[size_t(z) * kStagingSize], &levels[m][size_t(bz + z) * size_t(width) + size_t(bx)], size_t(w));
                    commandList->writeTexture(m_weightStaging, 0, 0, block.data(), kStagingSize);
                    nvrhi::TextureSlice to, from;
                    to.x = uint32_t(bx);
                    to.y = uint32_t(bz);
                    to.width = from.width = uint32_t(w);
                    to.height = from.height = uint32_t(h);
                    to.depth = from.depth = 1;
                    to.mipLevel = m;
                    commandList->copyTexture(texture, to, m_weightStaging, from);
                }
        }
    }

    void Viewer::RebuildTerrainRules(nvrhi::ICommandList* commandList, flecs::entity_t owner, TerrainOnGpu& gpu, ProjectContent& project)
    {
        const flecs::entity entity(m_world.World(), owner);
        const Terrain* terrain = entity.is_alive() ? entity.try_get<Terrain>() : nullptr;
        if (!terrain)
            return;
        const Name* named = entity.try_get<Name>();
        const std::string name = named && !named->value.empty() ? named->value : std::string("Terrain");
        project.warnings.clear();
        gpu.rules = std::make_shared<TerrainRuleSet>(project.TerrainRules(*terrain, name));
        gpu.rulesKey = project.TerrainRulesKey(*terrain);
        std::string said;
        for (const std::string& warning : project.warnings)
            said += warning + "\n";
        if (said != m_terrainRuleWarnings[owner])
        {
            for (const std::string& warning : project.warnings)
                log::warning("Assets: %s", warning.c_str());
            m_terrainRuleWarnings[owner] = said;
        }

        // One texture per layer after the first, at the Splat Resolution; made again only when the
        // count or the size changes (then the material's slots are pointed at the new ones).
        const int size = gpu.rules->resolution;
        const size_t layers = gpu.rules->layers.size();
        const bool fits = gpu.weightTextures.size() == layers
            && (layers < 2 || (gpu.weightTextures[1] && int(gpu.weightTextures[1]->getDesc().width) == size));
        if (!fits)
        {
            // Earlier frames may still read the old ones (bindless, so nothing keeps them alive):
            // wait for them before they go. Rare: only when the layer count or size changes.
            if (!gpu.weightTextures.empty())
                GetDevice()->waitForIdle();
            gpu.weights.assign(layers, {});
            gpu.shown.clear();
            gpu.weightTextures.assign(layers, nullptr);
            gpu.weightDescriptors.clear();
            gpu.weightDescriptors.resize(layers);
            for (size_t i = 1; i < layers; ++i)
            {
                nvrhi::TextureDesc desc;
                desc.width = desc.height = uint32_t(size);
                desc.mipLevels = MipCount(size);
                desc.format = nvrhi::Format::R8_UNORM;
                desc.debugName = "TerrainWeights";
                desc.initialState = nvrhi::ResourceStates::ShaderResource;
                desc.keepInitialState = true;
                gpu.weightTextures[i] = GetDevice()->createTexture(desc);
                gpu.weightDescriptors[i] = m_descriptorTable->CreateDescriptorHandle(nvrhi::BindingSetItem::Texture_SRV(0, gpu.weightTextures[i]));
            }
            PatchTerrainWeightSlots(commandList, owner, gpu);
        }
        gpu.weightsAllDirty = true;
    }

    void Viewer::UpdateTerrainWeights(nvrhi::ICommandList* commandList, TerrainOnGpu& gpu, const TerrainTileSet& set)
    {
        if (!gpu.rules)
            return;
        const int size = gpu.rules->resolution;
        const SampleRect all{ 0, 0, size, size };
        const SampleRect rect = gpu.weightsAllDirty ? all : gpu.weightsDirty;
        if (rect.Empty() && gpu.paintDirty.empty())
            return;
        const TerrainEdits* edits = Terrains().Find(gpu.data);
        const SampleRect painted = gpu.paintTexels.Empty() ? all
            : SampleRect{ std::max(gpu.paintTexels.x0, 0), std::max(gpu.paintTexels.z0, 0),
                          std::min(gpu.paintTexels.x1, size), std::min(gpu.paintTexels.z1, size) };
        gpu.shown.resize(gpu.rules->layers.size());
        bool uploaded = false;
        for (size_t i = 1; i < gpu.rules->layers.size() && i < gpu.weightTextures.size(); ++i)
        {
            const LayerRule& rule = gpu.rules->layers[i];
            if (!gpu.weightTextures[i])
                continue;
            // (A change of heights only moves the layers that read the ground; noise and images stay.)
            const bool sized = gpu.weights[i].size() == size_t(size) * size_t(size);
            const bool evaluate = gpu.weightsAllDirty || !sized || (!rect.Empty() && ReadsGround(rule));
            const bool repaint = gpu.paintDirty.count(i) != 0;
            if (!evaluate && !repaint)
                continue;
            SampleRect changed;
            if (evaluate)
            {
                EvaluateLayerWeights(rule, set.shape, set.heights, size, sized ? rect : all, gpu.weights[i]);
                changed = sized ? rect : all;
            }
            if (repaint)
                changed = changed.Union(painted);
            // Its painting on top (T4b), only where something changed.
            const TerrainLayerPaint* paint = nullptr;
            if (edits && i < gpu.rules->layerIds.size())
                if (const auto it = edits->paint.find(gpu.rules->layerIds[i]); it != edits->paint.end())
                    paint = &it->second;
            const std::vector<SampleRect> rects = UpdateShown(gpu.shown[i], gpu.weights[i], paint, size, changed);
            // (Grass reading this layer grows again there: T7.)
            const float texelX = set.shape.width / float(size), texelZ = set.shape.length / float(size);
            gpu.grassLayers.Add(float(changed.x0) * texelX, float(changed.z0) * texelZ, float(changed.x1) * texelX, float(changed.z1) * texelZ);
            UploadWeights(commandList, gpu.weightTextures[i], gpu.shown[i], rects, size);
            // Back to readable before the frame's passes read it (bindless reads place no barrier).
            commandList->setTextureState(gpu.weightTextures[i], nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
            uploaded = true;
        }
        if (uploaded)
        {
            commandList->commitBarriers();
            ++gpu.weightsVersion;
        }
        gpu.weightsAllDirty = false;
        gpu.weightsDirty = {};
        gpu.paintDirty.clear();
        gpu.paintTexels = {};
    }

    void Viewer::PatchTerrainWeightSlots(nvrhi::ICommandList* commandList, flecs::entity_t owner, const TerrainOnGpu& gpu)
    {
        const std::string key = TerrainMaterialKey(owner);
        for (const PlacedMaterial& placed : m_surfaces.materials)
        {
            if (placed.asset != key || placed.number >= m_surfaces.blocks.size() || placed.shaderIndex < 0
                || size_t(placed.shaderIndex) >= m_surfaceShaders.Shaders().size())
                continue;
            const ShaderHeader& header = m_surfaceShaders.Shaders()[size_t(placed.shaderIndex)].header;
            std::vector<uint32_t> words;
            if (!PropertyWords(header, words))
                continue;
            SurfaceBlock& block = m_surfaces.blocks[placed.number];
            for (size_t p = 0; p < header.properties.size() && p < words.size(); ++p)
                for (size_t i = 1; i < size_t(kTerrainLayers); ++i)
                    if (header.properties[p].name == TerrainLayerProperty(int(i), "WeightMap"))
                    {
                        const int32_t index = i < gpu.weightDescriptors.size() && gpu.weightDescriptors[i].IsValid()
                            ? int32_t(gpu.weightDescriptors[i].Get()) : -1;
                        std::memcpy(&block[words[p]], &index, sizeof(index));
                    }
            commandList->writeBuffer(m_surfaces.buffer, &block, sizeof(SurfaceBlock), SurfaceBlockOffset(placed.number));
        }
    }

    void Viewer::UpdateSculptedTerrain()
    {
        TerrainEditStore& store = Terrains();
        std::map<std::string, SampleRect> changes = store.TakeChanges();
        const std::map<std::string, TerrainEditStore::PaintChange> painted = store.TakePaintChanges();
        const std::map<std::string, TerrainEditStore::TreeChange> treeChanges = store.TakeTreeChanges();
        // (A refresh on its way makes the tiles again from the edits as they are then: every kind
        // of refresh collects the render meshes again, and TerrainTiles notices the edits'
        // revision has moved on. So changes taken here can be dropped.)
        if (m_terrainsOnGpu.empty() || m_refresh != Refresh::None || !m_gpuScene || !m_project || !m_assets)
            return;
        std::vector<const SculptedTile*> written;
        bool rebuilt = false;

        // Height steps changed (T3): the heights made again from the steps (and the hand edits on
        // top), every tile rewritten. Not for a change of size or resolution: the tiles' count and
        // corners change then, so the scene is uploaded again (TerrainSignature).
        const auto now = std::chrono::steady_clock::now();
        bool stepsRebuilt = false;
        ProjectContent project(*m_project, *m_assets);
        project.SetScenePath(m_openScene);
        {
            for (auto& [owner, gpu] : m_terrainsOnGpu)
            {
                const flecs::entity entity(m_world.World(), owner);
                const Terrain* terrain = entity.is_alive() ? entity.try_get<Terrain>() : nullptr;
                if (!terrain)
                    continue;
                if (std::chrono::duration<double>(now - gpu.stepsRebuilt).count() < gpu.stepsWait)
                    continue;   // (not yet: the last one took a while)
                bool fileSettling = false;
                const uint64_t key = project.TerrainGeometryKey(*terrain, &fileSettling);
                if (key == gpu.stepsKey)
                {
                    m_terrainStepsPending.erase(owner);
                    continue;
                }
                if (fileSettling)
                    continue;   // (a heightmap being written: read once it's still)
                // How long this change has held still (a drag changes the key every frame).
                PendingSteps& pending = m_terrainStepsPending[owner];
                if (pending.key != key)
                    pending = { key, now };
                const bool settled = std::chrono::duration<double>(now - pending.since).count() >= kTerrainStepsSettle;
                if (gpu.tiles.empty())
                {
                    // No writable vertices (its shader deforms them): made again with the scene.
                    if (settled)
                        m_refresh = std::max(m_refresh, Refresh::RenderMeshes);
                    continue;
                }
                if (terrain->heightResolution >= kTerrainLiveResolution && !settled)
                    continue;   // (too slow to make again while dragging)
                const TerrainTileSet* shown = ProjectContent::FindTerrainTiles(gpu.stepsKey, gpu.data);
                if (!shown || shown->shape.width != terrain->width || shown->shape.length != terrain->length
                    || shown->shape.resolution != terrain->heightResolution)
                    continue;   // (the scene is uploaded again for that)
                const Name* named = entity.try_get<Name>();
                const std::string name = named && !named->value.empty() ? named->value : std::string("Terrain");
                project.warnings.clear();
                const TerrainTileSet& set = project.TerrainTiles(*terrain, name);
                std::string said;
                for (const std::string& warning : project.warnings)
                    said += warning + "\n";
                if (said != m_terrainWarnings[owner])
                {
                    for (const std::string& warning : project.warnings)
                        log::warning("Assets: %s", warning.c_str());
                    m_terrainWarnings[owner] = said;
                }
                gpu.stepsKey = set.stepsKey;
                gpu.data = set.data;
                for (const SculptedTile& tile : gpu.tiles)
                    WriteTerrainTile(tile, set, written, rebuilt);
                stepsRebuilt = true;
                gpu.grassGround.Add(0.f, 0.f, set.shape.width, set.shape.length);   // (the ground moved everywhere)
                if (gpu.rules)   // (the ground moved everywhere: the layers that read it, all over; timed with the rest)
                {
                    gpu.weightsDirty = { 0, 0, gpu.rules->resolution, gpu.rules->resolution };
                    UpdateTerrainWeights(m_commandList, gpu, set);
                }
                // The next waits twice as long as this one took (timed after the work), while a
                // drag goes on; a settled one (a big terrain's) doesn't hold up the next edit.
                const auto done = std::chrono::steady_clock::now();
                gpu.stepsRebuilt = done;
                gpu.stepsWait = settled ? 0.0 : std::max(kTerrainStepsInterval, 2.0 * std::chrono::duration<double>(done - now).count());
            }
        }
        if (stepsRebuilt)
        {
            // The sets the Terrains show now are kept; the ones they showed go (a drag makes one a
            // step: kept they'd fill memory).
            std::vector<std::pair<uint64_t, std::string>> inUse;
            for (const auto& [owner, gpu] : m_terrainsOnGpu)
                inUse.push_back({ gpu.stepsKey, gpu.data });
            ProjectContent::KeepTerrainTiles(inUse);
        }

        // Brush strokes (T2).
        std::unordered_map<const TerrainTileSet*, std::vector<int>> updated;   // (sets several Terrains share: once)
        for (auto& [owner, gpu] : m_terrainsOnGpu)
        {
            const flecs::entity entity(m_world.World(), owner);
            const Terrain* terrain = entity.is_alive() ? entity.try_get<Terrain>() : nullptr;
            if (!terrain)
                continue;
            // Given its own data since its tiles were made (a first stroke, or undoing it): its
            // tiles from that data's set, every one (copied from the set it showed, when new).
            const bool dataChanged = terrain->data != gpu.data;
            const auto change = changes.find(terrain->data);
            if (!dataChanged && change == changes.end())
                continue;
            TerrainTileSet* set = ProjectContent::FindTerrainTiles(gpu.stepsKey, terrain->data);
            if (!set)
                if (const TerrainTileSet* shown = ProjectContent::FindTerrainTiles(gpu.stepsKey, gpu.data))
                    set = ProjectContent::CopyTerrainTiles(*shown, terrain->data);
            if (!set)
            {
                m_refresh = std::max(m_refresh, Refresh::RenderMeshes);   // (shouldn't happen: made again)
                continue;
            }
            std::vector<int> touched;
            const int n = set->shape.resolution;
            if (dataChanged)
            {
                touched = ProjectContent::ApplyTerrainEdits(*set, 0, 0, n, n, store);
                updated[set] = touched;
                gpu.data = terrain->data;
                if (gpu.rules)   // (another data's painting, every layer's)
                {
                    for (size_t i = 1; i < gpu.rules->layers.size(); ++i)
                        gpu.paintDirty.insert(i);
                    gpu.paintTexels = { 0, 0, gpu.rules->resolution, gpu.rules->resolution };
                }
            }
            else
            {
                auto done = updated.find(set);
                if (done == updated.end())
                {
                    const SampleRect& rect = change->second;
                    done = updated.emplace(set, ProjectContent::ApplyTerrainEdits(*set, rect.x0, rect.z0, rect.x1, rect.z1, store)).first;
                }
                touched = done->second;
            }
            if (touched.empty())
                continue;
            if (gpu.tiles.empty())
            {
                // Its tiles have no writable vertices (its shader deforms them: they have their
                // own buffers): made again with the scene instead.
                m_refresh = std::max(m_refresh, Refresh::RenderMeshes);
                continue;
            }
            {
                // The grass where the ground moved (a sample more around: slopes read their neighbours).
                const SampleRect samples = dataChanged ? SampleRect{ 0, 0, n, n } : change->second;
                const float step = set->shape.width / float(n - 1), stepZ = set->shape.length / float(n - 1);
                gpu.grassGround.Add(float(samples.x0 - 1) * step, float(samples.z0 - 1) * stepZ, float(samples.x1 + 1) * step, float(samples.z1 + 1) * stepZ);
            }
            const std::unordered_set<int> touchedSet(touched.begin(), touched.end());
            for (const SculptedTile& tile : gpu.tiles)
                if (touchedSet.count(tile.tile))
                    WriteTerrainTile(tile, *set, written, rebuilt);
            // The layers that read the ground, where the brush moved it (and as far as curvature reaches).
            if (gpu.rules)
            {
                const SampleRect samples = dataChanged ? SampleRect{ 0, 0, n, n } : change->second;
                gpu.weightsDirty = gpu.weightsDirty.Union(
                    TexelsAffected(set->shape, gpu.rules->resolution, samples.x0, samples.z0, samples.x1, samples.z1, gpu.rules->reach));
            }
        }

        // Rules changed (T4: an Inspector edit, undo, an image re-exported): made again, at most so
        // often while a drag goes on (twice as long as the last took), then every layer worked out.
        for (auto& [owner, gpu] : m_terrainsOnGpu)
        {
            const flecs::entity entity(m_world.World(), owner);
            const Terrain* terrain = entity.is_alive() ? entity.try_get<Terrain>() : nullptr;
            if (!terrain || std::chrono::duration<double>(now - gpu.rulesRebuilt).count() < gpu.rulesWait)
                continue;
            bool settling = false;
            if (project.TerrainRulesKey(*terrain, &settling) == gpu.rulesKey || settling)
                continue;
            const auto started = std::chrono::steady_clock::now();
            RebuildTerrainRules(m_commandList, owner, gpu, project);
            if (const TerrainTileSet* set = ProjectContent::FindTerrainTiles(gpu.stepsKey, gpu.data))
                UpdateTerrainWeights(m_commandList, gpu, *set);
            const auto done = std::chrono::steady_clock::now();
            gpu.rulesRebuilt = done;
            gpu.rulesWait = std::max(0.1, 2.0 * std::chrono::duration<double>(done - started).count());
        }
        // Trees placed or erased by hand (T6c): those squares made again (a tree is up to Spacing
        // from its square's corner, so a little around).
        for (const auto& [data, change] : treeChanges)
            for (auto& [owner, gpu] : m_terrainsOnGpu)
                if (gpu.data == data)
                {
                    const TerrainTileSet* set = ProjectContent::FindTerrainTiles(gpu.stepsKey, gpu.data);
                    if (change.all && set)
                        gpu.grassGround.Add(0.f, 0.f, set->shape.width, set->shape.length);
                    else if (!change.all)
                        gpu.grassGround.Add(change.x0 - 1.f, change.z0 - 1.f, change.x1 + 1.f, change.z1 + 1.f);
                }
        // Grass painted (T7b): the grass grows again there.
        for (auto& [owner, gpu] : m_terrainsOnGpu)
            if (const auto change = painted.find(gpu.data); change != painted.end())
            {
                bool grass = change->second.all;
                for (const std::string& key : change->second.layers)
                    grass = grass || key.rfind(GrassPaintKey(""), 0) == 0;
                const TerrainTileSet* set = ProjectContent::FindTerrainTiles(gpu.stepsKey, gpu.data);
                if (!grass || !set)
                    continue;
                const int size = std::max(change->second.resolution, 1);
                const float texelX = set->shape.width / float(size), texelZ = set->shape.length / float(size);
                const SampleRect& t = change->second.texels;
                if (change->second.all || t.Empty())
                    gpu.grassGround.Add(0.f, 0.f, set->shape.width, set->shape.length);
                else
                    gpu.grassGround.Add(float(t.x0 - 1) * texelX, float(t.z0 - 1) * texelZ, float(t.x1 + 1) * texelX, float(t.z1 + 1) * texelZ);
            }
        // Painting (T4b): the layers painted, uploaded again with it (their rules aren't re-run).
        for (auto& [owner, gpu] : m_terrainsOnGpu)
            if (const auto change = painted.find(gpu.data); change != painted.end() && gpu.rules)
            {
                const int size = gpu.rules->resolution;
                const bool all = change->second.all || change->second.resolution != size;
                bool any = false;
                for (size_t i = 1; i < gpu.rules->layerIds.size(); ++i)
                    if (all || change->second.layers.count(gpu.rules->layerIds[i]))
                    {
                        gpu.paintDirty.insert(i);
                        any = true;
                    }
                if (any)
                    gpu.paintTexels = gpu.paintTexels.Union(all ? SampleRect{ 0, 0, size, size } : change->second.texels);
            }
        // The weights the brush and the steps moved.
        for (auto& [owner, gpu] : m_terrainsOnGpu)
            if (gpu.weightsAllDirty || !gpu.weightsDirty.Empty() || !gpu.paintDirty.empty())
                if (const TerrainTileSet* set = ProjectContent::FindTerrainTiles(gpu.stepsKey, gpu.data))
                    UpdateTerrainWeights(m_commandList, gpu, *set);
        // Back to what the passes expect: the vertices readable by shaders, the BLASes finished
        // before the TLAS is built from them. (The TLAS built from the leaning pass's GPU list never
        // sees the BLASes, so it couldn't place this barrier itself; DeformPass does the same.)
        for (const SculptedTile* tile : written)
        {
            if (nvrhi::rt::IAccelStruct* blas = m_meshes.Blas(tile->mesh))
                m_commandList->setAccelStructState(blas, nvrhi::ResourceStates::AccelStructBuildBlas);
            m_commandList->setBufferState(m_surfaces.editables[tile->editable].vertices, nvrhi::ResourceStates::ShaderResource);
        }
        if (!written.empty())
            m_commandList->commitBarriers();
        if (rebuilt)
            m_gpuScene->MeshesChanged();
    }

    Viewer::MadeOwner Viewer::MadeOwnerNow(flecs::entity owner) const
    {
        MadeOwner now;
        now.drawn = false;
        if (!owner.is_alive())
            return now;
        if (const WorldTransform* transform = owner.try_get<WorldTransform>())
            now.at = transform->value.m_translation;
        if (const Terrain* terrain = owner.try_get<Terrain>())
            now.drawn = ProjectContent::Drawn(m_world, owner, terrain->enabled, terrain->present);
        else if (const Water* water = owner.try_get<Water>())
        {
            now.drawn = ProjectContent::Drawn(m_world, owner, water->enabled, water->present);
            now.ocean = water->mode == Water::Mode::Ocean;
        }
        return now;
    }

    void Viewer::SyncMadeOwners()
    {
        // (2026-11-04: switching a Terrain or Water on or off, or dragging one up or down, made
        // the whole scene again, a second or two behind the gizmo.) Its tiles (and a terrain's grass and
        // trees) hidden or shown, or moved by as much as it moved, in place: the GPU's list of instances
        // changes, nothing is uploaded. A change that needs new tiles (size, resolution, a Plane's
        // place) still makes them again: MadeContentSignature.
        if (m_madeOwners.empty() || m_refresh != Refresh::None)
            return;
        std::vector<std::pair<flecs::entity_t, MadeOwner>> changed;
        for (auto& [id, made] : m_madeOwners)
        {
            const MadeOwner now = MadeOwnerNow(flecs::entity(m_world.World(), id));
            const bool moved = (now.ocean || m_terrainsOnGpu.count(id)) && any(now.at != made.at);
            if (now.drawn != made.drawn || moved)
                changed.push_back({ id, made });
            if (moved)
                made.at = now.at;
            made.drawn = now.drawn;
        }
        if (changed.empty())
            return;
        for (const auto& [id, before] : changed)
        {
            const MadeOwner& now = m_madeOwners[id];
            // (An Ocean moves up and down only: across, it follows the camera.)
            float3 delta = now.at - before.at;
            if (now.ocean)
                delta = float3(0.f, delta.y, 0.f);
            const bool show = now.drawn != before.drawn;
            for (const auto& [tile, owner] : m_tileOwners)
            {
                if (owner != id)
                    continue;
                const flecs::entity entity(m_world.World(), tile);
                if (!entity.is_alive())
                    continue;
                if (show)
                {
                    if (now.drawn)
                        entity.remove<Inactive>();
                    else
                        entity.add<Inactive>();
                }
                if (any(delta != 0.f) && !now.ocean)
                {
                    // (Grass and trees go straight into the GPU scene's list: their Transforms are
                    // where they were made, not where they show.)
                    if (m_gpuScene && m_gpuScene->ShiftDirect(tile, delta))
                        continue;
                    Transform transform = entity.get<Transform>();
                    transform.position += delta;
                    m_world.SetTransform(entity, transform, true);
                }
            }
            if (now.ocean && delta.y != 0.f)
            {
                for (auto& [tile, offset] : m_oceanTiles)
                    offset.y += delta.y;
                for (const auto& [tile, offset] : m_oceanTiles)
                {
                    const flecs::entity entity(m_world.World(), tile);
                    if (!entity.is_alive())
                        continue;
                    Transform transform = entity.get<Transform>();
                    transform.position.y = offset.y;
                    m_world.SetTransform(entity, transform, true);
                }
            }
            if (show)
                m_world.MarkRenderDirty();   // (the GPU's instance list leaves them out, or takes them back)
        }
    }

    void Viewer::FollowOcean()
    {
        if (m_oceanTiles.empty())
            return;
        const float2 centre = OceanCentreFrom(m_oceanCentre, DetailPosition());
        if (all(centre == m_oceanCentre))
            return;
        // The whole Ocean steps with the camera, a tile at a time: the waves are the world's, so
        // the step doesn't show; only the tiles' transforms change (no upload), as jumps rather
        // than motion, so the denoisers and ReSTIR keep their history.
        m_oceanCentre = centre;
        for (const auto& [id, offset] : m_oceanTiles)
        {
            const flecs::entity tile(m_world.World(), id);
            if (!tile.is_alive())
                continue;
            Transform transform = tile.get<Transform>();
            transform.position = offset + float3(centre.x, 0.f, centre.y);
            m_world.SetTransform(tile, transform, true);
        }
    }

    namespace
    {
        constexpr float kIsometricFov = 1.5f;   // degrees: parallel enough to read as no perspective
    }

    void Viewer::SetIsometric(bool on)
    {
        if (on == m_isometric || Playing())
            return;
        LeaveCameraView();   // (the isometric lens is the view's own)
        m_isometric = on;
        if (on)
        {
            m_fovBeforeIsometric = m_settings.verticalFovDegrees;
            m_camera.SetFieldOfViewKeepingFraming(kIsometricFov);
        }
        else
            m_camera.SetFieldOfViewKeepingFraming(m_fovBeforeIsometric);
        m_settings.verticalFovDegrees = m_camera.verticalFovDegrees;
        // (A jump of the camera: last frame's light is from elsewhere.)
        if (m_lighting)
            m_lighting->ResetHistory();
        if (m_pathTrace)
            m_pathTrace->ResetAccumulation();
        log::info("Scene view: %s.", on ? "isometric (no perspective)" : "perspective");
    }

    float3 Viewer::DetailPosition() const
    {
        if (!m_isometric || Playing())
            return m_camera.Position();
        const float scale = std::tan(radians(kIsometricFov) * 0.5f) / std::tan(radians(m_fovBeforeIsometric) * 0.5f);
        return m_camera.Pivot() - m_camera.Forward() * (m_camera.Distance() * scale);
    }

    void Viewer::PlaceDefaultCamera()
    {
        m_camera.verticalFovDegrees = m_settings.verticalFovDegrees;
        if (m_options.hasCamera)   // (--camera: the same view every run, for measurements)
            m_camera.LookAt(float3(m_options.cameraEye[0], m_options.cameraEye[1], m_options.cameraEye[2]),
                float3(m_options.cameraTarget[0], m_options.cameraTarget[1], m_options.cameraTarget[2]));
        else if (!m_project || m_contentBounds.isempty())
        {
            // Nothing yet: a few metres back from the origin, at eye height, looking forwards (+Z, as
            // objects face: 2026-11-03).
            m_camera.LookAt(float3(0.f, 1.6f, -5.f), float3(0.f, 0.8f, 0.f));
        }
        else
        {
            const box3& bounds = m_contentBounds;
            const float3 center = bounds.center();
            const float radius = max(length(bounds.diagonal()) * 0.5f, 0.1f);
            // Slightly above, looking a little down, far enough to fit everything. Small content
            // (a new project's cube) is seen from at least 6 m back and 1.5 m up, as from eye
            // height, so the sky and the low default sun ahead show too (2026-10-18).
            // (From behind, looking forwards: +Z.)
            m_camera.LookAt(center + float3(0.f, std::max(radius * 0.4f, 1.5f), -std::max(radius * 1.8f, 6.f)), center);
        }
    }

    void Viewer::SetOceanDetail(uint32_t detail)
    {
        detail = std::min(detail, OCEAN_DETAIL_LOW);
        if (detail == m_oceanDetail)
            return;
        m_oceanDetail = detail;
        m_refresh = std::max(m_refresh, Refresh::Everything);   // (the Ocean's tiles made again)
    }

    void Viewer::SetCausticsHalfRays(bool on)
    {
        if (m_caustics)
            m_caustics->SetHalfRays(on);
    }

    bool Viewer::CausticsHalfRays() const
    {
        return m_caustics && m_caustics->HalfRays();
    }

    CameraState Viewer::GetCameraState() const
    {
        return CameraState{ m_camera.Position(), m_camera.Forward(), m_camera.Up() };
    }

    float2 Viewer::ViewportUv() const
    {
        if (!m_viewportTexture)
            return float2(1.f);
        const nvrhi::TextureDesc& desc = m_viewportTexture->getDesc();
        return float2(float(m_viewportSize.x) / float(desc.width), float(m_viewportSize.y) / float(desc.height));
    }

    std::optional<Viewer::PickHit> Viewer::TakePick()
    {
        std::vector<shader::PickResult> results;
        if (!m_pick || !m_pick->Poll(results) || results.empty())
            return std::nullopt;
        return MakeHit(results[0], m_pickOrigin, m_pickDirection, m_pickGpuScene, m_pickContentVersion);
    }

    std::optional<Viewer::SurfaceAnswer> Viewer::TakeSurfaceHits()
    {
        std::vector<shader::PickResult> results;
        if (!m_surfacePick || !m_surfacePick->Poll(results))
            return std::nullopt;
        SurfaceAnswer answer;
        answer.id = m_surfaceId;
        for (size_t i = 0; i < results.size() && i < m_surfaceOrigins.size(); ++i)
            answer.hits.push_back(MakeHit(results[i], m_surfaceOrigins[i], m_surfaceDirections[i], m_surfaceGpuScene, m_surfaceContentVersion));
        return answer;
    }

    void Viewer::ViewportRay(const float2& uv, float3& origin, float3& direction) const
    {
        const CameraState camera = GetCameraState();
        const float aspect = m_viewportSize.x > 0 && m_viewportSize.y > 0 ? float(m_viewportSize.x) / float(m_viewportSize.y) : 16.f / 9.f;
        CameraRay(camera.position, camera.forward, camera.up, m_settings.verticalFovDegrees, aspect, uv, origin, direction);
    }

    Viewer::PickHit Viewer::MakeHit(const shader::PickResult& result, const float3& origin, const float3& direction, GpuScene* tracedIn,
        uint64_t tracedVersion)
    {
        PickHit hit;
        hit.hit = result.hit != 0;
        hit.origin = origin;
        hit.direction = direction;
        hit.distance = result.distance;
        if (hit.hit)
            hit.normal = result.normal;
        // The instance list may have changed since the ray was traced (an edit, a reload): then the
        // index means something else, and the click is treated as hitting nothing selectable.
        const bool sameScene = m_gpuScene.get() == tracedIn && m_gpuScene->ContentVersion() == tracedVersion;
        if (hit.hit && sameScene && result.instanceIndex < m_gpuScene->Data().entities.size())
        {
            flecs::entity entity(m_world.World(), m_gpuScene->Data().entities[result.instanceIndex]);
            // A water or terrain tile stands for its Water or Terrain (water W3, terrain T1): clicking it selects that.
            if (const auto owner = m_tileOwners.find(entity.id()); owner != m_tileOwners.end())
                entity = flecs::entity(m_world.World(), owner->second);
            if (entity.is_alive() && (entity.has<InstanceInfo>() || entity.has<PartOf>()))
            {
                hit.instance = entity;
                // The material slot of the part that was hit (the render mesh's parts, in order).
                if (const StaticMesh* mesh = entity.try_get<StaticMesh>())
                    if (const auto slots = m_meshPartSlots.find(mesh->mesh);
                        slots != m_meshPartSlots.end() && result.geometryIndex < slots->second.size())
                        hit.slot = slots->second[result.geometryIndex];
            }
        }
        return hit;
    }

    void Viewer::SetColliderOutlined(const std::vector<flecs::entity_t>& entities)
    {
        if (entities == m_colliderOutlined)
            return;
        m_colliderOutlined = entities;
        m_colliderOutlineDirty = true;
    }

    void Viewer::SetOutlined(const std::vector<flecs::entity_t>& entities, uint64_t version, uint32_t thickness)
    {
        m_outlineThickness = thickness;
        if (version == m_outlinedVersion)
            return;
        m_outlined = entities;
        m_outlinedVersion = version;
    }

    void Viewer::OpenScene(const std::string& path)
    {
        if (!m_project)
            return;
        log::info("Opening %s", path.c_str());
        m_openScene = path;
        m_switchingScene = true;
        m_refresh = Refresh::Everything;
        // (The editor's: the player has its own loading screen, and a headless run counts frames.)
        m_openStage = m_options.player || m_options.headless ? OpeningStep::None : OpeningStep::Note;
    }

    void Viewer::SetMicromapsOff(bool off)
    {
        if (off == m_micromapsOff)
            return;
        m_micromapsOff = off;
        log::info("Opacity micromaps %s (View > Debug > Measurements)", off ? "off" : "on");
        if (m_sceneLoaded && m_refresh == Refresh::None)
            m_refresh = Refresh::RenderMeshes;   // (the BLASes are built again, with or without them)
    }

    std::string Viewer::CreatePrefabForMesh(const std::string& meshPath)
    {
        if (!m_project)
            return {};
        ProjectContent project(*m_project, *m_assets);
        std::string prefabPath, error;
        if (!project.CreatePrefabFor(meshPath, prefabPath, error))
        {
            log::error("Couldn't make a prefab for %s: %s", meshPath.c_str(), error.c_str());
            return {};
        }
        for (const std::string& message : project.messages)
            log::info("Assets: %s", message.c_str());
        return prefabPath;
    }

    std::string Viewer::CreatePrefabFile(const std::string& folder, const std::string& name, PrefabFileData& data, Guid& guid)
    {
        if (!m_project)
            return {};
        ProjectContent project(*m_project, *m_assets);
        std::string prefabPath, error;
        if (!project.CreatePrefabFile(folder, name, data, prefabPath, guid, error))
        {
            log::error("Couldn't make a prefab from %s: %s", name.c_str(), error.c_str());
            return {};
        }
        for (const std::string& message : project.messages)
            log::info("Assets: %s", message.c_str());
        return prefabPath;
    }

    bool Viewer::ReadPrefabFile(const std::string& path, PrefabFileData& data)
    {
        if (!m_project || !m_assets)
            return false;
        ProjectContent project(*m_project, *m_assets);
        const bool read = project.ReadPrefab(path, data);
        for (const std::string& warning : project.warnings)
            log::warning("Assets: %s", warning.c_str());
        return read;
    }

    bool Viewer::WritePrefabFile(const std::string& path, const PrefabFileData& data)
    {
        if (!m_project)
            return false;
        if (!WriteTextFile(m_project->AssetsFolder() / FromUtf8(path), FormatPrefabFile(data)))
        {
            log::error("Couldn't write Assets/%s (is it read-only, or open in another program?)", path.c_str());
            return false;
        }
        return true;
    }

    size_t Viewer::CountDeletedReferences(const Guid& prefab, const PrefabDeletion& deletion, size_t& files)
    {
        files = 0;
        if (!m_project || !m_assets || !m_document)
            return 0;
        ProjectContent project(*m_project, *m_assets);
        return project.CountDeletedReferences(*m_document, prefab, deletion, m_openScene, files);
    }

    SceneDocument* Viewer::OpenStage()
    {
        if (!m_project || !m_assets)
            return nullptr;
        if (m_stageDocument)
            m_stageDocument->Clear();
        m_stageDocument = std::make_unique<SceneDocument>(m_world);
        m_stageDocument->TagAsStage();
        ProjectContent project(*m_project, *m_assets);
        project.ReloadPrefabs(*m_stageDocument);
        for (const std::string& warning : m_stageDocument->TakeWarnings())
            log::warning("Prefab mode: %s", warning.c_str());
        if (!m_cameraBeforeStage)
            m_cameraBeforeStage = m_camera;
        m_world.SetStageMode(true);
        m_appliedStageLookVersion = 0;   // its render meshes and floor are made at the next frame
        m_frameStage = true;
        return m_stageDocument.get();
    }

    void Viewer::CloseStage()
    {
        if (!m_stageDocument)
            return;
        m_stageDocument->Clear();
        m_stageDocument.reset();
        m_world.SetStageMode(false);
        if (m_cameraBeforeStage)
            m_camera = *m_cameraBeforeStage;
        m_cameraBeforeStage.reset();
        // The floor and light go, and the scene's render meshes are made again (an edit may have
        // changed them) at the next frame.
        m_refresh = std::max(m_refresh, Refresh::RenderMeshes);
    }

    bool Viewer::ReadMaterial(const Guid& material, MaterialAsset& data, std::string& error)
    {
        const AssetRecord* record = m_assets ? m_assets->Find(material) : nullptr;
        if (!record || !m_project)
        {
            error = "no material has GUID " + material.ToString();
            return false;
        }
        return ReadMaterialFile(m_project->AssetsFolder() / FromUtf8(record->path), data, error);
    }

    void Viewer::ResolveSkyMaterial(const Guid& shaderGuid, const Json::Value& settings)
    {
        // The Sky's Shader and the settings it holds (decision 0006); no shader: Sky Atmosphere.
        SkyMaterial& sky = m_skyMaterial;
        const bool sameShader = sky.shaderGuid == shaderGuid;
        sky.shaderGuid = shaderGuid;
        sky.settings = settings;
        sky.assetsVersion = m_assetsVersion;
        sky.shadersVersion = m_shadersVersion;
        sky.dirty = false;
        const uint32_t before = sky.shader;
        const SurfaceBlock beforeBlock = sky.mapBlock;
        sky.shader = SKY_SHADER_NONE;
        sky.animated = false;
        sky.block = {};
        sky.mapBlock = {};
        sky.detail = false;
        SkyMaterialAir(sky.air, nullptr, {});   // (a shader that can't be used: a clear day's atmosphere)
        const Guid wanted = shaderGuid.IsNull() ? kSkyAtmosphereShader : shaderGuid;
        MaterialValues values;
        std::string error;
        if (settings.isObject() && !ReadMaterialValues(settings, values, error))
            log::warning("Sky: its settings can't all be read (%s).", error.c_str());
        if (const int shaderIndex = m_surfaceShaders.IndexOf(wanted);
            shaderIndex < 0 || m_surfaceShaders.Shaders()[size_t(shaderIndex)].header.model != ShadingModel::Sky)
        {
            if (!sameShader && !m_shaderBuild.Running())
                log::warning("Sky: its Shader isn't a Sky shader this project has (Sky Atmosphere, Sky Gradient, or one with "
                             "`model Sky`); the sky is Earth's air.");
        }
        else
        {
            const ShaderHeader& header = m_surfaceShaders.Shaders()[size_t(shaderIndex)].header;
            sky.shader = uint32_t(shaderIndex);
            sky.animated = ShaderMoves(header, values);
            SkyMaterialAir(sky.air, &header, values);   // (its Haze and Ground Color, if it asks for the air)
            // Its textures through the renderer's cache, as the meshes' are (bindless indices).
            sky.block = FillSurfaceBlock(shaderIndex, header, values,
                [&](const ShaderProperty& property, const MaterialValue& value) -> int {
                    if (value.texture.IsNull() || !m_assets)
                        return -1;
                    const AssetRecord* record = m_assets->Find(value.texture);
                    if (!record || record->type != AssetType::Texture)
                        return -1;
                    std::shared_ptr<engine::LoadedTexture> image = m_TextureCache->LoadTextureFromFile(
                        TextureFile(record->path, property.srgb ? TextureUse::Color
                        : property.fallback == TextureFallback::FlatNormal ? TextureUse::Normal : TextureUse::Data),
                        engine::TextureLoadOptions{ engine::SRGBModeFromBool(property.srgb) }, m_CommonPasses.get(), m_commandList);
                    if (!image || !image->texture)
                    {
                        log::warning("Sky: couldn't load texture %s (PNG, TGA and JPG are supported).", record->path.c_str());
                        return -1;
                    }
                    return int(image->bindlessDescriptor.Get());
                });
        }
        if (sky.shader != SKY_SHADER_NONE)
        {
            const ShaderHeader& header = m_surfaceShaders.Shaders()[size_t(sky.shader)].header;
            sky.detail = header.skyDetail;
            sky.mapBlock = SkyMapBlock(header, sky.block);
        }
        // Drawn again when it changed, or its textures were read again (a texture's file changed
        // under the same index); not for every file event (each would restart the reference). Not for
        // a setting only its SkyDetail reads (the stars turning): that isn't in the map.
        if (sky.shader != before || std::memcmp(&sky.mapBlock, &beforeBlock, sizeof(SurfaceBlock)) != 0
            || (sky.texturesReloaded && sky.shader != SKY_SHADER_NONE))
            ++sky.version;
        sky.texturesReloaded = false;
    }

    void Viewer::ResolveCloudMaterial(const Guid& shaderGuid, const Json::Value& settings)
    {
        // The Clouds' Shader and the settings they hold (decision 0006); no shader: Clouds Simple.
        CloudMaterial& clouds = m_cloudMaterial;
        const bool sameShader = clouds.resolved && clouds.shaderGuid == shaderGuid;
        clouds.resolved = true;
        clouds.shaderGuid = shaderGuid;
        clouds.settings = settings;
        clouds.assetsVersion = m_assetsVersion;
        clouds.shadersVersion = m_shadersVersion;
        clouds.dirty = false;
        clouds.shader = CLOUD_SHADER_NONE;
        clouds.animated = false;
        clouds.volumetric = false;
        clouds.coverMap = false;
        clouds.block = {};
        const Guid wanted = shaderGuid.IsNull() ? ComponentOwnShader("Clouds") : shaderGuid;
        MaterialValues values;
        std::string error;
        if (settings.isObject() && !ReadMaterialValues(settings, values, error))
            log::warning("Clouds: their settings can't all be read (%s).", error.c_str());
        const int shaderIndex = m_surfaceShaders.IndexOf(wanted);
        if (shaderIndex < 0 || m_surfaceShaders.Shaders()[size_t(shaderIndex)].header.model != ShadingModel::Clouds)
        {
            if (!sameShader && !m_shaderBuild.Running())
                log::warning("Clouds: their Shader isn't a clouds shader this project has (Clouds Simple, or one with "
                             "`model Clouds`); no clouds.");
            return;
        }
        const ShaderHeader& header = m_surfaceShaders.Shaders()[size_t(shaderIndex)].header;
        clouds.shader = uint32_t(shaderIndex);
        clouds.animated = ShaderMoves(header, values);   // (Wind Speed 0: still clouds, drawn once)
        clouds.volumetric = header.volumetric;
        clouds.coverMap = header.coverMap;
        clouds.block = FillSurfaceBlock(shaderIndex, header, values,
            [&](const ShaderProperty& property, const MaterialValue& value) -> int {
                if (value.texture.IsNull() || !m_assets)
                    return -1;
                const AssetRecord* record = m_assets->Find(value.texture);
                if (!record || record->type != AssetType::Texture)
                    return -1;
                std::shared_ptr<engine::LoadedTexture> image = m_TextureCache->LoadTextureFromFile(
                    TextureFile(record->path, property.srgb ? TextureUse::Color
                        : property.fallback == TextureFallback::FlatNormal ? TextureUse::Normal : TextureUse::Data),
                    engine::TextureLoadOptions{ engine::SRGBModeFromBool(property.srgb) }, m_CommonPasses.get(), m_commandList);
                if (!image || !image->texture)
                {
                    log::warning("Clouds: couldn't load texture %s (PNG, TGA and JPG are supported).", record->path.c_str());
                    return -1;
                }
                return int(image->bindlessDescriptor.Get());
            });
    }

    const Viewer::PostShaderLook& Viewer::ResolvePostShader()
    {
        // The first Post Shader that is on: its shader and the settings it holds (decision 0006). Made
        // again only when one of them, the project's assets or its shaders changed.
        PostShader post;
        size_t on = 0;
        const bool found = ScenePostShader(m_world, post, &on);
        if (on > 1 && !m_warnedPostShaders)
            log::warning("Post Shader: %zu are on; only one counts (switch the others off).", on);
        m_warnedPostShaders = on > 1;
        PostShaderLook& look = m_postShaderLook;
        const Guid wanted = found ? post.shader : Guid();
        const Json::Value settings = found ? post.settings : Json::Value();
        if (look.made && look.shaderGuid == wanted && look.settings == settings && look.assetsVersion == m_assetsVersion
            && look.shadersVersion == m_shadersVersion)
            return look;
        const bool sameShader = look.made && look.shaderGuid == wanted;
        look.made = true;
        look.shaderGuid = wanted;
        look.settings = settings;
        look.assetsVersion = m_assetsVersion;
        look.shadersVersion = m_shadersVersion;
        look.shader = -1;
        look.block = {};
        if (wanted.IsNull())
            return look;   // (none chosen: the picture as it is)
        const int shaderIndex = m_surfaceShaders.IndexOf(wanted);
        if (shaderIndex < 0 || m_surfaceShaders.Shaders()[size_t(shaderIndex)].header.model != ShadingModel::Post)
        {
            if (!sameShader && !m_shaderBuild.Running())
                log::warning("Post Shader: its Shader isn't a post shader this project has (one with `model Post`); nothing drawn.");
            return look;
        }
        FillShaderLook(look, shaderIndex, settings, "Post Shader");
        return look;
    }

    void Viewer::FillShaderLook(PostShaderLook& look, int shaderIndex, const Json::Value& settings, const char* what)
    {
        MaterialValues values;
        std::string error;
        if (settings.isObject() && !ReadMaterialValues(settings, values, error))
            log::warning("%s: its settings can't all be read (%s).", what, error.c_str());
        const ShaderHeader& header = m_surfaceShaders.Shaders()[size_t(shaderIndex)].header;
        look.shader = shaderIndex;
        look.block = FillSurfaceBlock(shaderIndex, header, values,
            [&](const ShaderProperty& property, const MaterialValue& value) -> int {
                if (value.texture.IsNull() || !m_assets)
                    return -1;
                const AssetRecord* record = m_assets->Find(value.texture);
                if (!record || record->type != AssetType::Texture)
                    return -1;
                std::shared_ptr<engine::LoadedTexture> image = m_TextureCache->LoadTextureFromFile(
                    TextureFile(record->path, property.srgb ? TextureUse::Color
                        : property.fallback == TextureFallback::FlatNormal ? TextureUse::Normal : TextureUse::Data),
                    engine::TextureLoadOptions{ engine::SRGBModeFromBool(property.srgb) }, m_CommonPasses.get(), m_commandList);
                if (!image || !image->texture)
                {
                    log::warning("%s: couldn't load texture %s (PNG, TGA and JPG are supported).", what, record->path.c_str());
                    return -1;
                }
                return int(image->bindlessDescriptor.Get());
            });
    }

    void Viewer::RunComputePasses(uint32_t renderWidth, uint32_t renderHeight, uint32_t outputWidth, uint32_t outputHeight,
        const float3& camera, float time, float deltaTime, const SurfaceBlock& engine)
    {
        // Every Compute Pass that is on and drawn, lowest entity first (the order they were made in), with
        // a Compute shader of the project's; each one's block made again only when its settings, the
        // project's assets or its shaders changed.
        std::vector<ComputeRun> runs;
        std::vector<std::pair<flecs::entity_t, bool>> seen;
        m_world.World().each([&](flecs::entity entity, const ComputePass& pass) {
            if (!pass.present || !m_world.InCurrentStage(entity) || pass.shader.IsNull())
                return;
            PostShaderLook& look = m_computeLooks[entity.id()];
            if (!look.made || look.shaderGuid != pass.shader || look.settings != pass.settings || look.assetsVersion != m_assetsVersion
                || look.shadersVersion != m_shadersVersion)
            {
                const bool sameShader = look.made && look.shaderGuid == pass.shader;
                look.made = true;
                look.shaderGuid = pass.shader;
                look.settings = pass.settings;
                look.assetsVersion = m_assetsVersion;
                look.shadersVersion = m_shadersVersion;
                look.shader = -1;
                look.block = {};
                const int index = m_surfaceShaders.IndexOf(pass.shader);
                if (index < 0 || m_surfaceShaders.Shaders()[size_t(index)].header.model != ShadingModel::Compute)
                {
                    if (!sameShader && !m_shaderBuild.Running())
                        log::warning("Compute Pass: its Shader isn't a compute shader this project has (one with `model Compute`); nothing runs.");
                }
                else
                    FillShaderLook(look, index, pass.settings, "Compute Pass");
            }
            if (look.shader < 0)
                return;
            ComputeRun run;
            run.key = entity.id();
            run.on = pass.enabled && SceneWorld::ActiveInHierarchy(entity);   // (off: what it made is kept)
            run.keepOnSettings = Playing();
            run.shader = look.shader;
            run.settings = look.block;
            run.stage = pass.when == ComputePass::When::BeforePost ? ComputeStage::BeforePost
                : pass.when == ComputePass::When::AfterPost        ? ComputeStage::AfterPost
                                                                   : ComputeStage::BeforeRendering;
            if (const WorldTransform* world = entity.try_get<WorldTransform>())
                run.position = world->value.m_translation;
            runs.push_back(run);
        });
        std::sort(runs.begin(), runs.end(), [](const ComputeRun& a, const ComputeRun& b) { return a.key < b.key; });
        for (auto it = m_computeLooks.begin(); it != m_computeLooks.end();)
        {
            const bool named = std::any_of(runs.begin(), runs.end(), [&](const ComputeRun& r) { return r.key == it->first; });
            it = named || it->second.shader < 0 ? std::next(it) : m_computeLooks.erase(it);
        }
        m_computeRuns = runs;
        m_computeTime = time;
        m_computeDeltaTime = deltaTime;
        m_computeEngine = engine;
        if (!m_computePasses)
            return;
        const std::vector<SurfaceShader>& shaders = m_surfaceShaders.Shaders();
        m_computePasses->Prepare(m_commandList, shaders, runs, renderWidth, renderHeight, outputWidth, outputHeight);
        m_computeBlock = m_computePasses->ComputeBlock(shaders);
        if (m_surfaces.buffer)
            m_commandList->writeBuffer(m_surfaces.buffer, m_computeBlock.data(), sizeof(m_computeBlock), kComputeBlockOffset);
        if (m_postShader)
            m_postShader->SetComputeBlock(m_computeBlock);
        if (m_sky)
            m_sky->SetComputeBlock(m_computeBlock);
        if (m_filmHeld)
            return;   // (a film's moment drawn again: they've run for it)
        // (The scene as last frame built it: this frame's TLAS is built after.)
        ComputeFrame frame;
        frame.stage = ComputeStage::BeforeRendering;
        frame.camera = camera;
        frame.screenWidth = renderWidth;
        frame.screenHeight = renderHeight;
        RunComputeStage(frame);
    }

    nvrhi::IBuffer* Viewer::ComputeObjects()
    {
        // (Made again only when instances are added, removed or hung under something else: the list's version.)
        if (m_computeObjects && m_computeObjectsScene == m_gpuScene.get() && m_computeObjectsVersion == m_gpuScene->ContentVersion())
            return m_computeObjects;
        const std::vector<flecs::entity_t>& entities = m_gpuScene->Data().entities;
        constexpr uint32_t kNothing = UINT32_MAX;
        std::vector<std::array<uint32_t, 2>> objects(entities.size(), std::array<uint32_t, 2>{ 0u, kNothing });
        std::unordered_map<flecs::entity_t, uint32_t> above;   // what things hang under, once each, after the instances
        for (size_t i = 0; i < entities.size(); ++i)
        {
            flecs::entity entity(m_world.World(), entities[i]);
            // (A water or terrain tile, grass: its Water's or Terrain's object.)
            if (const auto owner = m_tileOwners.find(entities[i]); owner != m_tileOwners.end())
                entity = flecs::entity(m_world.World(), owner->second);
            if (!entity || !entity.is_alive())
                continue;
            objects[i][0] = uint32_t(entity.id());   // (its low half: Object::ShaderId)
            size_t from = i;
            while ((entity = SceneWorld::ParentOf(entity)) && entity.is_alive())
            {
                const auto [found, added] = above.try_emplace(entity.id(), uint32_t(objects.size()));
                objects[from][1] = found->second;
                if (!added)
                    break;   // (and so everything above it)
                from = objects.size();
                objects.push_back({ uint32_t(entity.id()), kNothing });
            }
        }
        m_computeObjects = m_computePasses->SetObjects(m_commandList, objects);
        m_computeObjectsScene = m_gpuScene.get();
        m_computeObjectsVersion = m_gpuScene->ContentVersion();
        return m_computeObjects;
    }

    void Viewer::RunComputeStage(ComputeFrame frame)
    {
        if (!m_computePasses || m_settings.testNoComputePasses || !ComputePasses::AnyAt(m_computeRuns, frame.stage))
            return;
        if (m_gpuScene && m_scene && ComputePasses::AnyTraces(m_surfaceShaders.Shaders(), m_computeRuns))
        {
            frame.tlas = m_gpuScene->GetTlas();
            frame.instances = m_gpuScene->GetInstanceBuffer();
            frame.geometry = m_scene->GetGeometryBuffer();
            frame.objects = ComputeObjects();
        }
        m_computePasses->Run(m_commandList, m_surfaceShaders.Shaders(), m_computeRuns, frame, m_computeTime, m_computeDeltaTime,
            m_computeEngine, m_computeBlock, m_descriptorTable->GetDescriptorTable(), m_profiler.get());
    }

    const Viewer::PostShaderLook& Viewer::ResolveFogShader(const HeightFog* fog)
    {
        // As a Post Shader's: made again only when the fog's shader or settings, the project's assets or its
        // shaders changed. (None: the even fog.)
        PostShaderLook& look = m_fogLook;
        const Guid wanted = fog ? fog->shader : Guid();
        if (wanted.IsNull())
        {
            look = PostShaderLook{};
            return look;
        }
        if (look.made && look.shaderGuid == wanted && look.settings == fog->settings && look.assetsVersion == m_assetsVersion
            && look.shadersVersion == m_shadersVersion)
            return look;
        const bool sameShader = look.made && look.shaderGuid == wanted;
        look.made = true;
        look.shaderGuid = wanted;
        look.settings = fog->settings;
        look.assetsVersion = m_assetsVersion;
        look.shadersVersion = m_shadersVersion;
        look.shader = -1;
        look.block = {};
        const int index = m_surfaceShaders.IndexOf(wanted);
        if (index < 0 || m_surfaceShaders.Shaders()[size_t(index)].header.model != ShadingModel::Volume)
        {
            if (!sameShader && !m_shaderBuild.Running())
                log::warning("Fog: its Shader isn't a volume shader this project has (Mist, or one with `model Volume`); the fog is even.");
            return look;
        }
        FillShaderLook(look, index, fog->settings, "Fog");
        return look;
    }

    void Viewer::UpdateVolumes(const CameraState& camera, const SurfaceBlock& engine)
    {
        m_settings.volumeCount = 0;
        if (!m_volumes)
            return;
        // Those drawn this frame (the ones in view first), each with its shader and settings: made again only when they, the
        // project's assets or its shaders changed.
        const float aspect = m_stats.height > 0 ? float(m_stats.width) / float(m_stats.height) : 1.f;
        const float tanHalf = std::tan(radians(m_settings.verticalFovDegrees) * 0.5f);
        size_t all = 0;
        std::vector<VolumeSeen> volumes;
        if (!m_settings.testNoVolumes)
            volumes = SceneVolumes(m_world, camera.position, normalize(camera.forward), std::atan(tanHalf * std::sqrt(1.f + aspect * aspect)), VOLUMES_MOST, &all);
        if (all > VOLUMES_MOST && !m_warnedVolumes)
            log::info("Volumes: %zu are near enough to show; the %u nearest in view are drawn (each one's Max Distance keeps far ones out).", all, unsigned(VOLUMES_MOST));
        m_warnedVolumes = all > VOLUMES_MOST;
        std::vector<VolumePass::Look> looks;
        std::unordered_map<uint64_t, PostShaderLook> kept;
        for (const VolumeSeen& volume : volumes)
        {
            PostShaderLook look;
            if (const auto known = m_volumeLooks.find(volume.entity); known != m_volumeLooks.end())
                look = std::move(known->second);
            if (!look.made || look.shaderGuid != volume.shader || look.settings != volume.settings || look.assetsVersion != m_assetsVersion
                || look.shadersVersion != m_shadersVersion)
            {
                const bool sameShader = look.made && look.shaderGuid == volume.shader;
                look.made = true;
                look.shaderGuid = volume.shader;
                look.settings = volume.settings;
                look.assetsVersion = m_assetsVersion;
                look.shadersVersion = m_shadersVersion;
                look.shader = -1;
                look.block = {};
                if (!volume.shader.IsNull())
                {
                    const int index = m_surfaceShaders.IndexOf(volume.shader);
                    if (index >= 0 && m_surfaceShaders.Shaders()[size_t(index)].header.model == ShadingModel::Volume)
                        FillShaderLook(look, index, volume.settings, "Volume");
                    else if (!sameShader && !m_shaderBuild.Running())
                        log::warning("Volume: its Shader isn't a volume shader this project has (Mist, or one with `model Volume`); the box is filled evenly.");
                }
            }
            VolumePass::Look one;
            one.block = look.block;
            if (look.shader >= 0)
            {
                const ShaderHeader& header = m_surfaceShaders.Shaders()[size_t(look.shader)].header;
                one.animated = header.animated || header.volumeMoves;
                one.glows = header.volumeGlows;
            }
            else
                one.block[0] = UINT32_MAX;   // (no shader's number: the box as it is)
            looks.push_back(one);
            kept.emplace(volume.entity, std::move(look));
        }
        m_volumeLooks = std::move(kept);
        const bool drawn = m_volumes->Update(m_commandList, volumes, looks, engine, m_computeBlock, !m_computeRuns.empty(), m_options.headless || Recording(),
            m_descriptorTable->GetDescriptorTable(), m_profiler.get());
        m_settings.volumeCount = drawn ? m_volumes->Count() : 0u;
        m_settings.volumeBoxes = m_volumes->Boxes();
        m_settings.volumeShape = m_volumes->Shape();
        m_settings.volumeGlow = m_volumes->Glow();
        m_settings.volumeMost = m_volumes->Most();
        m_settings.volumesVersion = m_volumes->Version();
        if (drawn && m_mode != RenderMode::Reference)
        {
            // (Lit by the fog's grid: a fog of no thickness, out to the farthest of them, where the scene has none, as for particles.)
            constexpr float kVolumeLightReach = 150.f;
            m_volumeReach = SteadyParticleReach(std::min(VolumesReach(volumes, camera.position), kVolumeLightReach), m_volumeReach);
            m_settings.fog = FogForParticles(m_settings.fog, std::min(m_volumeReach, kVolumeLightReach));
        }
    }

    const Viewer::PostShaderLook& Viewer::ResolveSurfaceEffect()
    {
        // The first Surface Effect that is on: its shader and the settings it holds (decision 0006). Made
        // again only when one of them, the project's assets or its shaders changed.
        SurfaceEffect post;
        size_t on = 0;
        const bool found = SceneSurfaceEffect(m_world, post, &on);
        if (on > 1 && !m_warnedSurfaceEffects)
            log::warning("Surface Effect: %zu are on; only one counts (switch the others off).", on);
        m_warnedSurfaceEffects = on > 1;
        PostShaderLook& look = m_surfaceEffectLook;
        // (None picked: the library's Weather, as a Clouds component's is Clouds Simple.)
        const Guid wanted = !found ? Guid() : post.shader.IsNull() ? ComponentOwnShader("SurfaceEffect") : post.shader;
        const Json::Value settings = found ? post.settings : Json::Value();
        if (look.made && look.shaderGuid == wanted && look.settings == settings && look.assetsVersion == m_assetsVersion
            && look.shadersVersion == m_shadersVersion)
            return look;
        const bool sameShader = look.made && look.shaderGuid == wanted;
        look.made = true;
        look.shaderGuid = wanted;
        look.settings = settings;
        look.assetsVersion = m_assetsVersion;
        look.shadersVersion = m_shadersVersion;
        look.shader = -1;
        look.block = {};
        if (wanted.IsNull())
            return look;   // (none chosen: surfaces as they are)
        const int shaderIndex = m_surfaceShaders.IndexOf(wanted);
        if (shaderIndex < 0 || m_surfaceShaders.Shaders()[size_t(shaderIndex)].header.model != ShadingModel::SurfaceEffect)
        {
            if (!sameShader && !m_shaderBuild.Running())
                log::warning("Surface Effect: its Shader isn't a surface effect shader this project has (Weather, or one with `model SurfaceEffect`); surfaces are left as they are.");
            return look;
        }
        MaterialValues values;
        std::string error;
        if (settings.isObject() && !ReadMaterialValues(settings, values, error))
            log::warning("Surface Effect: its settings can't all be read (%s).", error.c_str());
        const ShaderHeader& header = m_surfaceShaders.Shaders()[size_t(shaderIndex)].header;
        look.shader = shaderIndex;
        look.block = FillSurfaceBlock(shaderIndex, header, values,
            [&](const ShaderProperty& property, const MaterialValue& value) -> int {
                if (value.texture.IsNull() || !m_assets)
                    return -1;
                const AssetRecord* record = m_assets->Find(value.texture);
                if (!record || record->type != AssetType::Texture)
                    return -1;
                std::shared_ptr<engine::LoadedTexture> image = m_TextureCache->LoadTextureFromFile(
                    TextureFile(record->path, property.srgb ? TextureUse::Color
                        : property.fallback == TextureFallback::FlatNormal ? TextureUse::Normal : TextureUse::Data),
                    engine::TextureLoadOptions{ engine::SRGBModeFromBool(property.srgb) }, m_CommonPasses.get(), m_commandList);
                if (!image || !image->texture)
                {
                    log::warning("Surface Effect: couldn't load texture %s (PNG, TGA and JPG are supported).", record->path.c_str());
                    return -1;
                }
                return int(image->bindlessDescriptor.Get());
            });
        return look;
    }

    const Viewer::ParticleLook& Viewer::ResolveParticleLook(uint64_t entity, const Guid& shaderGuid, const Json::Value& settings)
    {
        // The emitter's Shader and the settings it holds (decision 0006); no shader: Particles Sharp.
        // Made again only when one of them, the project's assets or its shaders changed.
        ParticleLook& look = m_particleLooks[entity];
        if (look.made && look.shaderGuid == shaderGuid && look.settings == settings && look.assetsVersion == m_assetsVersion
            && look.shadersVersion == m_shadersVersion)
            return look;
        look.made = true;
        look.shaderGuid = shaderGuid;
        look.settings = settings;
        look.assetsVersion = m_assetsVersion;
        look.shadersVersion = m_shadersVersion;
        look.ok = false;
        look.block = {};
        const Guid wanted = shaderGuid.IsNull() ? ComponentOwnShader("ParticleEmitter") : shaderGuid;
        MaterialValues values;
        std::string error;
        if (settings.isObject() && !ReadMaterialValues(settings, values, error))
            log::warning("Particle Emitter: its settings can't all be read (%s).", error.c_str());
        const int shaderIndex = m_surfaceShaders.IndexOf(wanted);
        if (shaderIndex < 0 || m_surfaceShaders.Shaders()[size_t(shaderIndex)].header.model != ShadingModel::Particles)
        {
            if (!m_shaderBuild.Running())
                log::warning("Particle Emitter: its Shader isn't a particles shader this project has (Particles Sharp, or one "
                             "with `model Particles`); it gives off nothing.");
            return look;
        }
        const ShaderHeader& header = m_surfaceShaders.Shaders()[size_t(shaderIndex)].header;
        look.ok = true;
        look.lit = ParticlesLit(header, values);
        look.soft = header.soft;
        look.solid = header.solid;
        look.shader = uint32_t(shaderIndex);
        // Its textures (P5: flipbooks), loaded into the bindless table as the clouds' are.
        look.block = FillSurfaceBlock(shaderIndex, header, values,
            [&](const ShaderProperty& property, const MaterialValue& value) -> int {
                if (value.texture.IsNull() || !m_assets)
                    return -1;
                const AssetRecord* record = m_assets->Find(value.texture);
                if (!record || record->type != AssetType::Texture)
                    return -1;
                std::shared_ptr<engine::LoadedTexture> image = m_TextureCache->LoadTextureFromFile(
                    TextureFile(record->path, property.srgb ? TextureUse::Color : TextureUse::Data),
                    engine::TextureLoadOptions{ engine::SRGBModeFromBool(property.srgb) }, m_CommonPasses.get(), m_commandList);
                if (!image || !image->texture)
                {
                    log::warning("Particle Emitter: couldn't load texture %s (PNG, TGA and JPG are supported).", record->path.c_str());
                    return -1;
                }
                return int(image->bindlessDescriptor.Get());
            });
        return look;
    }

    void Viewer::AddParticleLights(const std::vector<EmitterSeen>& running, const ParticlePlan& plan)
    {
        // Glowing particles as lights (P2b): each emitter whose Lights aren't None gets places at the
        // end of the light list (after the Point and Spot lights), which its particles fill on the GPU
        // each frame. The places are matched between lists by entity and number, so lights keep
        // their history while the set stays the same.
        if (m_particles->ChunkCount() == 0)
            return;
        constexpr uint32_t kMostParticleLights = 4096;   // (in all: a light list past this would only slow every pass)
        std::unordered_map<uint64_t, const EmitterSeen*> byEntity;
        for (const EmitterSeen& emitter : running)
            byEntity[emitter.entity] = &emitter;
        std::vector<shader::ParticleLightEmitter> list;
        uint32_t count = 0;
        for (size_t i = 0; i < plan.emitters.size(); ++i)
        {
            const auto found = byEntity.find(plan.entities[i]);
            if (found == byEntity.end() || found->second->settings.lights == ParticleEmitter::Lights::None)
                continue;
            const ParticleEmitter& settings = found->second->settings;
            const shader::ParticleEmitterData& data = plan.emitters[i];
            const bool each = settings.lights == ParticleEmitter::Lights::Each;
            const uint32_t lights = each ? std::clamp(settings.maxLights, 1u, data.capacity) : 1u;
            if (count + lights > kMostParticleLights)
            {
                if (!m_particleWarned)
                    log::warning("Particles: more than %u particle lights wanted; the rest of the emitters light nothing "
                                 "(lower their Max Lights, or use One for the Emitter).", kMostParticleLights);
                m_particleWarned = true;
                break;
            }
            shader::ParticleLightEmitter e = Zeroed<shader::ParticleLightEmitter>();
            e.first = data.first;
            e.capacity = data.capacity;
            e.mode = each ? PARTICLE_LIGHTS_EACH : PARTICLE_LIGHTS_ONE;
            e.light = count;
            e.lightCount = lights;
            e.stride = each ? (data.capacity + lights - 1) / lights : 1u;
            e.strength = std::max(settings.lightStrength, 0.f) * float(e.stride);
            list.push_back(e);
            AddGlowLights(plan.entities[i], lights, 0xF0000000u);
            count += lights;
        }
        m_particles->SetLights(std::move(list));
        if (count == 0)
            return;
        ParticlePass* particles = m_particles.get();
        m_settings.glowLights.push_back({ "Particles (lights)", count, [particles](nvrhi::ICommandList* commandList, nvrhi::IBuffer* lights, uint32_t first) {
            particles->WriteLights(commandList, lights, first);
        } });
    }

    void Viewer::AddGlowLights(uint64_t entity, uint32_t count, uint32_t part)
    {
        for (size_t l = m_settings.localLightParts.size(); l < m_settings.localLights.size(); ++l)
            m_settings.localLightParts.push_back(m_settings.localLights[l].edge2.x >= -1.f ? 0xFFFFFFFEu : 0xFFFFFFFFu);
        for (uint32_t k = 0; k < count; ++k)
        {
            m_settings.localLights.push_back(Zeroed<shader::TriangleLight>());
            m_settings.localLightEntities.push_back(entity);
            m_settings.localLightParts.push_back(part + k);
        }
    }

    void Viewer::AddVolumeLights()
    {
        // (The Reference renderer meets the glow itself along its paths: lights as well would count it twice.)
        if (!m_volumes || m_settings.volumeCount == 0 || m_mode == RenderMode::Reference || m_volumes->GlowLights().empty())
            return;
        uint32_t count = 0;
        for (const VolumePass::Lights& lights : m_volumes->GlowLights())
        {
            AddGlowLights(lights.entity, lights.count, 0xE0000000u);
            count += lights.count;
        }
        VolumePass* volumes = m_volumes.get();
        m_settings.glowLights.push_back({ "Volumes (lights)", count, [volumes](nvrhi::ICommandList* commandList, nvrhi::IBuffer* buffer, uint32_t first) {
            volumes->WriteLights(commandList, buffer, first);
        } });
    }

    void Viewer::SimulateParticles(const float3& camera, float dt, float time, const SurfaceBlock& engineBlock, const float3& windDirection,
        float windStrength, float gustStrength, float windTurbulence)
    {
        const std::vector<EmitterSeen> seen = SceneEmitters(m_world);
        if (seen.empty())
        {
            m_particleBook.Clear();
            m_particleLooks.clear();
            m_particles->Forget();
            return;
        }
        // (Looks of emitters gone from the scene: forgotten.)
        if (m_particleLooks.size() > seen.size() * 2 + 16)
        {
            std::unordered_set<uint64_t> present;
            for (const EmitterSeen& emitter : seen)
                present.insert(emitter.entity);
            for (auto it = m_particleLooks.begin(); it != m_particleLooks.end();)
                it = present.count(it->first) ? std::next(it) : m_particleLooks.erase(it);
        }
        // Emitters without a particles shader give off nothing: left out before the pool is planned.
        std::vector<EmitterSeen> running;
        running.reserve(seen.size());
        for (const EmitterSeen& emitter : seen)
        {
            const ParticleLook& look = ResolveParticleLook(emitter.entity, emitter.settings.shader, emitter.settings.settings);
            if (!look.ok)
                continue;
            // A solid shader's (P4): copies of its Prefab's mesh, so none without one (or without
            // the pass that places them).
            if (look.solid && (!m_particles->SolidReady() || !m_particleMeshes.count(emitter.entity)))
                continue;
            running.push_back(emitter);
            if (look.solid)
                running.back().most = PARTICLE_MAX_SOLID;
        }
        ParticlePlan plan = m_particleBook.Update(running, camera, dt);
        // (Game code's bursts asked for, P5: given off now, or lost where the emitter isn't simulated.)
        m_world.World().each([](ParticleEmitter& emitter) { emitter.pendingBurst = 0; });
        if (plan.leftOut > 0 && !m_particleWarned)
        {
            log::warning("Particles: %zu emitters didn't fit in the particle pool (%u particles at once) and aren't drawn; "
                         "lower their Rate or Lifetime, or their Max Distance.", plan.leftOut, PARTICLE_POOL);
            m_particleWarned = true;
        }
        std::vector<SurfaceBlock> blocks = LeadingSurfaceBlocks(engineBlock, m_computeBlock);   // (then an emitter's each, below)
        // Lit particles (P2a) and smoke (P3): the fog's grid lights where they are (and holds the smoke),
        // out to the farthest such emitter's reach (a fog of no thickness when the scene has none; never
        // past kParticleLightReach).
        float litReach = 0.f;
        bool smoke = false;
        std::vector<ParticleBox> smokeBoxes;   // (P3: the smoke's volume covers them)
        std::vector<GpuScene::SolidGroup> solidGroups;
        const float3 wind = StrongestWind(windDirection, windStrength, gustStrength, windTurbulence);
        for (size_t i = 0; i < plan.emitters.size(); ++i)
        {
            const ParticleLook& look = m_particleLooks[plan.entities[i]];
            plan.emitters[i].shader = look.shader;
            plan.emitters[i].kind = look.solid ? PARTICLE_KIND_SOLID : look.soft ? PARTICLE_KIND_SOFT : PARTICLE_KIND_SHARP;
            if (look.solid)
            {
                // (Its slots in the GPU scene: instances of its mesh, P4.)
                GpuScene::SolidGroup group;
                group.entity = plan.entities[i];
                group.mesh = m_particleMeshes[plan.entities[i]];
                group.capacity = plan.emitters[i].capacity;
                group.first = plan.emitters[i].first;
                solidGroups.push_back(group);
                // Its collision size (P4b): half its mesh's extents' mean, at scale 1.
                const donut::math::box3 bounds = group.mesh < m_meshes.Table().size() ? m_meshes.Info(group.mesh).objectSpaceBounds : donut::math::box3::empty();
                const float3 extent = bounds.isempty() ? float3(0.1f) : bounds.diagonal();
                plan.emitters[i].collisionRadius = (extent.x + extent.y + extent.z) / 6.f;
            }
            blocks.push_back(look.block);
            smoke = smoke || look.soft;
            if (look.lit || look.soft)
            {
                // (How far they can get: followed through their lifetime, with the wind and without.)
                const ParticleBox box = ParticleBounds(plan.emitters[i], wind);
                const float3 farthest = max(abs(box.low - camera), abs(box.high - camera));
                litReach = std::max(litReach, length(farthest));
                if (look.soft)
                    smokeBoxes.push_back(box);
            }
        }
        // (Solid particles collide with the scene as last frame built it, P4b: this frame's comes after.)
        ParticlePass::CollisionScene collisionScene;
        if (m_gpuScene && m_scene && !m_solidParticlesOff)
        {
            collisionScene.tlas = m_gpuScene->GetTlas();
            collisionScene.instances = m_gpuScene->GetInstanceBuffer();
            collisionScene.geometry = m_scene->GetGeometryBuffer();
        }
        m_particles->Simulate(m_commandList, plan, blocks, dt, time, collisionScene, m_descriptorTable->GetDescriptorTable(), m_profiler.get());
        if (!solidGroups.empty() && !m_solidParticlesOff && m_gpuScene)
        {
            ParticlePass* particles = m_particles.get();
            Profiler* profiler = m_profiler.get();
            m_gpuScene->SetSolidParticles(std::move(solidGroups),
                [particles, profiler](nvrhi::ICommandList* commandList, const std::vector<shader::SolidParticleEmitter>& emitters,
                    nvrhi::IBuffer* instances, nvrhi::IBuffer* tlasInstances) {
                    particles->WriteSolidInstances(commandList, emitters, instances, tlasInstances, profiler);
                });
        }
        AddParticleLights(running, plan);
        // Sharp particles in mirrors and through glass and water (P6): their shapes for those rays.
        const bool sharp = std::any_of(plan.emitters.begin(), plan.emitters.end(),
            [](const shader::ParticleEmitterData& e) { return e.kind == PARTICLE_KIND_SHARP; });
        // (The Reference renderer's: every sharp particle, seen from the camera too, P5d.)
        const bool reference = m_mode == RenderMode::Reference;
        m_particles->BuildShapes(m_commandList, sharp && (reference || !m_particleMirrorsOff), reference, m_profiler.get());
        m_settings.testNoSmokeInMirrors = m_particleMirrorsOff;   // (smoke in mirrors too: the same measurement)
        if (nvrhi::rt::IAccelStruct* shapes = m_particles->Shapes())
        {
            m_settings.particleShapes = shapes;
            m_settings.particlePool = m_particles->Pool();
            m_settings.particleChunks = m_particles->Chunks();
        }
        if (litReach > 0.f && m_particles->ChunkCount() > 0)
        {
            constexpr float kParticleLightReach = 150.f;   // (beyond: the sun and sky without shadows)
            if (!reference)   // (the fog's grid: real time only; the Reference takes the smoke's volume alone, P5d)
            {
                // (Steady as the camera moves: a reach that changed each frame moved the grid's slices,
                // and its light's history never held.)
                m_particleReach = SteadyParticleReach(std::min(litReach, kParticleLightReach), m_particleReach);
                m_settings.fog = FogForParticles(m_settings.fog, std::min(m_particleReach, kParticleLightReach));
            }
            m_settings.particlePool = m_particles->Pool();
            m_settings.particleChunks = m_particles->Chunks();
            m_settings.particleChunkCount = m_particles->ChunkCount();
            const SmokeVolume volume = smoke
                ? SmokeVolumeFor(smokeBoxes, camera, kParticleLightReach, FOG_SMOKE_CELLS)
                : SmokeVolume();
            m_settings.particleSmoke = volume.cells > 0;
            m_settings.particleSmokeOrigin = volume.origin;
            m_settings.particleSmokeCells = volume.cells;
            m_settings.particleSmokeCell = volume.cell;
        }
    }

    bool Viewer::WriteMaterial(const Guid& material, const MaterialAsset& data)
    {
        const AssetRecord* record = m_assets ? m_assets->Find(material) : nullptr;
        if (!record || !m_project)
        {
            log::error("Couldn't save the material: no material has GUID %s (deleted?)", material.ToString().c_str());
            return false;
        }
        std::string error;
        if (!WriteMaterialFile(m_project->AssetsFolder() / FromUtf8(record->path), data, error))
        {
            log::error("Couldn't save %s: %s (is it read-only, or open in another program?)", record->path.c_str(), error.c_str());
            return false;
        }
        // The scene updates at the next frame (render meshes read material files as they are); the
        // asset database sees the change at its next look, without a Console line. Not listed now:
        // that scans the whole Assets folder, too much for every step of a drag.
        m_ownWrites.insert(record->path);
        // A colour or a number: written into the GPU's copy at once (a drag doesn't restart the
        // lighting's history each step: 2026-10-14). Anything else updates the scene.
        if (m_refresh == Refresh::None && UpdateMaterialInPlace(record->path, data))
            return true;
        RequestQuietRefresh();
        return true;
    }

    bool Viewer::UpdateMaterialInPlace(const std::string& asset, const MaterialAsset& data)
    {
        if (!m_scene || !m_surfaces.buffer || !m_gpuScene)
            return false;
        const int shaderIndex = MeshShaderIndex(m_surfaceShaders, data.shader);   // (a Sky shader on a mesh: Standard)
        if (shaderIndex < 0)
            return false;
        const ShaderHeader& header = m_surfaceShaders.Shaders()[size_t(shaderIndex)].header;

        // Every use of the material first, so nothing is half changed when one can't be done.
        std::vector<std::pair<PlacedMaterial*, SurfaceBlock>> updates;
        for (PlacedMaterial& placed : m_surfaces.materials)
        {
            if (placed.asset != asset)
                continue;
            if (placed.number >= m_surfaces.blocks.size() || placed.shaderIndex != shaderIndex)
                return false;
            // Opaque or Cutout decides the BLAS: switching needs the full update; Alpha Clip doesn't.
            const bool cutout = data.surface == SurfaceType::Cutout && header.cutout;
            if (cutout != placed.cutout)
                return false;
            // Copies decide how many bent meshes there are (Deform D3): a change needs the full update too.
            if (header.deform && std::clamp(data.copies, 1, kMaxDeformCopies) != placed.copies)
                return false;
            if (header.deform && data.perInstance != placed.perInstance)   // (D5: as many copies as instances)
                return false;
            SurfaceBlock block = m_surfaces.blocks[placed.number];
            if (!UpdateBlockInPlace(shaderIndex, header, placed.values, data.values, block))
                return false;
            const float clip = header.model == ShadingModel::Decal ? DecalAlphaClip(data.surface, data.alphaClip)
                             : cutout ? std::clamp(data.alphaClip, 0.f, 1.f) : 0.f;
            std::memcpy(&block[1], &clip, sizeof(float));
            if (data.ignoreSurfaceEffect && header.model != ShadingModel::Decal)
                block[1] |= kSurfaceIgnoresEffectBit;   // (the Alpha Clip's sign: SurfaceShaders.h)
            // Its opacity micromaps (P4) were baked with the Alpha Clip it was drawn with: the new one
            // shows at once where the material is asked, and everywhere once they're baked again,
            // after the change has held for a moment.
            if (cutout && clip != placed.alphaClip
                && std::any_of(m_surfaces.micromaps.begin(), m_surfaces.micromaps.end(), [&](const MicromapUpload& m) {
                       return m.material && m.material->materialID == int(placed.number); }))
            {
                m_micromapClipPending = true;
                m_micromapClipSettle = 0.f;
            }
            updates.push_back({ &placed, block });
        }
        if (updates.empty())
            return false;   // (not drawn here: the usual update finds out what uses it)

        nvrhi::CommandListHandle commandList = GetDevice()->createCommandList();
        commandList->open();
        bool lights = false;
        for (auto& [placed, block] : updates)
        {
            m_surfaces.blocks[placed->number] = block;
            commandList->writeBuffer(m_surfaces.buffer, &block, sizeof(SurfaceBlock), SurfaceBlockOffset(placed->number));
            lights |= MaterialEmits(header, placed->values);
            placed->values = data.values;
        }
        commandList->close();
        GetDevice()->executeCommandList(commandList);
        if (lights)
            m_lighting->RefreshLightRadiance();
        if (m_pathTrace)
            m_pathTrace->ResetAccumulation();
        return true;
    }

    std::vector<ProjectShaderFile> Viewer::ProjectShaderFiles() const
    {
        std::vector<ProjectShaderFile> files;
        if (!m_project || !m_assets)
            return files;
        for (const auto& [path, guid] : m_assets->Paths())
            if (const AssetRecord* record = m_assets->Find(guid); record && record->type == AssetType::Shader)
                files.push_back({ path, m_project->AssetsFolder() / FromUtf8(path), guid });
        return files;
    }

    void Viewer::StartShaderBuild()
    {
        if (!m_project)
            return;
        if (m_shaderBuild.Running())
        {
            m_shadersDirty = true;   // again when this one is done
            return;
        }
        std::string why;
        // The player (game builds GB3) never compiles: it uses what the editor last compiled for
        // exactly these shaders (their stamp: render/ShaderBuild.h), or draws them as Standard.
        if (m_options.player)
        {
            SurfaceShaderLibrary library = m_engineShaders;
            std::vector<std::string> warnings;
            library.AddProjectShaders(ProjectShaderFiles(), warnings);
            std::optional<ShaderBuildResult> compiled;
            if (ContentFiles::InPack(m_project->Root()))
            {
                // A built game: its pack's compiled shaders for this API, as File > Build Game made them
                // (their stamp names the build machine's files, so it isn't checked here).
                const std::filesystem::path output = m_project->CacheFolder() / "Shaders" / (m_shaderSetup.spirv ? "spirv" : "dxil");
                if (ContentFiles::Exists(output / "compiled.txt"))
                {
                    compiled.emplace();
                    compiled->ok = true;
                    compiled->shaders = library.Shaders();
                    compiled->output = output;
                    // (Compiled as the editor compiles: the ray tracing pipelines apart, a library per
                    // shader. Left out, the player asked the engine's whole library for the project's
                    // shaders' hit groups, and the driver refused the pipelines: 2026-11-04.)
                    compiled->hitsApart = true;
                }
            }
            else
                compiled = FindCompiledShaders(m_shaderSetup, m_project->CacheFolder() / "Shaders", library.Shaders());
            // (Their pipelines made in the background, the splash kept until they're in: 2026-11-04,
            // the game's window wasn't responding for the driver's minute.)
            if (compiled && !m_options.headless)
                m_pendingShaderLoad = std::move(*compiled);
            else if (compiled)
                ApplyShaderBuild(*compiled);
            else if (!m_shaderBuildWarned)
                log::warning("Shaders: the project's own shaders haven't been compiled as they are now (for %s); materials using them "
                             "draw as Standard. Open the project in the editor once (it compiles them), or run RayEngine --compile-shaders.",
                    m_shaderSetup.spirv ? "Vulkan" : "DirectX 12");
            m_shaderBuildWarned = true;
            return;
        }
        if (!m_shaderSetup.Available(why))
        {
            if (!m_shaderBuildWarned)
                log::warning("Shaders: the project's own shaders can't be compiled here (%s); materials using them draw as Standard. "
                             "Compiling needs the engine's source folder, where it was built.", why.c_str());
            m_shaderBuildWarned = true;
            return;
        }
        SurfaceShaderLibrary library = m_engineShaders;
        std::vector<std::string> warnings;
        const std::vector<ProjectShaderFile> files = ProjectShaderFiles();
        library.AddProjectShaders(files, warnings);
        m_shaderProblems.clear();
        for (const std::string& warning : warnings)
        {
            log::warning("Shaders: %s", warning.c_str());
            for (const ProjectShaderFile& file : files)
                if (warning.rfind(file.asset, 0) == 0)
                    m_shaderProblems[file.asset].push_back(warning.substr(std::min(warning.size(), file.asset.size() + 2)));
        }
        // Compiled already, exactly as they are now (the shaders, the compiler, the engine's passes: the
        // stamp the player checks too): nothing to compile (the startup trim, 2026-11-01: every open
        // compiled them again before).
        if (std::optional<ShaderBuildResult> compiled = FindCompiledShaders(m_shaderSetup, m_project->CacheFolder() / "Shaders",
                library.Shaders(), WantedPasses()))
        {
            log::debug("Shaders: the project's shaders are as last compiled; nothing to compile.");
            // (Loaded as a compile's are: their pipelines made in the background, the scene opening
            // meanwhile; 2026-11-04: at start, the driver's minute froze the loading screen.)
            // (Started once the scene has opened: its own GPU work meanwhile stays on this thread.)
            if (m_options.headless || m_shaderLoading)
                ApplyShaderBuild(*compiled);
            else
                m_pendingShaderLoad = std::move(*compiled);
            return;
        }
        log::info("Shaders: compiling %zu project shader%s...", library.Shaders().size() - m_engineShaders.Shaders().size(),
            library.Shaders().size() - m_engineShaders.Shaders().size() == 1 ? "" : "s");
        const ShaderPassChoice wanted = WantedPasses();
        m_compilingReference = wanted.reference;
        m_shaderWorkStart = std::chrono::steady_clock::now();
        m_shaderBuild.Start(m_shaderSetup, m_project->CacheFolder() / "Shaders", library.Shaders(), wanted);
    }

    void Viewer::StartShaderLoad(ShaderBuildResult result)
    {
        if (m_shaderLoadThread.joinable())
            m_shaderLoadThread.join();
        m_shaderLoading = true;
        m_shaderLoadDone = false;
        m_shaderWorkStart = std::chrono::steady_clock::now();
        if (result.compiledLines > 0)
            log::info("Shaders: compiled (%zu passes in %.0f s); loading them (the graphics driver builds their pipelines, which "
                      "can take minutes; the editor keeps working meanwhile)...", result.compiledLines, result.seconds);
        else
            log::info("Shaders: loading the project's shaders (the graphics driver builds their pipelines, which can take minutes; "
                      "the editor keeps working meanwhile)...");
        // What ApplyShaderBuild will ask for, worked out as it will (MakeReference, SetPathPipeline,
        // SetCameraPipeline): the pipelines on now, for these shaders.
        const uint32_t all = uint32_t(result.shaders.size()), engine = uint32_t(m_engineShaders.Shaders().size());
        const uint32_t referenceShaders = result.passes.reference || all <= engine ? all : engine;
        const bool apart = result.hitsApart, referenceApart = result.hitsApart && result.passes.reference;
        const bool camera = m_lighting && m_settings.gbufferPipeline;
        const bool path = m_lighting && m_settings.ptPipeline;
        const bool reference = m_pathTrace && m_settings.rayTracingPipeline;
        // Their files through a loader of their own (the editor's keeps the old ones until the swap).
        auto files = std::make_shared<vfs::RootFileSystem>();
        if (ContentFiles::InPack(result.output))
            files->mount("/shaders/rayengine", ContentFiles::PackFileSystem(result.output));
        else
            files->mount("/shaders/rayengine", result.output);
        auto factory = std::make_shared<engine::ShaderFactory>(GetDevice(), files, "/shaders");
        m_shaderLoadResult = std::move(result);
        m_shaderLoadThread = std::thread([this, factory, all, referenceShaders, apart, referenceApart, camera, path, reference] {
            if (m_lighting && m_lighting->Fog())
                m_loadedFog = m_lighting->Fog()->PrepareShaderPipelines(*factory);
            if (camera)
                m_loadedCamera = m_lighting->PrepareCameraPipeline(*factory, all, apart);
            if (path)
                m_loadedPath = m_lighting->PreparePathPipeline(*factory, all, apart);
            if (reference)
                m_loadedReference = m_pathTrace->PrepareRayTracingPipeline(*factory, referenceShaders, referenceApart);
            m_shaderLoadDone = true;
        });
    }

    void Viewer::FinishShaderLoad()
    {
        if (m_shaderLoadThread.joinable())
            m_shaderLoadThread.join();
        m_shaderLoading = false;
        if (!m_shaderLoadResult)
            return;
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - m_shaderWorkStart).count();
        if (m_lighting)
        {
            m_lighting->OfferCameraPipeline(std::move(m_loadedCamera));
            m_lighting->OfferPathPipeline(std::move(m_loadedPath));
            if (m_lighting->Fog())
                m_lighting->Fog()->OfferShaderPipelines(std::exchange(m_loadedFog, {}));
        }
        if (m_pathTrace)
            m_pathTrace->OfferRayTracingPipeline(std::move(m_loadedReference));
        m_loadedCamera = m_loadedPath = m_loadedReference = PreparedPipeline();
        log::info("Shaders: their pipelines were made in %.0f s in the background; swapping them in.", seconds);
        const ShaderBuildResult result = std::move(*m_shaderLoadResult);
        m_shaderLoadResult.reset();
        ApplyShaderBuild(result);
    }

    std::string Viewer::ShaderWork() const
    {
        auto clock = [](std::chrono::steady_clock::time_point since) {
            const int s = int(std::chrono::duration<double>(std::chrono::steady_clock::now() - since).count());
            char text[16];
            std::snprintf(text, sizeof text, "%d:%02d", s / 60, s % 60);
            return std::string(text);
        };
        if (m_shaderLoading)
            return std::string(m_shaderLoadResult && m_shaderLoadResult->compiledLines == 0
                ? "Loading the project's shaders: the graphics driver is building them (seconds when it has them from before; "
                  "a minute or more after a change) ("
                : "Loading the new shaders: the graphics driver is building them, a minute or more (") + clock(m_shaderWorkStart) + ")";
        if (m_shaderBuild.Running())
            return std::string(m_compilingReference ? "Compiling shaders, the Reference's too: a few minutes ("
                                                    : "Compiling shaders (") + clock(m_shaderWorkStart) + ")";
        return "";
    }

    void Viewer::ApplyShaderBuild(const ShaderBuildResult& result)
    {
        if (!result.ok)
        {
            // A shader added, renamed or removed while this compile ran (Create > Shader, then naming
            // it): the compile already coming replaces it; its errors may only be the old file names.
            if (m_shadersDirty)
            {
                log::debug("Shaders: a compile failed while the shaders changed; compiling them again.");
                return;
            }
            // In the Console and the Inspector, not a box over the editor (main turns the boxes off
            // once the Console is up).
            // Each mistake with its file (in Assets/ when it's the project's) and line.
            const std::string assets = m_project ? m_project->AssetsFolder().generic_string() + "/" : std::string();
            size_t shown = 0;
            for (const ShaderMessage& message : result.messages)
            {
                std::string file = std::filesystem::path(message.file).generic_string();
                if (!assets.empty() && file.rfind(assets, 0) == 0)
                    file = file.substr(assets.size());
                m_shaderProblems[file].push_back("line " + std::to_string(message.line) + ": " + message.text);
                if (message.error)
                    log::error("Shaders: %s, line %d: %s", file.c_str(), message.line, message.text.c_str());
                else
                    log::warning("Shaders: %s, line %d: %s", file.c_str(), message.line, message.text.c_str());
                if (++shown == 20)
                    break;
            }
            if (result.messages.empty())
                log::error("Shaders: the compile failed without a message the editor could read:\n%s", result.log.c_str());
            log::warning("Shaders: not compiled; the last compiled shaders keep running.");
            return;
        }

        // Swap between frames: the passes from the new files, the materials renumbered to match.
        const auto swapStarted = std::chrono::steady_clock::now();
        // Where the swap's time goes, said when it's over a second (2026-11-04: the editor stopped
        // for a few seconds as the shaders went in).
        std::string parts;
        auto lap = std::chrono::steady_clock::now();
        auto mark = [&](const char* what) {
            const auto now = std::chrono::steady_clock::now();
            const double ms = std::chrono::duration<double, std::milli>(now - lap).count();
            lap = now;
            if (ms >= 50.0)
            {
                char text[96];
                std::snprintf(text, sizeof text, "%s%s %.0f ms", parts.empty() ? "" : ", ", what, ms);
                parts += text;
            }
        };
        log::debug("Shaders: applying the compile (%zu passes in %.0f s)", result.compiledLines, result.seconds);
        GetDevice()->waitForIdle();
        mark("waiting for the GPU");
        m_rootFs->unmount("/shaders/rayengine");
        if (ContentFiles::InPack(result.output))
            m_rootFs->mount("/shaders/rayengine", ContentFiles::PackFileSystem(result.output));   // (a built game's)
        else
            m_rootFs->mount("/shaders/rayengine", result.output);
        m_shaderFactory->ClearCache();
        // (The reference: made again from the new shaders, now, while the editor swaps them anyway.)
        m_shadersPasses = result.passes;
        m_surfaceShaders.Set(result.shaders);
        // (A project's compile has the ray tracing pipelines apart, a library per surface shader; the
        // reference's only when it was compiled too, else the engine's whole one stands in.)
        m_lighting->SetHitsApart(result.hitsApart);
        if (m_pathTrace)
        {
            m_pathTrace->SetHitsApart(result.hitsApart && result.passes.reference);
            m_pathTrace->DropPipelines();
        }
        const bool pathTrace = !m_pathTrace || MakeReference();
        mark("the reference");
        const bool lighting = m_lighting->ReloadShaders();
        mark("the real-time passes");
        // (Bounce light's pipeline goes with the old shaders: made again from the new ones, below.)
        const bool pathPipelineWanted = m_settings.ptPipeline;
        const bool cameraPipelineWanted = m_settings.gbufferPipeline;
        const bool post = m_post->CreatePipelines();
        mark("post effects");
        if (m_badValues)
            m_badValues->CreatePipeline();
        for (std::unique_ptr<NoiseMeter>* meter : { &m_noiseLight, &m_noiseIn, &m_noiseOut })
            if (*meter && !(*meter)->CreatePipelines())
                meter->reset();
        if (!m_lean->CreatePipeline())
            log::error("Shaders: the lean pass didn't load (see above); nothing leans until the next compile.");
        if (!m_deform->CreatePipeline())
            log::error("Shaders: the deform pass didn't load (see above); nothing bends until the next compile.");
        mark("lean and deform");
        if (!pathTrace || !lighting || !post)
            log::error("Shaders: the compiled passes didn't load (see above); the view may be wrong until the next compile.");
        ++m_shadersVersion;   // (the sky's shader numbered again)
        SetPathPipeline(pathPipelineWanted);       // (the compute versions, if they're wanted, from the new shaders)
        SetCameraPipeline(cameraPipelineWanted);
        mark("the ray tracing pipelines");
        if (m_postShader && !m_postShader->CreatePipeline())
            log::warning("The Post Shader pass's shader didn't load: Post Shader components do nothing.");
        if (m_volumes)
            m_volumes->ReloadShaders();
        if (m_computePasses)
            m_computePasses->ShadersChanged();
        m_computeLooks.clear();
        if (!m_sky->CreatePipelines())
            log::error("Shaders: the sky's pass didn't load (see above); the sky is black until the next compile.");
        mark("the sky");
        if (m_particles && !m_particles->CreatePipelines())
            log::error("Shaders: the particles' passes didn't load (see above); no particles until the next compile.");
        mark("particles");
        if (m_pathTrace)
            m_pathTrace->InvalidateBindings();
        m_lighting->InvalidateBindings();
        m_refresh = std::max(m_refresh, Refresh::RenderMeshes);
        m_quietUpdate = true;
        const double loadSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - swapStarted).count();
        log::info("Shaders: compiled in %.1f s (%zu shaders), loaded in %.1f s%s%s%s", result.seconds, result.shaders.size(), loadSeconds,
            loadSeconds >= 1.0 && !parts.empty() ? " (" : "", loadSeconds >= 1.0 ? parts.c_str() : "", loadSeconds >= 1.0 && !parts.empty() ? ")" : "");
        m_swapRefreshTimed = true;   // (the scene's update that follows: said if it takes a while)
    }

    std::filesystem::path Viewer::ShaderFile(const SurfaceShader& shader) const
    {
        if (!shader.asset.empty())
            return m_project ? m_project->AssetsFolder() / FromUtf8(shader.asset) : std::filesystem::path();
        const std::string prefix = "library/";
        return m_libraryFolder / FromUtf8(shader.include.rfind(prefix, 0) == 0 ? shader.include.substr(prefix.size()) : shader.include);
    }

    std::string Viewer::CreateShader(const std::string& folder, const SurfaceShader& from, const std::string& name)
    {
        if (!m_project || !m_assets)
            return {};
        std::string text;
        if (!ReadTextFile(ShaderFile(from), text))
        {
            log::error("Couldn't read the shader %s to copy it.", ToUtf8(ShaderFile(from)).c_str());
            return {};
        }
        ProjectContent project(*m_project, *m_assets);
        std::string path, error;
        Guid guid;
        // Named after its file, so the Shader list and the Explorer agree.
        const std::string fileName = name;
        if (!project.CreateShaderFile(folder, fileName, DuplicateShaderText(text, fileName), path, guid, error))
        {
            log::error("Couldn't make a shader: %s", error.c_str());
            return {};
        }
        // The header's name follows the number a taken name got ("New Shader 1").
        const std::string stem = AssetStem(FromUtf8(path));
        if (stem != fileName)
            WriteTextFile(m_project->AssetsFolder() / FromUtf8(path), DuplicateShaderText(text, stem));
        log::info("Made shader %s (a copy of %s)", path.c_str(), from.header.name.c_str());
        m_shadersDirty = true;
        return path;
    }

    void Viewer::NameShaderAfterFile(const std::string& shaderPath)
    {
        if (!m_project)
            return;
        const std::filesystem::path file = m_project->AssetsFolder() / FromUtf8(shaderPath);
        std::string text;
        if (!ReadTextFile(file, text))
            return;
        const std::string named = ShaderTextWithName(text, AssetStem(file));
        if (named != text)
            WriteTextFile(file, named);
        m_shadersDirty = true;
    }

    const std::vector<std::string>* Viewer::ShaderProblems(const std::string& asset) const
    {
        auto found = m_shaderProblems.find(asset);
        return found == m_shaderProblems.end() ? nullptr : &found->second;
    }

    void Viewer::RequestQuietRefresh()
    {
        if (m_refresh == Refresh::None)
            m_quietUpdate = true;   // nothing else waiting: the update needs no Console line
        m_refresh = std::max(m_refresh, Refresh::RenderMeshes);
    }

    bool Viewer::WriteMeshMaterials(const Guid& mesh, const MetaMaterials& assignments)
    {
        const AssetRecord* record = m_assets ? m_assets->Find(mesh) : nullptr;
        if (!record || !m_project)
        {
            log::error("Couldn't assign the material: no mesh has GUID %s (deleted?)", mesh.ToString().c_str());
            return false;
        }
        if (!record->file.empty())
        {
            log::warning("%s is the engine's own mesh, which can't be changed: set its materials on the object (its Materials).",
                record->path.c_str());
            return false;
        }
        std::string error;
        bool changed = false;
        if (!WriteMetaMaterials(MetaPathFor(m_project->AssetsFolder() / FromUtf8(record->path)), assignments, changed, error))
        {
            log::error("Couldn't save the material slots of %s: %s", record->path.c_str(), error.c_str());
            return false;
        }
        m_ownWrites.insert(record->path);
        if (auto it = m_meshSummaries.find(mesh); it != m_meshSummaries.end())
            it->second.assignments = assignments;   // shown at once, before the database looks again
        RequestQuietRefresh();
        return true;
    }

    void Viewer::SyncMeshObjects(const std::string& meshPath)
    {
        if (const AssetRecord* record = m_assets ? m_assets->FindByPath(meshPath) : nullptr)
        {
            m_assets->SyncObjects(record->guid);
            ++m_assetsVersion;
        }
    }

    bool Viewer::WriteMeshImport(const Guid& object, const MeshImportSettings& settings)
    {
        // (An object of a split file: the file's settings, which all its objects share.)
        const AssetRecord* named = m_assets ? m_assets->Find(object) : nullptr;
        const Guid mesh = named && !named->parent.IsNull() ? named->parent : object;
        const AssetRecord* record = m_assets ? m_assets->Find(mesh) : nullptr;
        if (!record || !m_project || !record->file.empty())
            return false;
        std::string error;
        bool changed = false;
        if (!WriteMetaMeshImport(MetaPathFor(m_project->AssetsFolder() / FromUtf8(record->path)), settings, changed, error))
        {
            log::error("Couldn't save the import settings of %s: %s", record->path.c_str(), error.c_str());
            return false;
        }
        // Not an own write: the sidecar's change reaches the view as any hand edit does, and the mesh
        // is read again with its new pivot.
        if (auto it = m_meshSummaries.find(mesh); it != m_meshSummaries.end())
            it->second.import = settings;
        // Split objects on: the file read now, so its objects are listed (with GUIDs) and in the asset list.
        if (settings.splitObjects)
        {
            ProjectContent project(*m_project, *m_assets);
            project.Mesh(mesh);
            for (const std::string& warning : project.warnings)
                log::warning("Assets: %s", warning.c_str());
        }
        m_assets->SyncObjects(mesh);
        ++m_assetsVersion;   // (the Explorer and pickers list them, or stop)
        RequestQuietRefresh();
        return true;
    }

    bool Viewer::WriteMeshHumanoid(const Guid& mesh, const MetaHumanoid& choices)
    {
        const AssetRecord* record = m_assets ? m_assets->Find(mesh) : nullptr;
        if (!record || !m_project)
        {
            log::error("Couldn't change the humanoid body parts: no mesh has GUID %s (deleted?)", mesh.ToString().c_str());
            return false;
        }
        if (!record->file.empty())
        {
            log::warning("%s is the engine's own mesh, which can't be changed: set its materials on the object (its Materials).",
                record->path.c_str());
            return false;
        }
        std::string error;
        bool changed = false;
        if (!WriteMetaHumanoid(MetaPathFor(m_project->AssetsFolder() / FromUtf8(record->path)), choices, changed, error))
        {
            log::error("Couldn't save the humanoid body parts of %s: %s", record->path.c_str(), error.c_str());
            return false;
        }
        m_ownWrites.insert(record->path);
        if (auto it = m_meshSummaries.find(mesh); it != m_meshSummaries.end())
        {
            // (Shown at once, before the database looks again.)
            MeshSummary& summary = it->second;
            summary.choices = choices;
            summary.humanoid = ApplyHumanoidChoices(summary.skeleton, choices.parts);
        }
        RequestQuietRefresh();
        return true;
    }

    bool Viewer::WriteMeshEvents(const Guid& mesh, const MetaEvents& events)
    {
        const AssetRecord* record = m_assets ? m_assets->Find(mesh) : nullptr;
        if (!record || !m_project)
        {
            log::error("Couldn't change the animation events: no mesh has GUID %s (deleted?)", mesh.ToString().c_str());
            return false;
        }
        if (!record->file.empty())
        {
            log::warning("%s is the engine's own mesh, which can't be changed: set its materials on the object (its Materials).",
                record->path.c_str());
            return false;
        }
        std::string error;
        bool changed = false;
        if (!WriteMetaEvents(MetaPathFor(m_project->AssetsFolder() / FromUtf8(record->path)), events, changed, error))
        {
            log::error("Couldn't save the animation events of %s: %s", record->path.c_str(), error.c_str());
            return false;
        }
        m_ownWrites.insert(record->path);
        if (auto it = m_meshSummaries.find(mesh); it != m_meshSummaries.end())
            it->second.events = events;   // (shown at once, before the database looks again)
        m_clips.clear();                  // (the clips' events read again)
        m_animation.ForgetMatches();      // (what was matched pointed at the clips just dropped)
        return true;
    }

    bool Viewer::WriteTextureImport(const Guid& texture, const TextureImportSettings& settings)
    {
        const AssetRecord* record = m_project && m_assets ? m_assets->Find(texture) : nullptr;
        if (!record || record->type != AssetType::Texture || !record->file.empty())
        {
            log::error("Couldn't change the import settings: no texture of the project has GUID %s (deleted?)", texture.ToString().c_str());
            return false;
        }
        std::string error;
        bool changed = false;
        if (!WriteMetaTextureImport(MetaPathFor(m_project->AssetsFolder() / FromUtf8(record->path)), settings, changed, error))
        {
            log::error("Couldn't save the import settings of %s: %s", record->path.c_str(), error.c_str());
            return false;
        }
        m_ownWrites.insert(record->path);
        m_assets->SetTextureImport(texture, settings);
        m_texturesDirty = true;   // (read again: its copies, and the packs it's in, are named by its settings)
        m_refresh = std::max(m_refresh, Refresh::RenderMeshes);
        return true;
    }

    void Viewer::FillCredits()
    {
        flecs::world& world = m_world.World();
        // Only once one is shown (on itself, and everything above it): working them out reads the game's scenes.
        auto shown = [](flecs::entity entity) {
            for (flecs::entity at = entity; at; at = at.parent())
                if (at.has<Inactive>())
                    return false;
            return true;
        };
        bool wanted = false;
        world.each([&](flecs::entity entity, const GameCredits& credits) { wanted = wanted || (credits.present && shown(entity)); });
        if (!wanted || !m_project || !m_assets)
            return;
        if (m_creditsText.empty())
        {
            if (ContentFiles::InPack(m_project->Root()))
            {
                const std::shared_ptr<vfs::IBlob> blob = m_rootFs->readFile(std::filesystem::path("/cache") / kCreditsFileName);
                if (blob && blob->data())
                    m_creditsText.assign(static_cast<const char*>(blob->data()), blob->size());
            }
            else
                m_creditsText = ProjectCreditsText();
            if (m_creditsText.empty())
                m_creditsText = "Credits";
        }
        world.each([&](const GameCredits& credits, Label& label) {
            if (credits.present && label.text != m_creditsText)
                label.text = m_creditsText;
        });
    }

    void Viewer::NoteSourcesWritten(const std::vector<std::string>& paths, bool hasSource)
    {
        if (!m_assets)
            return;
        for (const std::string& path : paths)
        {
            m_assets->IgnoreNextSidecarChange(path);
            m_assets->SetHasSource(path, hasSource);
        }
    }

    void Viewer::PreviewClip(const std::string& clipGuid, float seconds)
    {
        m_previewClip = clipGuid;
        m_previewTime = std::isfinite(seconds) ? seconds : 0.f;
        m_previewAge = 0;
    }

    size_t Viewer::AnimatorsWithClip(const std::string& clipGuid)
    {
        size_t count = 0;
        m_world.World().each([&](flecs::entity entity, const Animator& animator) {
            if (animator.present && animator.clip == clipGuid && m_world.InCurrentStage(entity))
                ++count;
        });
        return count;
    }

    bool Viewer::ReadTheme(const Guid& theme, ThemeData& data, std::string& error)
    {
        const AssetRecord* record = m_assets ? m_assets->Find(theme) : nullptr;
        if (!record || !m_project)
        {
            error = "no theme has GUID " + theme.ToString();
            return false;
        }
        return ReadThemeFile(m_project->AssetsFolder() / FromUtf8(record->path), data, error);
    }

    bool Viewer::WriteTheme(const Guid& theme, const ThemeData& data)
    {
        const AssetRecord* record = m_assets ? m_assets->Find(theme) : nullptr;
        if (!record || !m_project)
        {
            log::error("Couldn't save the theme: no theme has GUID %s (deleted?)", theme.ToString().c_str());
            return false;
        }
        std::string error;
        if (!WriteThemeFile(m_project->AssetsFolder() / FromUtf8(record->path), data, error))
        {
            log::error("Couldn't save %s: %s (is it read-only, or open in another program?)", record->path.c_str(), error.c_str());
            return false;
        }
        m_ownWrites.insert(record->path);
        ForgetTheme(theme);
        ReapplyThemes();
        return true;
    }

    std::string Viewer::CreateTheme(const std::string& folder)
    {
        if (!m_project)
            return {};
        ProjectContent project(*m_project, *m_assets);
        std::string path, error;
        Guid guid;
        if (!project.CreateThemeFile(folder, "New Theme", StarterTheme(), path, guid, error))
        {
            log::error("Couldn't make a theme: %s", error.c_str());
            return {};
        }
        log::info("Made theme %s", path.c_str());
        return path;
    }

    void Viewer::ReapplyThemes()
    {
        if (m_document)
            m_document->ReapplyThemes();
        if (m_stageDocument)
            m_stageDocument->ReapplyThemes();
    }

    std::string Viewer::CreateMaterial(const std::string& folder, const std::string& name, const MaterialAsset& material)
    {
        if (!m_project)
            return {};
        ProjectContent project(*m_project, *m_assets);
        std::string path, error;
        Guid guid;
        if (!project.CreateMaterialFile(folder, name, path, guid, error, material))
        {
            log::error("Couldn't make a material: %s", error.c_str());
            return {};
        }
        log::info("Made material %s", path.c_str());
        return path;
    }

    const Viewer::MeshSummary& Viewer::SummarizeMesh(const Guid& mesh)
    {
        if (m_meshSummariesVersion != m_assetsVersion)
        {
            m_meshSummaries.clear();
            m_meshSummariesVersion = m_assetsVersion;
        }
        if (auto it = m_meshSummaries.find(mesh); it != m_meshSummaries.end())
            return it->second;
        MeshSummary& summary = m_meshSummaries[mesh];
        if (!m_project || !m_assets)
            return summary;
        ProjectContent project(*m_project, *m_assets);
        if (const MeshData* data = project.Mesh(mesh, &summary.assignments))
        {
            summary.ok = true;
            if (const AssetRecord* record = m_assets->Find(mesh); record && record->file.empty())
            {
                std::string error;
                ReadMetaMeshImport(MetaPathFor(AssetFile(m_project->AssetsFolder(), *record)), summary.import, error);
            }
            for (const MeshData::Object& object : data->objects)
                summary.objects.push_back(object.name);
            summary.vertices = data->VertexCount();
            summary.triangles = data->TriangleCount();
            summary.bounds = data->bounds;
            for (const SlotMaterial& slot : data->slots)
                summary.slots.push_back(slot.name);
            summary.bones = uint32_t(data->bones.size());
            summary.skinned = data->Skinned();
            const std::vector<std::pair<std::string, Guid>> guids = data->clips.empty() ? std::vector<std::pair<std::string, Guid>>()
                                                                                        : project.ClipsOf(mesh);
            for (const AnimationClip& clip : data->clips)
            {
                std::string guid;
                for (const auto& [name, id] : guids)
                    if (name == clip.name)
                        guid = id.ToString();
                summary.clips.push_back({ clip.name, clip.Duration(), clip.frameCount, guid });
            }
            if (!data->clips.empty())
                summary.events = project.EventsOf(mesh);
            summary.skeleton = data->bones;
            for (const BlendShape& shape : data->shapes)
                summary.shapes.push_back(shape.name);
            if (!data->bones.empty())
            {
                summary.guessed = GuessHumanoid(data->bones);
                summary.humanoid = project.HumanoidOf(mesh, &summary.choices);
            }
        }
        for (const std::string& warning : project.warnings)
            log::warning("Assets: %s", warning.c_str());
        return summary;
    }

    void Viewer::UpdateAnimation(float seconds)
    {
        // (The poses worked out on the CPU, retargeting included: a Stats row of its own.)
        CpuScope timing(m_profiler.get(), "Animation");
        // Play started or stopped: every clip from its start.
        if (Playing() != m_animationWasPlaying)
        {
            m_animationWasPlaying = Playing();
            // (Stopped: the playbacks game code changed go; started: the runtime made fresh ones.)
            m_animation.Reset(m_world, !Playing());
        }
        if (m_clipsVersion != m_assetsVersion)
        {
            m_clips.clear();
            m_clipsVersion = m_assetsVersion;
            m_animation.ForgetMatches();
        }
        AnimationSources sources;
        sources.clip = [this](const std::string& guid) { return PlayableClip(guid); };
        sources.skeleton = [this](const Guid& mesh) -> const std::vector<Bone>* {
            const auto found = m_skeletons.find(mesh);
            return found != m_skeletons.end() ? &found->second : nullptr;
        };
        sources.humanoid = [this](const Guid& mesh) -> const HumanoidMap* {
            const auto found = m_humanoids.find(mesh);
            return found != m_humanoids.end() ? &found->second : nullptr;
        };
        sources.shapes = [this](const Guid& mesh) -> const std::vector<std::string>* {
            const auto found = m_shapes.find(mesh);
            return found != m_shapes.end() ? &found->second : nullptr;
        };
        // (A6b: the clip scrubbed in the Inspector, while it's still asked for.)
        if (++m_previewAge > 2)
            m_previewClip.clear();
        m_animation.SetPreview(Playing() ? std::string() : m_previewClip, m_previewTime);
        const AnimationSystem::Mode mode = m_freezeCharacters ? AnimationSystem::Mode::Frozen
            : Playing()                                       ? AnimationSystem::Mode::Playing
                                                              : AnimationSystem::Mode::Editing;
        m_animation.Update(m_world, seconds, mode, sources);
        // (A6c: Move the Object's travel, through a Character when there is one.)
        if (mode == AnimationSystem::Mode::Playing)
            ApplyRootMotion(m_world, [this](flecs::entity entity, const float3& distance) {
                return m_gameRuntime && m_gameRuntime->AddCharacterMotion(entity.id(), distance);
            });
        m_animation.UpdateSockets(m_world, sources);   // (A4: after the poses)
        for (const std::string& message : m_animation.TakeMessages())
            log::warning("%s", message.c_str());
    }

    ClipSource Viewer::PlayableClip(const std::string& clipGuid)
    {
        auto [it, made] = m_clips.try_emplace(clipGuid);
        LoadedClip& loaded = it->second;
        if (made && m_project && m_assets)
        {
            // (Once per change of the project's files, found or not: not every frame.)
            ProjectContent project(*m_project, *m_assets);
            const std::optional<Guid> guid = Guid::Parse(clipGuid);
            const std::optional<ProjectContent::ClipLocation> where = guid ? project.FindClip(*guid) : std::nullopt;
            if (where)
                if (const MeshData* mesh = project.Mesh(where->file))
                    for (const ray::AnimationClip& clip : mesh->clips)
                        if (clip.name == where->name)
                        {
                            loaded.ok = true;
                            loaded.clip = clip;
                            loaded.bones = mesh->bones;
                            loaded.file = where->path;
                            loaded.humanoid = project.HumanoidOf(where->file);
                            const MetaEvents events = project.EventsOf(where->file);
                            if (const auto found = events.clips.find(clip.name); found != events.clips.end())
                                loaded.events = found->second;
                        }
            for (const std::string& warning : project.warnings)
                log::warning("Assets: %s", warning.c_str());
        }
        if (!loaded.ok)
            return {};
        return { &loaded.clip, &loaded.bones, loaded.file, &loaded.humanoid, &loaded.events };
    }

    const std::vector<ProjectContent::ClipChoice>& Viewer::ClipChoices()
    {
        if (m_clipChoicesVersion != m_assetsVersion && m_project && m_assets)
        {
            m_clipChoicesVersion = m_assetsVersion;
            ProjectContent project(*m_project, *m_assets);
            m_clipChoices = project.ClipChoices();
            for (const std::string& warning : project.warnings)
                log::warning("Assets: %s", warning.c_str());
        }
        return m_clipChoices;
    }

    const ProjectContent::ClipLocation* Viewer::FindClipFile(const Guid& clip)
    {
        // (Asked every frame the Inspector shows a Clip field: each answer kept until the files change.)
        if (m_clipFilesVersion != m_assetsVersion)
        {
            m_clipFiles.clear();
            m_clipFilesVersion = m_assetsVersion;
        }
        auto [it, made] = m_clipFiles.try_emplace(clip);
        if (made && m_project && m_assets)
        {
            ProjectContent project(*m_project, *m_assets);
            it->second = project.FindClip(clip);
        }
        return it->second ? &*it->second : nullptr;
    }

    std::string Viewer::ClipLabel(const Guid& clip)
    {
        const ProjectContent::ClipLocation* where = FindClipFile(clip);
        return where ? where->name : std::string();
    }

    std::string Viewer::FindClipByName(const std::string& name, const std::string& nearClip, std::string& error)
    {
        if (Guid::Parse(name))
            return name;
        if (m_listedClipsVersion != m_assetsVersion && m_project && m_assets)
        {
            m_listedClipsVersion = m_assetsVersion;
            ProjectContent project(*m_project, *m_assets);
            m_listedClips = project.ClipChoices(false);
        }
        const std::optional<Guid> nearGuid = Guid::Parse(nearClip);
        const ProjectContent::ClipLocation* nearFile = nearGuid ? FindClipFile(*nearGuid) : nullptr;
        auto search = [&](const std::vector<ProjectContent::ClipChoice>& clips) -> std::string {
            // "<file>#<clip>"
            if (const size_t hash = name.find('#'); hash != std::string::npos)
            {
                for (const ProjectContent::ClipChoice& clip : clips)
                    if (clip.path == name.substr(0, hash) && clip.name == name.substr(hash + 1))
                        return clip.guid.ToString();
                return {};
            }
            // Its name: in the Animator's own clip's file first, else the first file (by path) that has it.
            const ProjectContent::ClipChoice* first = nullptr;
            size_t count = 0;
            for (const ProjectContent::ClipChoice& clip : clips)
                if (clip.name == name)
                {
                    if (nearFile && clip.path == nearFile->path)
                        return clip.guid.ToString();
                    first = first ? first : &clip;
                    ++count;
                }
            if (first)
            {
                if (count > 1 && m_clipNamesWarned.insert(name).second)
                    log::warning("ray::Animator: %zu files have a clip named \"%s\"; playing %s's (name it \"%s#%s\" to be sure).",
                        count, name.c_str(), first->path.c_str(), first->path.c_str(), name.c_str());
                return first->guid.ToString();
            }
            // Its file's name (its first clip): "Anim_Player_Run_01a".
            for (const ProjectContent::ClipChoice& clip : clips)
                if (ToUtf8(FromUtf8(clip.path).stem()) == name)
                    return clip.guid.ToString();
            return {};
        };
        std::string found = search(m_listedClips);
        // (The editor: files not imported yet are looked into, as the Inspector's picker does.)
        if (found.empty() && !m_options.player)
            found = search(ClipChoices());
        if (found.empty() && m_options.player)
            error = "no clip is named so in this game: a built game holds only the clips its scenes and prefabs name (an "
                    "Animator's, a ray::ClipRef field's) and those its code names in quotes; a name made up while playing "
                    "needs a ray::ClipRef field instead";
        else if (found.empty())
            error = "no clip is named so (the mesh Inspector lists each file's clips; a file's name plays its first clip; "
                    "\"<file>#<clip>\" names one exactly)";
        return found;
    }

    bool Viewer::ClipInfo(const std::string& guid, std::string& name, float& seconds)
    {
        const ClipSource clip = PlayableClip(guid);
        if (!clip.clip)
            return false;
        name = clip.clip->name;
        seconds = clip.clip->Duration();
        return true;
    }

    std::vector<std::string> Viewer::SocketBones(flecs::entity socket)
    {
        AnimationSources sources;
        sources.skeleton = [this](const Guid& mesh) -> const std::vector<Bone>* {
            const auto found = m_skeletons.find(mesh);
            return found != m_skeletons.end() ? &found->second : nullptr;
        };
        std::vector<std::string> names;
        if (const flecs::entity mesh = socket ? SocketMesh(socket, sources) : flecs::entity())
            for (const Bone& bone : *sources.skeleton(mesh.get<MeshAsset>().mesh))
                names.push_back(bone.name);
        return names;
    }

    std::vector<std::string> Viewer::MeshBones(const Guid& mesh)
    {
        std::vector<std::string> names;
        if (const auto found = m_skeletons.find(mesh); found != m_skeletons.end())
            for (const Bone& bone : found->second)
                names.push_back(bone.name);
        return names;
    }

    bool Viewer::MeshSkinned(const Guid& mesh)
    {
        return m_skinnedMeshes.count(mesh) > 0;
    }

    std::vector<std::pair<std::string, Guid>> Viewer::ClipsIn(const Guid& mesh)
    {
        if (!m_project || !m_assets)
            return {};
        ProjectContent project(*m_project, *m_assets);
        std::vector<std::pair<std::string, Guid>> clips = project.ClipsOf(mesh);
        for (const std::string& warning : project.warnings)
            log::warning("Assets: %s", warning.c_str());
        // (Its sidecar may list them only now: the picker and labels look again.)
        m_clipChoicesVersion = UINT64_MAX;
        m_clipFiles.clear();
        return clips;
    }

    std::string Viewer::ClipFile(const Guid& clip)
    {
        const ProjectContent::ClipLocation* where = FindClipFile(clip);
        return where ? where->path : std::string();
    }

    Viewer::TextureCopies Viewer::CompressedCopies(const Guid& texture) const
    {
        TextureCopies copies;
        const AssetRecord* record = m_assets ? m_assets->Find(texture) : nullptr;
        if (!record || !m_project)
            return copies;
        copies.compressible = CanCompressTexture(record->path);
        if (!copies.compressible || record->contentHash == 0)
            return copies;
        for (TextureUse use : { TextureUse::Color, TextureUse::Normal, TextureUse::Data })
        {
            std::error_code ec;
            const std::filesystem::path file = CompressedTexturePath(m_project->CacheFolder(), texture, record->TextureHash(), use);
            const uintmax_t size = std::filesystem::file_size(file, ec);
            if (!ec)
                copies.made.push_back({ use, uint64_t(size) });
        }
        return copies;
    }

    const Viewer::TexturePreview& Viewer::PreviewTexture(const Guid& texture)
    {
        const AssetRecord* record = m_assets ? m_assets->Find(texture) : nullptr;
        const uint64_t hash = record ? record->contentHash : 0;
        if (texture == m_previewGuid && hash == m_previewHash)
            return m_preview;
        m_previewGuid = texture;
        m_previewHash = hash;
        m_preview = TexturePreview();
        if (!record || !m_TextureCache)
            return m_preview;
        m_preview.bytes = record->state.size;
        // Read straight from the file (not through the texture cache, which keeps one copy per path
        // and would hand the renderer this unconverted one).
        const std::shared_ptr<vfs::IBlob> data = m_rootFs->readFile(std::filesystem::path("/project") / FromUtf8(record->path));
        if (!data)
            return m_preview;
        std::string extension = ToUtf8(FromUtf8(record->path).extension());
        std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        const std::string mime = extension == ".exr" ? "image/aces" : extension == ".dds" ? "image/vnd-ms.dds" : "";
        nvrhi::CommandListHandle commandList = GetDevice()->createCommandList();
        commandList->open();
        const std::shared_ptr<engine::LoadedTexture> loaded = m_TextureCache->LoadTextureFromMemory(data, record->path, mime,
            engine::TextureLoadOptions{ engine::SRGBModeFromBool(false) }, m_CommonPasses.get(), commandList);
        commandList->close();
        GetDevice()->executeCommandList(commandList);
        if (loaded && loaded->texture)
        {
            const nvrhi::TextureDesc& desc = loaded->texture->getDesc();
            m_preview.texture = loaded->texture;
            m_preview.width = desc.width;
            m_preview.height = desc.height;
            m_preview.format = nvrhi::getFormatInfo(desc.format).name;
        }
        return m_preview;
    }

    std::string Viewer::CreateEmptyScene(const std::string& folder)
    {
        if (!m_project)
            return {};
        ProjectContent project(*m_project, *m_assets);
        std::string scenePath, error;
        if (!project.CreateEmptyScene(folder, "New Scene", scenePath, error))
        {
            log::error("Couldn't make a scene: %s", error.c_str());
            return {};
        }
        log::info("Made scene %s", scenePath.c_str());
        return scenePath;
    }

    void Viewer::NamePrefabAfterFile(const std::string& prefabPath)
    {
        if (!m_project)
            return;
        ProjectContent project(*m_project, *m_assets);
        std::string error;
        if (!project.NamePrefabAfterFile(prefabPath, error))
            log::warning("Couldn't rename the root of %s to match the file: %s", prefabPath.c_str(), error.c_str());
    }

    const std::vector<std::string>& Viewer::MeshSlotNames(const Guid& mesh)
    {
        if (m_meshSlotsVersion != m_assetsVersion)
        {
            m_meshSlots.clear();
            m_meshSlotsVersion = m_assetsVersion;
        }
        auto it = m_meshSlots.find(mesh);
        if (it != m_meshSlots.end())
            return it->second;
        std::vector<std::string> names;
        const AssetRecord* record = m_assets ? m_assets->Find(mesh) : nullptr;
        MetaMaterials materials;
        std::string error;
        if (record && m_project && !record->object.empty())
        {
            // An object of a split file: its own slots only (2026-11-21: "split objects seem to still have
            // all material slots"), not the file's whole list.
            ProjectContent project(*m_project, *m_assets);
            if (const MeshData* data = project.Mesh(mesh))
                for (const SlotMaterial& slot : data->slots)
                    names.push_back(slot.name);
        }
        else if (record && m_project && ReadMetaMaterials(MetaPathFor(AssetFile(m_project->AssetsFolder(), *record)), materials, error))
            for (const auto& [slot, guid] : materials.slots)
                names.push_back(slot);
        return m_meshSlots[mesh] = std::move(names);
    }

    std::string Viewer::AssetPath(const Guid& guid) const
    {
        const AssetRecord* record = m_assets ? m_assets->Find(guid) : nullptr;
        return record ? record->path : std::string();
    }

    std::filesystem::path Viewer::ProjectFolder() const
    {
        return m_project ? m_project->Root() : std::filesystem::path();
    }

    bool Viewer::HasCode() const
    {
        // (A built game: its code's library beside its pack.)
        std::error_code ec;
        if (!m_options.packPath.empty())
            return std::filesystem::exists(FromUtf8(m_options.packPath).parent_path() / GameCode::LibraryFileName(), ec);
        if (!m_project)
            return false;
        // (From the asset database once it's there; asked every frame.)
        if (!m_assets || m_assets->Paths().empty())
            return CodeBuild::HasCode(m_project->Root());
        if (m_hasCodeVersion != m_assetsVersion || m_hasCodeCount != m_assets->Paths().size())
        {
            m_hasCodeVersion = m_assetsVersion;
            m_hasCodeCount = m_assets->Paths().size();
            m_hasCode = std::any_of(m_assets->Paths().begin(), m_assets->Paths().end(), [](const auto& entry) { return IsCodeSource(entry.first); });
        }
        return m_hasCode;
    }

    void Viewer::BuildCode()
    {
        if (!m_project)
            return;
        if (!HasCode())
        {
            log::warning("This project has no code yet: right-click a folder in the Explorer > Create > Component makes some.");
            return;
        }
        if (m_codeBuild.Running())
            return;
        log::info("Building the project's code...");
        m_codeBuild.Start(CodeBuild::ForProject(m_project->Root()));
    }

    bool Viewer::WriteAgentGuide(bool create, std::string& error)
    {
        if (!m_project)
        {
            error = "no project is open";
            return false;
        }
#ifdef _WIN32
        const char* program = "RayEngine.exe";
#else
        const char* program = "RayEngine";
#endif
        // (A Mac package knows no repository: its own folder holds the docs and the headers.)
        const std::filesystem::path& source = ThisBuild().source;
        return ray::WriteAgentGuide(m_project->Root(), source.empty() ? ResourceFolder() : source, ProgramFolder() / program,
            create, error);
    }

    std::filesystem::path Viewer::CodeSolution() const
    {
        if (!m_project)
            return {};
        const std::filesystem::path solution = CodeBuild::ForProject(m_project->Root()).buildFolder / "Code.sln";
        std::error_code ec;
        if (std::filesystem::exists(solution, ec))
            return solution;
        const std::filesystem::path slnx = CodeBuild::ForProject(m_project->Root()).buildFolder / "Code.slnx";   // (newer Visual Studio)
        return std::filesystem::exists(slnx, ec) ? slnx : std::filesystem::path();
    }

    void Viewer::PumpCodeBuild()
    {
        // The build's lines, coloured as the compiler meant them. Its errors only in the Console (and
        // the log file), never a box to click away: a mistake mid-edit made the editor unusable (the author,
        // 2026-11-03). Playing with code that doesn't build says so instead (Editor::StartPlay).
        const std::vector<std::string> lines = m_codeBuild.TakeOutput();
        const std::optional<CodeBuild::Result> built = m_codeBuild.Take();
        if (lines.empty() && !built)
            return;
        for (const std::string& line : lines)
        {
            if (line.find(": error") != std::string::npos || line.find(": fatal error") != std::string::npos)
                log::error("%s", line.c_str());
            else if (line.find(": warning") != std::string::npos)
                log::warning("%s", line.c_str());
            else
                log::info("%s", line.c_str());
        }
        if (built)
            LoadBuiltCode(*built);
    }

    void Viewer::LoadBuiltCode(const CodeBuild::Result& result)
    {
        const bool atLoad = std::exchange(m_codeBuildAtLoad, false);
        m_codeBroken = !result.ok;
        if (result.ok)
            log::info("Built the project's code in %.1f s.", result.seconds);
        else
            log::error("The project's code didn't build (the messages above say where).%s",
                m_gameCode->Loaded() ? " The code that was running goes on." : "");
        std::error_code ec;
        if (m_gameCode->Loaded() && !result.ok)
            return;   // (the old code goes on: a mistake mid-edit doesn't stop anything)
        if (!std::filesystem::exists(result.library, ec))
            return;
        if (!result.ok)
            log::warning("Using the last build that worked.");
        ReloadCode(result.library, atLoad);
    }

    void Viewer::ReloadCode(const std::filesystem::path& library, bool atLoad)
    {
        // Rebuilding while the editor runs (gameplay G4): the old library out, the new one in, and
        // every project component set again from what the files and overrides say, in the new
        // layouts. Play stops first (the editor sees it and stops too): a game's running state
        // can't move from one build's structs to another's.
        Stopwatch timer;
        const bool swapping = m_gameCode->Loaded();
        if (swapping)
        {
            if (Playing())
            {
                log::info("Stopped playing to load the rebuilt code.");
                EndPlay();
            }
            ForgetProjectComponents(m_world.World().c_ptr());
            m_gameCode->Unload();
        }
        std::string error;
        std::vector<std::string> warnings;
        // (Copied somewhere writable to be loaded: a built game's folder may not be.)
        const std::filesystem::path loadFolder = ContentFiles::InPack(m_project->Root())
            ? std::filesystem::temp_directory_path() / "RayEngine" / "LoadedCode"
            : m_project->Root() / "Cache" / "Code" / "Loaded";
        const bool loaded = m_gameCode->Load(library, loadFolder, m_gameRuntime->Api(), error, warnings);
        if (!loaded)
            log::error("The project's code didn't load: %s.", error.c_str());
        for (const std::string& warning : warnings)
            log::warning("%s", warning.c_str());
        // Loaded at the start, before the prefabs are read: they find the components then.
        // Otherwise (a rebuild, or a first build that came late) everything is set again now.
        if (!atLoad && m_sceneLoaded)
        {
            if (m_document)
                m_document->RebuildAll();
            if (m_stageDocument)
                m_stageDocument->RebuildAll();
        }
        ++m_codeVersion;
        if (loaded)
        {
            if (swapping)
                log::info("Loaded the rebuilt code: %zu components, %zu systems (%.0f ms).", m_gameCode->Components().size(),
                    m_gameCode->Systems().size(), timer.Milliseconds());
            else
                log::info("The project's code: %zu components, %zu systems.", m_gameCode->Components().size(), m_gameCode->Systems().size());
        }
    }

    void Viewer::WatchCode(float elapsedSeconds)
    {
        // A save starts a build once the files have settled for a moment (an editor saving several files at
        // once makes one build). HandleAssetEvents says when one changed. Not in the player: the game runs the
        // code it started with.
        if (!m_project || m_options.player)
            return;
        m_codeClock += elapsedSeconds;
        if (m_codeDirty && m_codeClock - m_codeChangedAt >= 0.4 && !m_codeBuild.Running())
        {
            m_codeDirty = false;
            if (!HasCode())
                return;   // (the last of it deleted: what's loaded goes on until the project is opened again)
            log::info("The project's code changed: building it...");
            m_codeBuild.Start(CodeBuild::ForProject(m_project->Root()));
        }
    }

    const Viewer::ColliderMesh* Viewer::ColliderMeshOf(const Guid& guid)
    {
        if (const auto found = m_colliderMeshes.find(guid); found != m_colliderMeshes.end())
            return found->second.get();
        std::unique_ptr<ColliderMesh>& kept = m_colliderMeshes[guid];
        const AssetRecord* record = m_assets ? m_assets->Find(guid) : nullptr;
        if (!record || record->type != AssetType::Mesh || !m_project)
            return nullptr;
        // (From the mesh cache, as the renderer's copy was read: quick once imported.)
        MeshData mesh;
        std::string error;
        std::vector<std::string> warnings;
        bool cached = false;
        const MeshCacheKey key{ record->contentHash, record->state.size, kMeshImporterVersion };
        if (!LoadMeshAsset(AssetFile(m_project->AssetsFolder(), *record), MeshCachePath(m_project->CacheFolder(), guid), key, mesh,
                error, warnings, cached) || mesh.indices.empty())   // (a file of animations only has no shape)
            return nullptr;
        kept = std::make_unique<ColliderMesh>();
        kept->positions = std::move(mesh.positions);
        kept->indices = std::move(mesh.indices);
        return kept.get();
    }

    std::array<RawGamepad, kGamepads> Viewer::PollGamepads()
    {
        // The first four the window system knows as game controllers (with a layout from its list of
        // controllers: Xbox, PlayStation, Switch Pro and most others), in the order it numbers them.
        std::array<RawGamepad, kGamepads> pads{};
        int slot = 0;
        for (int j = GLFW_JOYSTICK_1; j <= GLFW_JOYSTICK_LAST && slot < kGamepads; ++j)
        {
            GLFWgamepadstate state;
            if (!glfwJoystickIsGamepad(j) || !glfwGetGamepadState(j, &state))
                continue;
            RawGamepad& pad = pads[size_t(slot++)];
            pad.present = true;
            for (int b = 0; b < 15; ++b)
                pad.buttons[b] = state.buttons[b] == GLFW_PRESS ? 1 : 0;
            for (int a = 0; a < 6; ++a)
                pad.axes[a] = state.axes[a];
        }
        return pads;
    }

    PhysicsSources Viewer::MakePhysicsSources()
    {
        // Where physics finds meshes (Mesh colliders) and the terrains' heights (their grounds).
        PhysicsSources sources;
        sources.mesh = [this](const Guid& guid, std::vector<float3>& positions, std::vector<uint32_t>& indices) {
            const ColliderMesh* mesh = ColliderMeshOf(guid);
            if (!mesh)
                return false;
            positions = mesh->positions;
            indices = mesh->indices;
            return true;
        };
        sources.terrain = [this](flecs::entity_t terrain, PhysicsSources::TerrainHeights& out) {
            const TerrainTileSet* set = TerrainTilesOf(terrain);
            if (!set || set->heights.empty())
                return false;
            out.heights = set->heights.data();
            out.resolution = set->shape.resolution;
            out.width = set->shape.width;
            out.length = set->shape.length;
            return int(set->heights.size()) == out.resolution * out.resolution;
        };
        // A Terrain's trees (PH3b): every tree its tree types grow, with the Colliders of the type's
        // prefab, placed as the trees are drawn (ApplyGrassChanges).
        sources.trees = [this](flecs::entity_t owner, std::vector<PhysicsSources::TreeCollider>& out) {
            const auto trees = m_trees.find(owner);
            const flecs::entity entity(m_world.World(), owner);
            const Terrain* terrain = entity.is_alive() ? entity.try_get<Terrain>() : nullptr;
            if (trees == m_trees.end() || !terrain || !terrain->trees.isArray() || !m_document)
                return;
            const GrassField& field = trees->second.field;
            std::vector<GrassClump> clumps;
            for (uint32_t k = 0; k < field.KindCount() && k < terrain->trees.size(); ++k)
            {
                const Json::Value& prefab = terrain->trees[Json::ArrayIndex(k)]["prefab"];
                const std::optional<Guid> guid = prefab.isString() ? Guid::Parse(prefab.asString()) : std::nullopt;
                if (!guid)
                    continue;
                const std::vector<SceneDocument::PrefabColliderPart> parts = m_document->PrefabColliders(*guid);
                if (parts.empty())
                    continue;
                clumps.clear();
                field.AllClumps(k, clumps);
                out.reserve(out.size() + clumps.size() * parts.size());
                for (const GrassClump& clump : clumps)
                    for (const SceneDocument::PrefabColliderPart& part : parts)
                    {
                        PhysicsSources::TreeCollider& tree = out.emplace_back();
                        tree.collider = part.collider;
                        tree.mesh = part.mesh;
                        tree.position = clump.position + applyQuat(clump.rotation, clump.scale * part.local.position);
                        tree.rotation = clump.rotation * part.local.rotation;
                        tree.scale = clump.scale * part.local.scale;
                    }
            }
        };
        return sources;
    }

    void Viewer::BeginPlay()
    {
        if (Playing() || !m_sceneLoaded || !m_document || m_world.StageMode())
            return;
        LeaveCameraView();   // (the game looks through its own; Stop gives the view's own lens back)
        m_playInput = {};
        m_uiInteraction.Reset(m_world.World());
        m_gamepads.Reset();
        m_gameRuntime->SetPhysicsSources(MakePhysicsSources());
        m_gameRuntime->SetNavAgentTypes(NavigationEnabled() ? NavAgentTypes() : std::vector<NavAgentType>());   // (navigation N1: a mesh for each; none while the project has it off)
        ForgetNavigationView();   // (Play builds its own)
        m_fovBeforePlay = m_settings.verticalFovDegrees;
        m_gameCameraWarned = false;
        // ray::Scene::Load: a name, one of the game's scenes (File > Build Settings).
        m_gameRuntime->SetSceneFinder([this](const std::string& name, std::string& error) {
            return m_project ? FindGameScene(name, m_project->GameScenes(), ProjectScenes(), error) : std::string();
        });
        m_gameRuntime->SetSceneIdFinder([this](const Guid& scene, std::string& error) {
            return m_project ? FindGameSceneById(scene, m_project->GameScenes(), ProjectScenes(), error) : std::string();
        });
        // ray::Graphics (game builds GB5): the settings now, and the game changing them.
        m_gameRuntime->SetGraphicsHooks(
            [this] {
                const GameGraphics g = CurrentGraphics();
                return detail::GraphicsData{ uint32_t(g.display), g.vsync ? 1u : 0u, g.resolution, g.bounces, g.fogQuality,
                    g.resolutionScale, g.textureQuality, g.lightPicking };
            },
            [this](const detail::GraphicsData& data) {
                GameGraphics g;
                g.display = data.display == 1 ? GameGraphics::Display::Windowed : GameGraphics::Display::Fullscreen;
                g.vsync = data.vsync != 0;
                g.resolution = data.resolution;
                g.bounces = data.bounces;
                g.fogQuality = data.fogQuality;
                g.resolutionScale = data.resolutionScale;
                g.textureQuality = data.textureQuality;
                g.lightPicking = data.lightPicking;
                if (!m_graphicsFromGame)
                    m_modeBeforeGame = m_mode;   // (the editor's, put back on Stop)
                m_graphicsFromGame = true;
                ApplyGraphics(g.Clamped());
                m_playerChoseGraphics = true;
                if (m_graphicsChanged)
                    m_graphicsChanged(m_graphics);
            },
            [this] {
                const GameGraphics g = GraphicsDefaults().Clamped();
                return detail::GraphicsData{ uint32_t(g.display), g.vsync ? 1u : 0u, g.resolution, g.bounces, g.fogQuality,
                    g.resolutionScale, g.textureQuality, g.lightPicking };
            },
            [this] { return m_playerChoseGraphics; });
        // Photo mode (ray::Graphics::TakePhoto).
        m_gameRuntime->SetPhotoHooks([this] { return StartPhoto(); }, [this] { return TakingPhoto(); });
        // The game's singletons (File > Build Settings): made with the first scene, kept through loads.
        m_gameRuntime->SetAlwaysLoaded(m_project ? m_project->AlwaysLoaded() : std::vector<Guid>());
        // Saving (ray::Save): the slots in the player's own folder for the game (%LOCALAPPDATA%\<Game>\Saves);
        // while playing in the editor, a folder of their own beside it, so testing never touches a player's saves.
        {
            std::filesystem::path saves;
            if (const std::filesystem::path settings = UserSettingsFolder(); !settings.empty() && m_project)
                saves = settings.parent_path() / FromUtf8(GameProgramName(m_project->GameName()) + (m_options.player ? "" : " (Editor)")) / "Saves";
            m_gameRuntime->SetSaveFolder(saves);
            m_gameRuntime->SetSceneIdNow([this] {
                const AssetRecord* record = m_assets && !m_openScene.empty() ? m_assets->FindByPath(m_openScene) : nullptr;
                return record ? record->guid : Guid();
            });
        }
        GameRuntime::ClipHooks clips;
        clips.find = [this](const std::string& name, const std::string& nearClip, std::string& error) { return FindClipByName(name, nearClip, error); };
        clips.info = [this](const std::string& guid, std::string& name, float& seconds) { return ClipInfo(guid, name, seconds); };
        m_gameRuntime->SetClipHooks(std::move(clips));
        // Sound (S1b): a sound's file read the first time the game plays it and kept (until the
        // project's files change).
        GameRuntime::SoundHooks sounds;
        sounds.play = [this](const Guid& sound, int bus, float volume, const float* point, float nearDistance, float farDistance,
                          std::string& error) -> uint32_t {
            const SoundDataRef bytes = GameSoundBytes(sound, error);
            if (!bytes)
                return 0;
            if (point)
                return m_soundScene.PlayAt(Sound(), bytes, float3(point[0], point[1], point[2]), volume, nearDistance, farDistance, error, bus);
            SoundStart start;
            start.volume = volume;
            start.bus = bus;
            return Sound().Play(bytes, start, error);
        };
        sounds.bus = [this](int bus, int what, float a, float b) {
            if (what == 0)
            {
                Sound().SetBusVolume(bus, a);
                // (The player's setting: remembered for their next start, in a game.)
                if (m_volumesChanged)
                {
                    m_playerVolumes[Sound().BusName(bus)] = Sound().BusVolume(bus);
                    m_volumesDirty = true;
                    m_volumesChangedAt = std::chrono::steady_clock::now();
                }
            }
            else if (what == 1)
                Sound().FadeBus(bus, a, b);
            else if (what == 2)
                Sound().Muffle(bus, a, b);
            else
                Sound().PauseBus(bus, a != 0.f);
        };
        sounds.busValue = [this](int bus, int what) -> float {
            switch (what)
            {
            case 0: return Sound().BusVolume(bus);
            case 1: return Sound().BusFade(bus);
            case 2: return Sound().BusMuffle(bus);
            default: return Sound().BusPaused(bus) ? 1.f : 0.f;
            }
        };
        sounds.music = [this](const Guid& sound, float fade, std::string& error) -> uint32_t {
            if (sound.IsNull())
            {
                m_soundScene.StopMusic(Sound(), fade);
                return 0;
            }
            const SoundDataRef bytes = GameSoundBytes(sound, error);
            return bytes ? m_soundScene.PlayMusic(Sound(), bytes, sound, fade, error) : 0;
        };
        sounds.source = [this](flecs::entity entity, int what, float a, float b) {
            if (what == 0)
                m_soundScene.PlaySource(entity, a);
            else if (what == 1)
                m_soundScene.StopSource(Sound(), entity, a);
            else
                m_soundScene.FadeSource(Sound(), entity, a, b);
        };
        sounds.sourcePlaying = [this](flecs::entity entity) { return m_soundScene.SourcePlaying(Sound(), entity); };
        sounds.busOf = [this](const std::string& name) { return Sound().BusOf(name); };
        sounds.stop = [this](uint32_t sound) { Sound().Stop(sound); };
        sounds.playing = [this](uint32_t sound) { return Sound().IsPlaying(sound); };
        m_gameRuntime->SetSoundHooks(std::move(sounds));
        // (A shader's settings by name, for SetShaderValue: the Inspector's list, so a misspelt name is refused.)
        m_gameRuntime->SetShaderFields([this](const std::string& type, const Guid& shader) { return ShaderSettingsOf(type, shader); });
        GameRuntime::ComputeHooks compute;
        compute.read = [this](flecs::entity entity, const char* resource, detail::ComputeReadData& out, std::string& error) {
            const ComputePass* pass = entity.try_get<ComputePass>();
            const SurfaceShader* shader = pass ? m_surfaceShaders.Find(pass->shader) : nullptr;
            return m_computePasses && shader && shader->header.model == ShadingModel::Compute
                && m_computePasses->Read(entity.id(), shader->header, resource, out, error);
        };
        compute.write = [this](flecs::entity entity, const char* buffer, const void* data, uint32_t count, uint32_t elementBytes, std::string& error) {
            const ComputePass* pass = entity.try_get<ComputePass>();
            const SurfaceShader* shader = pass ? m_surfaceShaders.Find(pass->shader) : nullptr;
            return m_computePasses && shader && shader->header.model == ShadingModel::Compute
                && m_computePasses->Write(entity.id(), shader->header, buffer, data, count, elementBytes, error);
        };
        compute.restart = [this](flecs::entity entity) {
            if (m_computePasses)
                m_computePasses->Restart(entity.id());
        };
        m_gameRuntime->SetComputeHooks(std::move(compute));
        if (m_computePasses)
            m_computePasses->RestartAll();   // (a simulation starts with the game, as its objects do)
        // The project's mixing (its own buses, compressors, ducking, the limiter), then the scene's sounds.
        Sound().SetMixing(AudioSettings());
        m_soundScene.SetMusicCrossfade(AudioSettings().musicCrossfade);
        // The volumes: the game's defaults, then the player's own (a game's, from the last time).
        Sound().SetDefaultVolumes(AudioSettings());
        for (const auto& [name, volume] : m_playerVolumes)
            Sound().SetBusVolume(Sound().BusOf(name), volume);
        m_soundScene.Begin();   // (Play on Start sounds start at the first frame)
        LoadSceneSounds();
        m_gameRuntime->Begin(*m_document, m_world, m_gameCode.get());
        FollowGameCamera();   // (from the first frame)
        // A game's start (the player): the splash stays until the scene settles where the game's camera
        // is (its grass and trees placed around it, the light's history filled in).
        if (m_options.player)
        {
            m_heldFrame = nullptr;
            StartSettling();
        }
    }

    void Viewer::LoadPlayScene(const std::string& path)
    {
        // Done between frames, as any scene's opening (UpdateScene: BuildContent), the game going on.
        if (!m_playOrigin)
            m_playOrigin.emplace().path = m_openScene;
        log::info("The game loads %s", path.c_str());
        m_openScene = path;
        m_playSceneLoad = true;
        m_switchingScene = true;
        m_refresh = Refresh::Everything;
    }

    namespace
    {
        // How long a scene settles before it's shown (Settling): frames enough for the light's history
        // to fill in (about 0.15 s at 55 fps), and a limit, so a scene that never settles still shows.
        constexpr uint32_t kSettleFrames = 8;
        constexpr double kSettleSeconds = 3.0;
    }

    void Viewer::HoldFrame()
    {
        nvrhi::ITexture* output = m_post ? GetOutput() : nullptr;
        if (!output || m_viewportSize.x != 0)   // (the Scene panel's picture stays as it is: nothing to keep)
        {
            m_heldFrame = nullptr;
            return;
        }
        const nvrhi::TextureDesc& from = output->getDesc();
        if (!m_heldFrame || m_heldFrame->getDesc().width != from.width || m_heldFrame->getDesc().height != from.height
            || m_heldFrame->getDesc().format != from.format)
        {
            nvrhi::TextureDesc desc;
            desc.width = from.width;
            desc.height = from.height;
            desc.format = from.format;
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "HeldFrame";
            m_heldFrame = GetDevice()->createTexture(desc);
        }
        if (!m_holdCommandList)
            m_holdCommandList = GetDevice()->createCommandList();
        m_holdCommandList->open();
        m_holdCommandList->copyTexture(m_heldFrame, nvrhi::TextureSlice(), output, nvrhi::TextureSlice());
        m_holdCommandList->close();
        GetDevice()->executeCommandList(m_holdCommandList);
    }

    void Viewer::StartSettling()
    {
        m_settling = true;
        m_settleFrames = 0;
        m_settleStart = std::chrono::steady_clock::now();
    }

    void Viewer::UpdateSettling()
    {
        if (!m_settling)
            return;
        ++m_settleFrames;
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - m_settleStart).count();
        if ((m_settleFrames >= kSettleFrames && !m_grassMaking && m_refresh == Refresh::None) || seconds >= kSettleSeconds)
        {
            m_settling = false;
            m_heldFrame = nullptr;   // (its memory back)
            log::debug("The scene shows after %u frames (%.2f s).", m_settleFrames, seconds);
        }
    }

    void Viewer::SetPlayInput(const PlayInput& input)
    {
        m_playInput = input;
        if (input.pointerU < 0.f || input.pointerV < 0.f || m_uiAreaScreen.x < 1.f || m_uiAreaScreen.y < 1.f || m_uiArea.width == 0
            || m_uiArea.height == 0)
            return;
        const float u = (input.pointerU * m_uiAreaScreen.x - float(m_uiArea.x)) / float(m_uiArea.width);
        const float v = (input.pointerV * m_uiAreaScreen.y - float(m_uiArea.y)) / float(m_uiArea.height);
        const bool over = u >= 0.f && u <= 1.f && v >= 0.f && v <= 1.f;
        m_playInput.pointerU = over ? u : -1.f;
        m_playInput.pointerV = over ? v : -1.f;
    }

    void Viewer::PrepareUi(uint32_t width, uint32_t height, float fovDegrees)
    {
        UiWorldView view;
        if (fovDegrees > 0.f)
        {
            // (The camera as the renderers make it: LightingPass::MakeCamera.)
            const CameraState camera = GetCameraState();
            view.valid = true;
            view.position = camera.position;
            view.forward = normalize(camera.forward);
            view.right = normalize(cross(view.forward, camera.up));
            view.up = cross(view.right, view.forward);
            view.tanHalfFovY = tanf(radians(fovDegrees) * 0.5f);
        }
        // The Screens that show on the picture; in the UI view while editing (no camera), every Screen,
        // the ones drawn into textures too (U6c), so they can be laid out there.
        const std::string onPicture;
        CollectUiList(m_uiList, width, height, view, fovDegrees > 0.f || (m_gameRuntime && m_gameRuntime->Playing()) ? &onPicture : nullptr);
        m_uiPixels = float2(float(width), float(height));
    }

    void Viewer::CollectUiList(UiDrawList& list, uint32_t width, uint32_t height, const UiWorldView& view, const std::string* onTexture)
    {
        CpuScope timing(m_profiler.get(), "UI");
        if (!m_ui || !m_document || width == 0 || height == 0)
        {
            list = {};
            return;
        }
        // The pictures by GUID and content (an edited one is read again); one not loaded yet is drawn
        // from the next frame.
        auto keyOf = [this](const std::string& guidText) -> std::string {
            const std::optional<Guid> guid = Guid::Parse(guidText);
            const AssetRecord* record = guid && m_assets ? m_assets->Find(*guid) : nullptr;
            return record && record->type == AssetType::Texture ? guidText + ":" + std::to_string(record->contentHash) : std::string();
        };
        const UiTextureSize sizes = [&](const std::string& guid, uint32_t& w, uint32_t& h) {
            const auto found = m_uiTextures.find(keyOf(guid));
            if (found == m_uiTextures.end() || !found->second || !found->second->texture)
                return false;
            w = found->second->texture->getDesc().width;
            h = found->second->texture->getDesc().height;
            return true;
        };
        // Text's fonts: the engine's own (Inter) for "", else a font asset's file, by GUID and content.
        if (!m_uiFonts)
            m_uiFonts = std::make_unique<UiFonts>([this](const std::string& key, std::vector<uint8_t>& bytes) {
                std::filesystem::path file = "/assets/fonts/Inter-Regular.ttf";
                if (!key.empty())
                {
                    const std::optional<Guid> guid = Guid::Parse(key.substr(0, key.find(':')));
                    const AssetRecord* record = guid && m_assets ? m_assets->Find(*guid) : nullptr;
                    if (!record || record->type != AssetType::Font)
                        return false;
                    file = std::filesystem::path("/project") / FromUtf8(record->path);
                }
                const std::shared_ptr<vfs::IBlob> blob = m_rootFs->readFile(file);
                if (!blob || !blob->data())
                    return false;
                const uint8_t* data = static_cast<const uint8_t*>(blob->data());
                bytes.assign(data, data + blob->size());
                return true;
            });
        UiTextContext text;
        text.fonts = m_uiFonts.get();
        text.keyOf = [this](const std::string& guidText) {
            const std::optional<Guid> guid = Guid::Parse(guidText);
            const AssetRecord* record = guid && m_assets ? m_assets->Find(*guid) : nullptr;
            return record ? guidText + ":" + std::to_string(record->contentHash) : guidText;
        };
        FillCredits();
        CollectUi(*m_document, m_world, float(width), float(height), sizes, list, text, view, onTexture);
        for (const std::string& failure : m_uiFonts->TakeFailures())
            log::warning("Text: couldn't read the font %s; drawn in Inter instead.", failure.c_str());
        for (const std::string& guid : list.textures)
        {
            const std::string key = keyOf(guid);
            if (key.empty() || m_uiTextures.count(key))
                continue;
            const AssetRecord* record = m_assets->Find(*Guid::Parse(guid));
            std::shared_ptr<engine::LoadedTexture> loaded = m_TextureCache->LoadTextureFromFile(TextureFile(record->path, TextureUse::Color, true),
                engine::TextureLoadOptions{ engine::SRGBModeFromBool(true) }, m_CommonPasses.get(), m_commandList);
            if (!loaded || !loaded->texture)
                log::warning("UI: couldn't load the picture %s.", record->path.c_str());
            m_uiTextures[key] = loaded && loaded->texture ? loaded : nullptr;
        }
    }

    void Viewer::DrawUi(nvrhi::ITexture* target, nvrhi::IFramebuffer* framebuffer, const nvrhi::Viewport& viewport)
    {
        DrawUiList(m_uiList, target, framebuffer, viewport);
    }

    void Viewer::DrawUiList(const UiDrawList& list, nvrhi::ITexture* target, nvrhi::IFramebuffer* framebuffer, const nvrhi::Viewport& viewport)
    {
        if (!m_ui || list.quads.empty())
            return;
        std::vector<nvrhi::ITexture*> textures;
        for (const std::string& guid : list.textures)
        {
            if (guid == kUiFontAtlasTexture)
            {
                if (m_uiFonts)
                    m_ui->UploadFontSheet(m_commandList, m_uiFonts->Atlas());
                textures.push_back(m_ui->FontSheet());
                continue;
            }
            const std::optional<Guid> parsed = Guid::Parse(guid);
            const AssetRecord* record = parsed && m_assets ? m_assets->Find(*parsed) : nullptr;
            const auto found = record ? m_uiTextures.find(guid + ":" + std::to_string(record->contentHash)) : m_uiTextures.end();
            textures.push_back(found != m_uiTextures.end() && found->second ? found->second->texture.Get() : nullptr);
        }
        GpuScope timing(m_profiler.get(), m_commandList, "UI");
        if (target)
            m_ui->Render(m_commandList, target, viewport, list, textures);
        else
            m_ui->Render(m_commandList, framebuffer, viewport, list, textures);
    }

    void Viewer::UpdateUiTextures()
    {
        // The textures Screens draw into (U6c): what each wants this frame.
        struct Wanted
        {
            std::string guid;
            int width = 0, height = 0;
            uint8_t redraw = 0;
            float rate = 10.f;
            float3 background = float3(0.f);
        };
        std::vector<Wanted> wanted;
        if (m_ui && m_document && m_assets && !m_settings.testNoUiTextures)
            m_world.World().each([&](flecs::entity entity, const Screen& screen) {
                if (!screen.present || screen.showsOn != 1 || screen.texture.empty() || !m_world.InCurrentStage(entity)
                    || !SceneWorld::ActiveInHierarchy(entity))
                    return;
                for (const Wanted& w : wanted)
                    if (w.guid == screen.texture)
                        return;   // (several Screens on one texture: the first one's size and pace)
                wanted.push_back({ screen.texture, std::clamp(screen.textureWidth, 16, 4096), std::clamp(screen.textureHeight, 16, 4096),
                    screen.redraw, screen.redrawRate, screen.background });
            });

        // Each one's texture as the materials have it (the renderer's cache: the same entry they read
        // their bindless index from), a render target its size, and that index pointed at the target.
        const auto put = [this](int index, nvrhi::ITexture* texture, nvrhi::Format format) {
            GetDevice()->writeDescriptorTable(m_descriptorTable->GetDescriptorTable(),
                nvrhi::BindingSetItem::Texture_SRV(uint32_t(index), texture, format));
        };
        const auto now = std::chrono::steady_clock::now();
        std::vector<std::string> kept;
        for (const Wanted& want : wanted)
        {
            const std::optional<Guid> guid = Guid::Parse(want.guid);
            const AssetRecord* record = guid ? m_assets->Find(*guid) : nullptr;
            if (!record || record->type != AssetType::Texture)
                continue;
            const std::shared_ptr<engine::LoadedTexture> loaded = m_TextureCache->LoadTextureFromFile(
                TextureFile(record->path, TextureUse::Color), engine::TextureLoadOptions{ engine::SRGBModeFromBool(true) },
                m_CommonPasses.get(), m_commandList);
            if (!loaded || !loaded->texture || !loaded->bindlessDescriptor.IsValid())
                continue;
            kept.push_back(want.guid);
            UiTextureTarget& target = m_uiTargets[want.guid];
            const int index = int(loaded->bindlessDescriptor.Get());
            const bool resized = !target.target || int(target.target->getDesc().width) != want.width
                || int(target.target->getDesc().height) != want.height;
            if (resized)
            {
                // Display-encoded values are drawn into it (as into the picture) and read back as colour:
                // typeless, written as plain 8-bit and read as sRGB. Smaller versions down to one pixel,
                // for looking at it from far away and for the light it gives (one brightness a triangle).
                nvrhi::TextureDesc desc;
                desc.width = uint32_t(want.width);
                desc.height = uint32_t(want.height);
                desc.mipLevels = 1;
                for (uint32_t side = uint32_t(std::max(want.width, want.height)); side > 1; side >>= 1)
                    ++desc.mipLevels;
                desc.format = nvrhi::Format::RGBA8_UNORM;
                desc.isTypeless = true;
                desc.isRenderTarget = true;
                desc.initialState = nvrhi::ResourceStates::ShaderResource;
                desc.keepInitialState = true;
                desc.debugName = "UiTexture";
                target.target = GetDevice()->createTexture(desc);
                target.levels.clear();
                for (uint32_t level = 0; level < desc.mipLevels; ++level)
                {
                    const nvrhi::TextureSubresourceSet one(level, 1, 0, 1);
                    // (The UI is drawn encoded into level 0; the smaller ones are averaged as light, through sRGB.)
                    target.levels.push_back(GetDevice()->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(
                        nvrhi::FramebufferAttachment().setTexture(target.target).setSubresources(one)
                            .setFormat(level == 0 ? nvrhi::Format::RGBA8_UNORM : nvrhi::Format::SRGBA8_UNORM))));
                }
                target.hash = 0;
                target.drawn = false;
            }
            if (resized || target.index != index || target.original != loaded->texture)
            {
                target.index = index;
                target.original = loaded->texture;
                put(index, target.target, nvrhi::Format::SRGBA8_UNORM);
            }

            // What it shows now; drawn again by its Redraw.
            CollectUiList(target.list, uint32_t(want.width), uint32_t(want.height), UiWorldView(), &want.guid);
            uint64_t hash = 1469598103934665603ull;
            const auto mix = [&hash](const void* data, size_t bytes) {
                const uint8_t* at = static_cast<const uint8_t*>(data);
                for (size_t i = 0; i < bytes; ++i)
                    hash = (hash ^ at[i]) * 1099511628211ull;
            };
            for (const UiDrawQuad& q : target.list.quads)
            {
                const float numbers[] = { q.x0, q.y0, q.x1, q.y1, q.colour[0], q.colour[1], q.colour[2], q.colour[3], q.borderColour[0],
                    q.borderColour[1], q.borderColour[2], q.borderColour[3], q.radius, q.border, q.shadowSize, q.shadowOffset,
                    q.shadowOpacity, q.u0, q.v0, q.u1, q.v1, q.slant, q.baseline, float(q.texture), q.glyph ? 1.f : 0.f,
                    q.clipped ? q.clipX0 : 0.f, q.clipped ? q.clipY0 : 0.f, q.clipped ? q.clipX1 : 0.f, q.clipped ? q.clipY1 : 0.f };
                mix(numbers, sizeof(numbers));
            }
            mix(&want.background, sizeof(want.background));
            // (A picture or the letters' sheet arriving late changes what is drawn with the same list.)
            for (const std::string& picture : target.list.textures)
            {
                const AssetRecord* image = Guid::Parse(picture) ? m_assets->Find(*Guid::Parse(picture)) : nullptr;
                const auto found = image ? m_uiTextures.find(picture + ":" + std::to_string(image->contentHash)) : m_uiTextures.end();
                const uint8_t there = found != m_uiTextures.end() && found->second ? 1 : 0;
                mix(&there, 1);
            }
            // (New letters change the list itself: each one's place on the letters' sheet is in its rectangle.)
            const double since = target.drawn ? std::chrono::duration<double>(now - target.when).count() : -1.0;
            if (!UiTextureDue(want.redraw, want.rate, hash != target.hash, since))
                continue;
            target.hash = hash;
            target.when = now;
            target.drawn = true;

            GpuScope timing(m_profiler.get(), m_commandList, "UI on textures");
            auto encode = [](float c) {
                c = std::clamp(c, 0.f, 1.f);
                return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.f / 2.4f) - 0.055f;
            };
            m_commandList->clearTextureFloat(target.target, nvrhi::TextureSubresourceSet(0, 1, 0, 1),
                nvrhi::Color(encode(want.background.x), encode(want.background.y), encode(want.background.z), 1.f));
            DrawUiList(target.list, nullptr, target.levels[0],
                nvrhi::Viewport(float(want.width), float(want.height)));
            for (uint32_t level = 1; level < uint32_t(target.levels.size()); ++level)
            {
                engine::BlitParameters blit;
                blit.targetFramebuffer = target.levels[level];
                blit.targetViewport = nvrhi::Viewport(float(std::max(want.width >> level, 1)), float(std::max(want.height >> level, 1)));
                blit.sourceTexture = target.target;
                blit.sourceMip = level - 1;
                blit.sourceFormat = nvrhi::Format::SRGBA8_UNORM;
                m_CommonPasses->BlitTexture(m_commandList, blit, &m_bindingCache);
            }
            // (Read through the bindless table by everything after this, which the command list doesn't
            // follow: left as a shader resource, every level.)
            m_commandList->setTextureState(target.target, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
            m_commandList->commitBarriers();
        }
        // A texture no Screen draws into any more: its own picture back (if it is still where it was).
        for (auto it = m_uiTargets.begin(); it != m_uiTargets.end();)
        {
            if (std::find(kept.begin(), kept.end(), it->first) != kept.end())
            {
                ++it;
                continue;
            }
            const std::optional<Guid> guid = Guid::Parse(it->first);
            const AssetRecord* record = guid && m_assets ? m_assets->Find(*guid) : nullptr;
            if (record && record->type == AssetType::Texture && it->second.original)
            {
                const std::shared_ptr<engine::LoadedTexture> loaded = m_TextureCache->LoadTextureFromFile(
                    TextureFile(record->path, TextureUse::Color), engine::TextureLoadOptions{ engine::SRGBModeFromBool(true) },
                    m_CommonPasses.get(), m_commandList);
                if (loaded && loaded->texture == it->second.original && loaded->bindlessDescriptor.IsValid()
                    && int(loaded->bindlessDescriptor.Get()) == it->second.index)
                    put(it->second.index, it->second.original, nvrhi::Format::UNKNOWN);
            }
            it = m_uiTargets.erase(it);
        }
    }

    void Viewer::UpdatePostAssets()
    {
        // Keyed by GUID and content, so an edited picture or table is read again.
        auto keyOf = [this](const std::string& guidText, const AssetRecord*& record) -> std::string {
            record = nullptr;
            const std::optional<Guid> guid = guidText.empty() ? std::nullopt : Guid::Parse(guidText);
            if (!guid || !m_assets)
                return {};
            record = m_assets->Find(*guid);
            return record ? guidText + ":" + std::to_string(record->contentHash) + (m_compressTextures ? "c" : "p") + std::to_string(m_textureQuality) : guidText + ":missing";
        };
        const AssetRecord* dirt = nullptr;
        const std::string dirtKey = keyOf(m_postSettings.bloomDirtIntensity > 0.f ? m_postSettings.bloomDirt : std::string(), dirt);
        if (dirtKey != m_postDirtKey)
        {
            m_postDirtKey = dirtKey;
            m_postDirt = nullptr;
            if (dirt && dirt->type == AssetType::Texture)
            {
                m_postDirt = m_TextureCache->LoadTextureFromFile(TextureFile(dirt->path, TextureUse::Color),
                    engine::TextureLoadOptions{ engine::SRGBModeFromBool(true) }, m_CommonPasses.get(), m_commandList);
                if (!m_postDirt || !m_postDirt->texture)
                {
                    log::warning("Bloom: couldn't load the Lens Dirt picture %s.", dirt->path.c_str());
                    m_postDirt = nullptr;
                }
            }
            m_post->SetDirt(m_postDirt ? m_postDirt->texture.Get() : nullptr);
        }
        const AssetRecord* lookup = nullptr;
        const std::string lookupKey = keyOf(m_postSettings.lookup, lookup);
        if (lookupKey != m_postLookupKey)
        {
            m_postLookupKey = lookupKey;
            CubeLut table;
            if (lookup && lookup->type == AssetType::Lookup)
            {
                std::string error;
                const std::shared_ptr<vfs::IBlob> blob = m_rootFs->readFile(std::filesystem::path("/project") / FromUtf8(lookup->path));
                if (!blob || !blob->data())
                    log::warning("Colour Lookup: couldn't read %s.", lookup->path.c_str());
                else if (!ParseCubeLut(std::string_view(static_cast<const char*>(blob->data()), blob->size()), table, error))
                {
                    log::warning("Colour Lookup: %s isn't a table this engine reads: %s.", lookup->path.c_str(), error.c_str());
                    table = CubeLut();
                }
            }
            m_post->SetLookup(table.size, std::move(table.rgb));
        }
    }

    std::vector<SceneFile> Viewer::ProjectScenes() const
    {
        std::vector<SceneFile> scenes;
        if (!m_assets)
            return scenes;
        for (const auto& [path, guid] : m_assets->Paths())
            if (AssetTypeFromPath(path) == AssetType::Scene)
                scenes.push_back({ guid, path });
        return scenes;
    }

    bool Viewer::SetAlwaysLoaded(std::vector<Guid> prefabs)
    {
        if (!m_project)
            return false;
        m_project->SetAlwaysLoaded(std::move(prefabs));
        std::string error;
        if (!m_project->Save(error))
        {
            log::error("%s", error.c_str());
            return false;
        }
        return true;
    }

    bool Viewer::SetGameName(std::string name)
    {
        if (!m_project)
            return false;
        m_project->SetGameName(std::move(name));
        std::string error;
        if (!m_project->Save(error))
        {
            log::error("%s", error.c_str());
            return false;
        }
        return true;
    }

    bool Viewer::SetGraphicsDefaults(const GameGraphics& settings)
    {
        if (!m_project)
            return false;
        m_project->SetGraphicsDefaults(settings);
        std::string error;
        if (!m_project->Save(error))
        {
            log::error("%s", error.c_str());
            return false;
        }
        return true;
    }

    SoundSystem& Viewer::Sound()
    {
        if (m_soundStart.joinable())
        {
            m_soundStart.join();
            m_sound.SetMuted(m_soundMuted);
        }
        return m_sound;
    }

    bool Viewer::SoundReady()
    {
        if (m_soundStart.joinable() && m_soundStarted)
            Sound();
        return !m_soundStart.joinable();
    }

    void Viewer::SetSoundMuted(bool muted)
    {
        m_soundMuted = muted;
        if (SoundReady())
            m_sound.SetMuted(muted);
    }

    void Viewer::SaveVolumes()
    {
        m_volumesDirty = false;
        if (m_volumesChanged)
            m_volumesChanged(m_playerVolumes);
    }

    bool Viewer::SetAudioSettings(const GameAudio& settings)
    {
        if (!m_project)
            return false;
        const GameAudio before = m_project->Audio();
        m_project->SetAudio(settings);
        // (Heard at once, while playing too: a compressor's settings while listening. Own buses changed
        // mid-play stop their sounds.)
        Sound().SetMixing(m_project->Audio());
        if (Playing())
        {
            // A default volume moved: heard now, as if the game had started with it.
            const GameAudio& after = m_project->Audio();
            for (int i = 0; i < kBusCount; ++i)
                if (after.buses[i].volume != before.buses[i].volume)
                    Sound().SetBusVolume(i, after.buses[i].volume);
            for (const OwnBus& own : after.own)
            {
                const auto old = std::find_if(before.own.begin(), before.own.end(), [&](const OwnBus& b) { return b.name == own.name; });
                if (old == before.own.end() || old->mixing.volume != own.mixing.volume)
                    Sound().SetBusVolume(Sound().BusOf(own.name), own.mixing.volume);
            }
        }
        m_soundScene.SetMusicCrossfade(m_project->Audio().musicCrossfade);
        std::string error;
        if (!m_project->Save(error))
        {
            log::error("%s", error.c_str());
            return false;
        }
        return true;
    }

    bool Viewer::SetGameIcon(Guid icon)
    {
        if (!m_project)
            return false;
        m_project->SetGameIcon(icon);
        std::string error;
        if (!m_project->Save(error))
        {
            log::error("%s", error.c_str());
            return false;
        }
        return true;
    }

    bool Viewer::SetCreditsAttributionOnly(bool only)
    {
        if (!m_project)
            return false;
        m_project->SetCreditsAttributionOnly(only);
        m_creditsText.clear();
        std::string error;
        if (!m_project->Save(error))
        {
            log::error("%s", error.c_str());
            return false;
        }
        return true;
    }

    bool Viewer::SetPluginSplashLine(bool show)
    {
        if (!m_project)
            return false;
        m_project->SetPluginSplashLine(show);
        std::string error;
        if (!m_project->Save(error))
        {
            log::error("%s", error.c_str());
            return false;
        }
        return true;
    }

    LicenseReport Viewer::MakeProjectLicenseReport(bool gameOnly) const
    {
        if (!m_project || !m_assets)
            return {};
        if (!gameOnly)
            return MakeLicenseReport(m_project->AssetsFolder(), *m_assets);
        const GameAssetUse use = FindGameAssets(*m_project, *m_assets);
        return MakeLicenseReport(m_project->AssetsFolder(), *m_assets, &use.assets);
    }

    std::string Viewer::ProjectCreditsText() const
    {
        if (!m_project)
            return {};
        CreditsOptions options;
        options.attributionOnly = m_project->CreditsAttributionOnly();
        if (const DenoiserPlugin* plugin = LoadedDenoiserPlugin())
            options.pluginNotice = plugin->Notice();
        return CreditsText(m_project->GameName(), MakeProjectLicenseReport(true), options);
    }

    bool Viewer::SetGameScenes(std::vector<Guid> scenes)
    {
        if (!m_project)
            return false;
        m_project->SetGameScenes(std::move(scenes));
        std::string error;
        if (!m_project->Save(error))
        {
            log::error("%s", error.c_str());
            return false;
        }
        return true;
    }

    void Viewer::EndPlay()
    {
        if (!Playing())
            return;
        if (m_volumesDirty)
            SaveVolumes();   // (a volume changed just before Stop)
        m_soundScene.End(Sound());   // (the scene's sounds stop with the game)
        m_gameRuntime->End();
        if (m_computePasses)
            m_computePasses->RestartAll();
        m_playSceneLoad = false;
        // In another of the game's scenes: the scene Play was pressed in opens again (now, if a
        // rebuild is under way, else before the next frame).
        if (m_playOrigin)
        {
            m_openScene = m_playOrigin->path;
            m_returningToOrigin = true;
            m_switchingScene = true;
            m_refresh = Refresh::Everything;
            log::info("Stopped: back to %s", m_openScene.c_str());
        }
        m_playInput = {};
        m_uiInteraction.Reset(m_world.World());
        // The game's graphics settings, in the editor: its own put back (the editor's Edit > Graphics Settings
        // takes over again next frame).
        if (m_graphicsFromGame && !m_options.player)
        {
            m_graphicsFromGame = false;
            m_playerChoseGraphics = false;   // (each Play in the editor is a first start)
            if (m_mode != RenderMode::Reference)
                SetRenderMode(m_modeBeforeGame);
        }
        m_settings.verticalFovDegrees = m_fovBeforePlay;   // (the editor's camera itself is put back by the editor)
        m_camera.verticalFovDegrees = m_fovBeforePlay;
    }

    bool Viewer::LookThroughCamera(flecs::entity_t camera)
    {
        if (Playing() || camera == 0)
            return false;
        const flecs::entity entity(m_world.World(), camera);
        if (!entity.is_alive() || !entity.has<GameCamera>())
            return false;
        if (m_isometric)
            SetIsometric(false);
        if (m_cameraView == 0)
            m_fovBeforeCameraView = m_settings.verticalFovDegrees;
        m_cameraView = camera;
        FollowCameraView(true);
        if (m_cameraView == 0)
            return false;
        log::info("Scene view: looking through %s (move the view to leave it).", SceneDocument::NameOf(entity).c_str());
        return true;
    }

    void Viewer::LeaveCameraView()
    {
        if (m_cameraView == 0)
            return;
        m_cameraView = 0;
        m_settings.verticalFovDegrees = m_fovBeforeCameraView;
        m_camera.verticalFovDegrees = m_fovBeforeCameraView;
        // (A jump of the lens: last frame's light is from another view.)
        if (m_lighting)
            m_lighting->ResetHistory();
        if (m_pathTrace)
            m_pathTrace->ResetAccumulation();
    }

    void Viewer::FollowCameraView(bool placing)
    {
        if (m_cameraView == 0)
            return;
        // Moved since it was put there (the Scene view's own controls): the view is the editor's again.
        if (!placing && (length(m_camera.Position() - m_cameraViewEye) > 1e-4f || length(m_camera.Forward() - m_cameraViewForward) > 1e-4f))
        {
            LeaveCameraView();
            return;
        }
        const flecs::entity entity(m_world.World(), m_cameraView);
        const GameCamera* camera = entity.is_alive() ? entity.try_get<GameCamera>() : nullptr;
        const WorldTransform* transform = entity.is_alive() ? entity.try_get<WorldTransform>() : nullptr;
        if (!camera || !transform)
        {
            LeaveCameraView();   // (deleted, or its Camera removed)
            return;
        }
        const affine3& m = transform->value;
        const float3 eye = m.m_translation;
        const float3 forward = length(m.m_linear.row2) > 1e-6f ? normalize(m.m_linear.row2) : float3(0.f, 0.f, 1.f);   // (its +Z: decision 0017)
        const float fov = std::clamp(camera->fieldOfView, 5.f, 150.f);
        // (Its roll isn't followed: the view stays level, as the game's.)
        m_camera.LookAt(eye, eye + forward * std::max(m_camera.Distance(), 1.f));
        m_cameraViewEye = m_camera.Position();
        m_cameraViewForward = m_camera.Forward();
        if (fov != m_settings.verticalFovDegrees)
        {
            m_settings.verticalFovDegrees = fov;
            m_camera.verticalFovDegrees = fov;
            if (m_pathTrace)
                m_pathTrace->ResetAccumulation();   // (the camera's place is compared each frame; its lens isn't)
        }
    }

    void Viewer::FollowGameCamera()
    {
        m_world.UpdateTransforms();   // (where the game left things this frame)
        GameView view;
        if (!FindGameView(m_world, view))
            return;
        if (view.several && !m_gameCameraWarned)
        {
            m_gameCameraWarned = true;
            log::warning("More than one Camera is switched on: the game looks through %s. Switch the others off.",
                SceneDocument::NameOf(flecs::entity(m_world.World(), view.camera)).c_str());
        }
        // (Its turn about its forward, a roll, isn't followed: the view stays level.)
        m_camera.LookAt(view.eye, view.eye + view.forward);
        m_settings.verticalFovDegrees = view.fieldOfView;
        m_camera.verticalFovDegrees = view.fieldOfView;
    }

    std::optional<box3> Viewer::WorldBounds(flecs::entity entity) const
    {
        const StaticMesh* mesh = entity.try_get<StaticMesh>();
        const WorldTransform* transform = entity.try_get<WorldTransform>();
        if (!mesh || !transform || mesh->mesh >= m_meshes.Table().size())
            return std::nullopt;
        return m_meshes.Info(mesh->mesh).objectSpaceBounds * transform->value;
    }

    nvrhi::ITexture* Viewer::GetOutput() const
    {
        // The picture: either renderer's light after the post effects (PostPass), and the project's own
        // full-screen effect when one ran this frame (PostShaderPass).
        return m_postShaderDrawn && m_postShader ? m_postShader->GetOutput() : m_post->GetOutput();
    }

    void Viewer::SetRenderMode(RenderMode mode)
    {
        if (mode == m_mode || (mode == RenderMode::Reference && !m_pathTrace))
            return;
        m_mode = mode;
        if (mode == RenderMode::Reference)
        {
            m_referencePacing.Start();   // (its first frame untimed: not every pixel at once)
            if (!m_shaderLoading)
                MakeReference();         // (made at start already: this only if it couldn't be then)
            // Compiled into the project's shaders only while it's on (2026-11-04): the first
            // time, minutes in the background, the engine's own drawing it meanwhile.
            WantPasses();
        }
        // Each renderer's history is stale after the other has been running.
        if (m_pathTrace)
            m_pathTrace->ResetAccumulation();
        if (m_lighting)
            m_lighting->ResetHistory();
        UpdateWindowTitle();
        log::info("Render mode: %s", RenderModeName(mode));
    }

    void Viewer::UpdateWindowTitle()
    {
        if (m_options.headless)
            return;
        if (m_options.player)
        {
            // A game's window: its name alone (Build Settings).
            GetDeviceManager()->SetWindowTitle(m_project ? m_project->GameName().c_str() : "RayEngine");
            return;
        }
        // "RayEngine - <project> - <scene>", with an asterisk while the scene has unsaved changes.
        // (The render mode and counts are in the View menu and the Stats panel.)
        std::string title = "RayEngine";
        if (m_project)
        {
            title += " - " + m_project->Name();
            if (!m_openScene.empty())
                title += " - " + ToUtf8(FromUtf8(m_openScene).stem()) + (m_unsaved ? "*" : "");
        }
        GetDeviceManager()->SetWindowTitle(title.c_str());
    }

    void Viewer::UpdateStats()
    {
        std::string renderer = RenderModeName(m_mode);
        if (m_mode != RenderMode::Reference)
            renderer += !m_denoiser ? ", raw" : m_settings.rayDenoiser ? ", RayDenoiser" : (m_settings.dlssRR ? std::string(", ") + DenoiserPluginName() : std::string(", raw"));
        // (Edit > Graphics Settings's bounces: a measurement's numbers depend on them.)
        if (m_settings.maxBounces != 0)
        {
            renderer += ", " + std::to_string(m_settings.maxBounces) + (m_settings.maxBounces == 1 ? " bounce" : " bounces");
            // (The Waters' Underwater Bounces, when fewer: ReSTIR PT's only, water R7.)
            if (m_mode == RenderMode::RealTime && m_settings.underwaterBounces != 0 && m_settings.underwaterBounces < m_settings.maxBounces)
                renderer += " (" + std::to_string(m_settings.underwaterBounces) + " under water)";
        }
        m_stats.renderer = renderer;
        if (m_stats.gpu.empty())   // (the same all session)
        {
            m_stats.graphicsApi = GraphicsApiName(GetDevice()->getGraphicsAPI());
            m_stats.gpu = GraphicsCardName(GetDeviceManager()->GetRendererString());
        }
        m_stats.bounces = m_settings.maxBounces;
        m_stats.instances = m_sceneLoaded && m_document ? m_document->InstanceCount() : 0;
        m_stats.entities = m_world.EntityCount();
        m_stats.gpuInstances = m_gpuScene ? m_gpuScene->Data().instances.size() : 0;
        m_stats.tlas = m_gpuScene ? TlasSummary(m_gpuScene->TlasLastSecond()) : std::string();
        m_stats.leaningInstances = m_gpuScene ? m_gpuScene->LeaningCount() : 0;
        m_stats.deformedCopies = m_deform ? m_deform->ActiveJobCount() - m_deform->SkinnedActiveCount() : 0;
        m_stats.deformedVertices = m_deform ? m_deform->ActiveVertexCount() : 0;
        m_stats.animators = m_animation.LastStats().animators;
        m_stats.skinnedCopies = m_deform ? m_deform->SkinnedJobCount() : 0;
        m_stats.skinnedPosed = m_animation.LastStats().posed;
        m_stats.skinnedMoving = m_deform ? m_deform->SkinnedActiveCount() : 0;
        m_stats.skinnedVertices = m_deform ? m_deform->SkinnedActiveVertices() : 0;
        m_stats.sockets = m_animation.LastStats().sockets;
        m_stats.renderMeshes = m_sceneLoaded ? m_variants.List().size() : m_meshes.Table().size();
        m_stats.decals = m_decalStats.drawn;
        m_stats.decalsMostInCell = m_decalStats.mostInCell;
        m_stats.decalsNotDrawn = m_decalStats.notDrawn;
        m_stats.tables = m_world.Tables();
        m_stats.componentBytes = 0;
        for (const SceneWorld::TableInfo& table : m_stats.tables)
            m_stats.componentBytes += uint64_t(table.entities) * table.bytesPerEntity;
        m_stats.processBytes = ProcessMemoryBytes();
        m_stats.gpuMemoryKnown = m_gpuMemory->Query(m_stats.gpuUsedBytes, m_stats.gpuBudgetBytes);
        const FogPass* fog = m_lighting && m_settings.fog.enabled ? m_lighting->Fog() : nullptr;
        const uint3 grid = fog ? fog->GridSize() : uint3(0u);
        m_stats.fogGrid[0] = grid.x;
        m_stats.fogGrid[1] = grid.y;
        m_stats.fogGrid[2] = grid.z;
        m_stats.fogGridBytes = fog ? fog->MemoryBytes() : 0;
        TallyMemory();
    }

    bool Viewer::WriteStats(const std::string& path)
    {
        GetDevice()->waitForIdle();
        m_profiler->Collect();
        UpdateStats();
        if (!WriteTextFile(FromUtf8(path), FormatStatsJson(m_stats, *m_profiler)))
        {
            log::error("Couldn't write the stats to %s", path.c_str());
            return false;
        }
        log::info("Stats written to %s (frame %.2f ms on average over %u frames)", path.c_str(), m_profiler->Frame().Average(),
            m_profiler->Frame().totalSamples);
        return true;
    }

    void Viewer::RenderToTexture(uint32_t width, uint32_t height)
    {
        // Rendered smaller when DLSS-RR enlarges the image (R4); at the Scene view's size otherwise.
        uint2 render(width, height);
        const bool upscaled = ResolutionApplies() && m_resolution != QualityResolution::Native;
        if (m_dlss)
            render = m_dlss->RenderSize(upscaled ? m_resolution : QualityResolution::Native, width, height);
        else if (upscaled)
            render = ScaledRenderSize(m_resolution, width, height);
        if (m_mode != RenderMode::Reference)
            m_lighting->Resize(render.x, render.y, width, height);
        else if (m_pathTrace)
            m_pathTrace->Resize(width, height);
        m_stats.renderWidth = m_mode != RenderMode::Reference ? render.x : width;
        m_stats.renderHeight = m_mode != RenderMode::Reference ? render.y : height;
        m_stats.resolutionMode = QualityResolutionName(upscaled ? m_resolution : QualityResolution::Native);

        const CameraState camera = GetCameraState();
        // Any camera movement or scene change restarts accumulation.
        if (any(camera.position != m_lastCamera.position) || any(camera.forward != m_lastCamera.forward) || any(camera.up != m_lastCamera.up)
            || m_world.RenderVersion() != m_lastRenderVersion)
        {
            if (m_pathTrace)
                m_pathTrace->ResetAccumulation();
            m_lastCamera = camera;
            m_lastRenderVersion = m_world.RenderVersion();
        }

        m_settings.lightSamples = m_lightSamples;   // (the game's Light Picking)

        // The scene's height fog (the first Height Fog that is on): read every frame, it's a few
        // entities at most. A second one is reported once.
        size_t fogs = 0;
        HeightFog sceneFog;
        m_settings.fog = SceneFog(m_world, &fogs, HeightFog::Quality(std::min(m_fogQuality, 3u) + 1u), &sceneFog);   // (Global: the game's)
        // The Waters' Underwater Bounces (water R7), never more than the global Bounces.
        m_settings.underwaterBounces = EffectiveUnderwaterBounces(SceneUnderwaterBounces(m_world), m_settings.maxBounces);
        if (fogs > 1 && !m_warnedFogs)
            log::warning("Fog: %zu Height Fog components are on; only one counts (switch the others off).", fogs);
        m_warnedFogs = fogs > 1;
        // The post effects (the first of each kind that's on), the same way.
        size_t posts[kPostKinds] = {};
        m_postSettings = ScenePost(m_world, posts);
        m_postSettings.exposure *= m_settings.exposure;
        if (m_settings.exposure > 0.f)
            m_postSettings.exposureStops += std::log2(m_settings.exposure);   // (Automatic: added to what it measures)
        std::string several;
        for (size_t k = 0; k < kPostKinds; ++k)
            if (posts[k] > 1)
                several += (several.empty() ? "" : ", ") + std::string(kPostNames[k]) + " (" + std::to_string(posts[k]) + ")";
        if (!several.empty() && !m_warnedPosts)
            log::warning("Post effects: more than one of a kind is on: %s; only the first of each counts (switch the others off).",
                several.c_str());
        m_warnedPosts = !several.empty();
        // The wind (Deform D1): global values every shader reads, in the engine block below.
        shader::EngineBlock engineBlock = Zeroed<shader::EngineBlock>();
        size_t winds = 0;
        SceneWind(m_world, engineBlock, &winds, &m_swayDistance);
        if (winds > 1 && !m_warnedWinds)
            log::warning("Wind: %zu Wind components are on; only the first counts (switch the others off).", winds);
        m_warnedWinds = winds > 1;
        // The sun (the first Directional Light that is on), the same way.
        size_t suns = 0;
        const shader::SunConstants sunAsSet = SceneSun(m_world, &suns);
        m_sunAsSet = sunAsSet;
        if (suns > 1 && !m_warnedSuns)
            log::warning("Lights: %zu Directional Lights are on; only one counts (switch the others off).", suns);
        m_warnedSuns = suns > 1;
        // The sky (lights and sky K2), the same way: lit by the sun, which shines through its air.
        size_t skies = 0;
        SceneSkySettings sky = SceneSky(m_world, &skies);
        if (skies > 1 && !m_warnedSkies)
            log::warning("Sky: %zu Sky components are on; only one counts (switch the others off).", skies);
        m_warnedSkies = skies > 1;
        // The clouds (lights and sky K4a), the same way: their shader's block is resolved below.
        size_t cloudsOn = 0;
        const SceneCloudSettings clouds = SceneClouds(m_world, &cloudsOn);
        if (cloudsOn > 1 && !m_warnedClouds)
            log::warning("Clouds: %zu Clouds components are on; only one counts (switch the others off).", cloudsOn);
        m_warnedClouds = cloudsOn > 1;
        // (The sun through the sky's air: worked out below, once the sky's material says what air.)
        // The Point and Spot lights (lights and sky L2): every one on, each frame (cheap: a record
        // each; the renderer rewrites only what changed).
        {
            SceneLightList lights = SceneLights(m_world);
            m_settings.localLights = std::move(lights.lights);
            m_settings.localLightEntities = std::move(lights.entities);
        }

        m_profiler->BeginFrame();
        if (++m_framesSinceChange == 16)
            m_profiler->ResetAverages();   // past loading, shader warm-up and the first TLAS build
        m_stats.width = width;
        m_stats.height = height;

        if (m_freshCommandList)
        {
            GetDevice()->waitForIdle();
            m_commandList = GetDevice()->createCommandList(FrameCommandListParameters());
            GetDevice()->runGarbageCollection();
            m_freshCommandList = false;
        }
        m_commandList->open();
        m_profiler->BeginGpuFrame(m_commandList);
        const bool findBadPixels = m_findBadPixels && m_badValues;
        if (findBadPixels)
            m_badValues->BeginFrame(m_commandList);
        // The clouds' shader and settings, worked out again when anything they depend on changed.
        if (clouds.enabled
            && (!m_cloudMaterial.resolved || clouds.shader != m_cloudMaterial.shaderGuid || clouds.settings != m_cloudMaterial.settings
                || m_cloudMaterial.dirty || m_cloudMaterial.assetsVersion != m_assetsVersion
                || m_cloudMaterial.shadersVersion != m_shadersVersion))
            ResolveCloudMaterial(clouds.shader, clouds.settings);
        // The engine's block (surface/EngineBlock.h): the time, last frame's, the wind, and the
        // clouds with their shader's values (every pass reads them there).
        engineBlock.time = float(m_surfaceTime);
        engineBlock.previousTime = m_previousSurfaceTime;
        m_previousSurfaceTime = engineBlock.time;
        SetEngineClouds(engineBlock, clouds, clouds.enabled ? m_cloudMaterial.shader : CLOUD_SHADER_NONE,
            m_clearSkyDescriptor.IsValid() ? int(m_clearSkyDescriptor.Get()) : -1, m_cloudMaterial.volumetric);
        // Their shadows from a map drawn once a frame round the camera (SkyPass::UpdateCloudShadows).
        SetEngineCloudShadows(engineBlock, m_sky && m_sky->CanDrawCloudShadows() && m_cloudShadowDescriptor.IsValid() ? int(m_cloudShadowDescriptor.Get()) : -1,
            SkyPass::kCloudShadowSize, kCloudShadowArea, camera.position, sunAsSet.direction);
        // The clouds as the camera sees them, from the panorama (K4b-2): a volumetric shader's, and
        // since 2026-10-26 a flat one's too (the real-time passes compile no clouds' shader: Clouds
        // Simple worked out per pixel cost the G-buffer pass about 2 ms, the author). Without the pass, none.
        if (engineBlock.cloudShader != CLOUD_SHADER_NONE && m_sky
            && m_sky->CanDrawCloudPanorama() && m_cloudPanoramaDescriptor.IsValid())
            engineBlock.cloudPanoramaTexture = int(m_cloudPanoramaDescriptor.Get());
        // Their cover map (2026-10-24): where the shader's layers have cloud, made a few rows a frame by
        // SkyPass from the shader itself; the marching reads it instead of working the cover out at
        // every step. Dropped at once when the settings change (until the new one is made, the shader
        // works it out as before), or with the measurement switch.
        engineBlock.cloudCoverTexture = -1;
        if (m_sky)
        {
            const bool coverWanted = engineBlock.cloudPanoramaTexture >= 0 && m_cloudMaterial.coverMap && !m_noCloudCover;
            m_sky->PrepareCloudCover(coverWanted, CloudVersion(MakeEngineBlock(engineBlock, &m_cloudMaterial.block)),
                float2(camera.position.x, camera.position.z), engineBlock.time);
            const int coverReady = m_sky->ReadyCloudCover();
            // (Not for the reference, for now: it keeps working the clouds out exactly; decision 0016, item 10.)
            if (coverWanted && coverReady >= 0 && m_cloudCoverDescriptors[coverReady].IsValid() && m_mode != RenderMode::Reference)
            {
                const CloudCoverCopy& copy = m_sky->ReadyCloudCoverCopy();
                engineBlock.cloudCoverTexture = int(m_cloudCoverDescriptors[coverReady].Get());
                engineBlock.cloudCoverCentre = copy.centre;
                engineBlock.cloudCoverTime = copy.time;
            }
        }
        // The simulated ocean (the Water shader): new starting waves when its settings changed, and
        // where this frame's and last frame's waves are (the pass below writes this frame's).
        size_t oceans = 0;
        const OceanSettings ocean = SceneOcean(m_world, m_surfaceShaders, engineBlock, &oceans);
        if (oceans > 1 && !m_warnedOceans)
            log::warning("Water: %zu Waters use a simulated shader (the Water shader or a copy); they share the first one's waves.", oceans);
        m_warnedOceans = oceans > 1;
        engineBlock.oceanCascades = 0;
        // (The rings' centre as FollowOcean will place them this frame: the deform pass reads it.)
        engineBlock.oceanCentre = m_oceanTiles.empty() ? float2(1.0e30f, 0.f) : OceanCentreFrom(m_oceanCentre, DetailPosition());
        for (int c = 0; c < OCEAN_CASCADES; ++c)
            engineBlock.oceanDisplacement[c] = engineBlock.oceanSlopes[c] = engineBlock.oceanPrevious[c] = -1;
        engineBlock.oceanGlitter = -1;
        engineBlock.foamTexture = -1;
        engineBlock.shoreTexture = -1;
        engineBlock.swashTexture = -1;
        engineBlock.wetTexture = -1;
        engineBlock.breakingDepth = 0.f;
        engineBlock.caustics = 0.f;
        engineBlock.causticTexture = -1;
        // The swell near shore (R4a): its turning rate from its length (deep water), half its height.
        const float swellOmega = 6.28318531f / std::sqrt(6.28318531f * std::max(ocean.swellLength, 1.f) / 9.81f);
        const float swellAngle = ocean.swellDirection * 3.14159265f / 180.f;
        const bool shoreWanted = ocean.enabled && ocean.shoreWaves && m_shore && m_shore->Ready();
        // The swash (R4b): driven by the shore's waves, so only with them.
        const bool swashWanted = shoreWanted && ocean.surf && m_swash && m_swash->Ready();
        // Caustics (R6): with Shore Waves (their map has the bottom's depths) and a sun up in the sky.
        const bool causticsWanted = shoreWanted && ocean.caustics && m_caustics && m_caustics->Ready()
            && m_settings.sun.solidAngle > 0.f && m_settings.sun.direction.y > 0.02f;
        // Where the swell first breaks (R4c): the breaking lips curl there, and the swash takes over
        // past where they fall (Surf on, with Shore Waves).
        const float breakingDepth = swashWanted ? shader::ShoreBreakingDepth(swellOmega, 0.5f * ocean.swellHeight) : 0.f;
        // Living foam (R3): how far the water has drifted (3% of the wind's speed, its way: the
        // water's slow surface current), and where the foam's texture lies this frame.
        const float foamStep = std::clamp(engineBlock.time - engineBlock.previousTime, 0.f, 0.1f);
        if (ocean.enabled)
        {
            const float angle = ocean.windDirection * 3.14159265f / 180.f;
            const float2 current = float2(std::sin(angle), std::cos(angle)) * (0.03f * ocean.windSpeed);
            for (int axis = 0; axis < 2; ++axis)
                m_foamDrift[axis] = std::fmod(m_foamDrift[axis] + double(current[axis]) * foamStep, 4096.0);
        }
        const float2 foamDrift = float2(float(m_foamDrift[0]), float(m_foamDrift[1]));
        const float2 foamOrigin = FoamPass::OriginFor(camera.position, foamDrift);
        if (ocean.enabled && m_ocean)
        {
            // (Choppiness and the foam's settings apply as the waves are made each frame: no new
            // starting waves for them.)
            auto shapeOf = [](OceanSettings s) {
                s.choppiness = 0.f;
                s.whitecaps = 0.f;
                s.foamLifetime = 0.f;
                s.shoreWaves = false;
                s.surf = false;
                s.caustics = false;
                s.sprayAmount = 0.f;
                s.waterLevel = 0.f;
                return s;
            };
            const OceanSettings shape = shapeOf(ocean);
            const OceanSettings drawnShape = shapeOf(m_oceanSettings);
            if (!m_oceanDrawn || !(shape == drawnShape))
            {
                // (Made on the GPU from these few numbers, water R7: the wind may change every frame.)
                std::array<shader::OceanSpectrumParameters, OCEAN_CASCADES> spectrum;
                for (int c = 0; c < OCEAN_CASCADES; ++c)
                    spectrum[c] = OceanSpectrumFrom(ocean, c);
                m_ocean->SetSpectrum(spectrum, OceanChangeIsContinuous(drawnShape, shape));
                m_oceanDrawn = true;
            }
            m_oceanSettings = ocean;
            if (m_ocean->Ready())
            {
                const int next = m_ocean->NextSet();
                const int previous = m_ocean->PreviousValid() ? 1 - next : next;
                engineBlock.oceanCascades = OCEAN_CASCADES | (m_oceanDetailBuilt << 8);   // (the rings' detail: OceanRingDetail)
                for (int c = 0; c < OCEAN_CASCADES; ++c)
                {
                    engineBlock.oceanDisplacement[c] = int(m_oceanDisplacement[next][c].Get());
                    engineBlock.oceanSlopes[c] = int(m_oceanSlopes[next][c].Get());
                    engineBlock.oceanPrevious[c] = int(m_oceanDisplacement[previous][c].Get());
                }
                engineBlock.oceanGlitter = int(m_oceanGlitter.Get());   // (the sun's glitter: R7)
                // Living foam (R3): the texture written this frame, where it lies, the drift.
                if (m_foam && m_foam->Ready())
                {
                    engineBlock.foamTexture = int(m_foamDescriptors[m_foam->NextTexture()].Get());
                    engineBlock.foamOrigin = foamOrigin;
                    engineBlock.foamDrift = foamDrift;
                }
                // The shore map (R4a), as last frame's pass left it (this frame's is made after the
                // scene's acceleration structure, below).
                if (shoreWanted && m_shore->Written())
                {
                    engineBlock.shoreTexture = int(m_shoreDescriptors[m_shore->Readable()].Get())
                        | (m_settings.testShoreMapPlain ? SHORE_TEXTURE_PLAIN : 0);   // (a measurement: Tests > Shore Map Blended Plainly)
                    engineBlock.waterLevel = ocean.waterLevel;
                    engineBlock.shoreOrigin = m_shore->Origin();
                    engineBlock.shoreOmega = swellOmega;
                    engineBlock.shoreAmplitude = 0.5f * ocean.swellHeight;
                    engineBlock.shoreSwellWay = float2(std::sin(swellAngle), std::cos(swellAngle));
                    engineBlock.breakingDepth = breakingDepth;
                    // Caustics (R6), as last frame's pass left their map; only the sun's light takes
                    // them (last frame's sun: this frame's is worked out below).
                    if (causticsWanted)
                    {
                        // (Its way also when there's no map yet: the pass below makes this frame's for it.)
                        engineBlock.causticSun = normalize(m_settings.sun.direction);
                        // (Its disc's radius and half a degree more: last frame's sun, a little moved.)
                        engineBlock.causticSunCos = std::cos(std::acos(std::clamp(m_settings.sun.cosRadius, -1.f, 1.f)) + 0.0087f);
                        if (m_caustics->Written())
                        {
                            engineBlock.caustics = 1.f;
                            engineBlock.causticTexture = int(m_causticDescriptors[m_caustics->Readable()].Get());
                            engineBlock.causticOrigin = m_caustics->Origin();
                        }
                    }
                    // The swash (R4b), as last frame's pass left it.
                    if (swashWanted && m_swash->Written())
                    {
                        engineBlock.swashTexture = int(m_swashDescriptors[m_swash->Readable()].Get());
                        engineBlock.swashOrigin = m_swash->Origin();
                        if (ocean.wetSand)
                            engineBlock.wetTexture = int(m_wetDescriptors[m_swash->Readable()].Get());
                    }
                }
            }
        }
        // Wakes: what moves through the simulated water (while playing: the game's Rigidbodies and
        // Characters crossing its level, near the camera) pushes it about. Stepped here, before the
        // block is written, so everything after reads this frame's map; nothing runs with nothing in
        // the water (and for a few seconds after).
        if (m_ripples && m_ripples->Ready() && engineBlock.oceanCascades != 0 && ocean.wakes)
        {
            const float3 eye = DetailPosition();
            const float2 origin = WakeOriginFor(eye);
            const float step = foamStep * (Playing() && m_gameRuntime ? m_gameRuntime->TimeScale() : 1.f);
            std::vector<shader::RippleBody> bodies;
            if (Playing() && m_gameRuntime)
            {
                // (Give or take the swell's height: a thing in a trough or on a crest is still in the water.)
                const float reach = 0.5f * ocean.swellHeight + 0.3f;
                std::vector<PhysicsWorld::MovingBody> moving;
                m_gameRuntime->Physics().MovingBodies(float3(origin.x, ocean.waterLevel - reach, origin.y),
                    float3(origin.x + RIPPLE_AREA, ocean.waterLevel + reach, origin.y + RIPPLE_AREA), moving);
                std::vector<WakeBox> boxes;
                for (const PhysicsWorld::MovingBody& body : moving)
                    boxes.push_back({ uint64_t(body.object), body.min, body.max });
                bodies = WakeBodies(boxes, ocean.waterLevel, reach, float2(eye.x, eye.z), step, m_wakeLast);
            }
            else
                m_wakeLast.clear();
            const int map = m_ripples->Update(m_commandList, origin, bodies, step, m_profiler.get());
            if (map >= 0)
                engineBlock.oceanCascades |= uint32_t(m_rippleDescriptors[size_t(map)].Get() + 1) << OCEAN_WAKE_SHIFT;
        }
        else if (m_ripples)
            m_ripples->Forget();
        SurfaceBlock engineAndClouds = MakeEngineBlock(engineBlock, &m_cloudMaterial.block);
        if (m_sky && engineBlock.cloudShader != CLOUD_SHADER_NONE)
        {
            // The clouds' baked noise, made the first time there are clouds (K4b-2b).
            m_sky->MakeCloudNoise(m_commandList);
            if (m_sky->CloudNoiseMade() && m_cloudShapeDescriptor.IsValid() && m_cloudDetailDescriptor.IsValid())
                SetCloudNoise(engineAndClouds, int(m_cloudShapeDescriptor.Get()), int(m_cloudDetailDescriptor.Get()));
            else
                SetCloudNoise(engineAndClouds, -1, -1);
        }
        // Decals: packed into the buffer's room when they changed; the engine's block says where (0: none).
        UpdateDecals();
        UpdateUiTextures();   // (U6c: the Screens drawn into textures, before anything reads them)
        {
            const uint32_t decalsAt = m_settings.testNoDecals ? 0u : m_decalsAt;
            std::memcpy(&engineAndClouds[offsetof(shader::EngineBlock, decalsAt) / 4], &decalsAt, sizeof(decalsAt));
        }
        if (m_surfaces.buffer)
            m_commandList->writeBuffer(m_surfaces.buffer, engineAndClouds.data(), sizeof(engineAndClouds), 0);
        // The scene's Surface Effect: its block after the engine's, written when it changes (and every
        // frame the buffer may be new: it's made again with the materials). The reference tracer starts
        // again when it changes, as when a material does.
        if (m_surfaces.buffer)
        {
            const PostShaderLook& effect = ResolveSurfaceEffect();
            SurfaceBlock block = effect.shader >= 0 && !m_settings.testNoSurfaceEffect ? effect.block : NoSurfaceEffectBlock();
            if (effect.shader < 0 || m_settings.testNoSurfaceEffect)
                block[0] = kNoSurfaceEffect;
            m_commandList->writeBuffer(m_surfaces.buffer, block.data(), sizeof(block), kSurfaceEffectOffset);
            if (block != m_surfaceEffectWritten)
            {
                m_surfaceEffectWritten = block;
                if (m_pathTrace)
                    m_pathTrace->ResetAccumulation();
            }
        }
        // The Fog's own Shader (decision 0025), the same way. (Here, not where the fog is read: it can load
        // its textures, which takes this frame's command list.)
        m_settings.fog.shaded = ResolveFogShader(m_settings.fog.enabled ? &sceneFog : nullptr).shader >= 0 && !m_settings.testNoFogShader ? 1u : 0u;
        if (m_surfaces.buffer && m_settings.fog.shaded != 0)
        {
            m_commandList->writeBuffer(m_surfaces.buffer, m_fogLook.block.data(), sizeof(SurfaceBlock), kVolumeBlockOffset);
            if (m_fogLook.block != m_fogBlockWritten)
            {
                m_fogBlockWritten = m_fogLook.block;
                if (m_pathTrace)
                    m_pathTrace->ResetAccumulation();
            }
        }
        // The project's own compute passes (decision 0024): before anything is drawn or moved, so every
        // shader this frame reads what they made (ComputeTexture).
        RunComputePasses(m_stats.renderWidth, m_stats.renderHeight, width, height, camera.position, engineBlock.time,
            std::max(0.f, engineBlock.time - engineBlock.previousTime), engineAndClouds);
        // The scene's Volumes filled (decision 0025, step 2), before anything is lit.
        UpdateVolumes(camera, engineAndClouds);
        // This frame's waves, before anything moves vertices by them (the deform pass) or reads them.
        if (engineBlock.oceanCascades != 0)
        {
            m_ocean->Update(m_commandList, m_surfaceTime, ocean.choppiness, m_profiler.get());
            // Then the foam from them (the set just written: the one before the ocean's next).
            if (engineBlock.foamTexture >= 0)
            {
                FoamPass::Shore shore;
                shore.on = engineBlock.shoreTexture >= 0;
                shore.map = m_shore ? m_shore->Readable() : 0;
                shore.origin = engineBlock.shoreOrigin;
                shore.omega = engineBlock.shoreOmega;
                shore.amplitude = engineBlock.shoreAmplitude;
                shore.swellWay = engineBlock.shoreSwellWay;
                FoamPass::Swash swash;
                swash.on = engineBlock.swashTexture >= 0;
                swash.map = m_swash ? m_swash->Readable() : 0;
                swash.origin = engineBlock.swashOrigin;
                swash.breakingDepth = m_settings.testWaterFoamOverSwash ? 0.f : engineBlock.breakingDepth;
                // (The wakes' map this frame's step wrote, when there is one: foam where a wake churns the water.)
                FoamPass::Wake wake;
                wake.on = m_ripples && (engineBlock.oceanCascades >> OCEAN_WAKE_SHIFT) != 0u && m_ripples->Readable() >= 0;
                wake.map = wake.on ? m_ripples->Readable() : 0;
                wake.foam = ocean.wakeFoam;
                m_foam->Update(m_commandList, 1 - m_ocean->NextSet(), foamOrigin, foamStep, foamDrift, shader::FoamThreshold(ocean.whitecaps),
                    ocean.foamLifetime, engineBlock.time, shore, swash, wake, m_profiler.get());
            }
        }
        else if (m_ocean)
        {
            m_ocean->ForgetHistory();   // (when it comes back, its old waves aren't last frame's)
            if (m_foam)
                m_foam->Forget();
        }
        m_scene->Refresh(m_commandList, m_frameCounter);
        FollowOcean();
        UpdateSculptedTerrain();
        UpdateGrass();
        m_settings.particlePool = nullptr;
        m_settings.particleChunks = nullptr;
        m_settings.particleChunkCount = 0;
        m_settings.particleSmoke = false;
        m_settings.particleShapes = nullptr;
        m_settings.localLightParts.clear();
        m_settings.glowLights.clear();
        if (m_gpuScene)
            m_gpuScene->SetSolidParticles({}, nullptr);   // (set again below while there are any: P4)
        // Particles (P1): simulated here, drawn over the real-time image after the denoiser (below);
        // before the GPU scene, whose solid particles (P4) are instances placed from them before its TLAS.
        // The Reference renderer traces them (P5d) standing still, as its moving materials do (no time
        // passes there: its picture adds up over frames). (The final image only: the debug views have none.)
        if (m_particles && m_particles->Ready() && m_lighting && !m_particlesOff && m_settings.debugView == uint32_t(DebugView::Final))
            SimulateParticles(camera.position, m_mode == RenderMode::Reference && !m_recording ? 0.f
                    : foamStep * (Playing() && m_gameRuntime ? m_gameRuntime->TimeScale() : 1.f),   // (the game's time scale: UI U4c)
                engineBlock.time, engineAndClouds,
                engineBlock.windDirection, engineBlock.windStrength, engineBlock.gustStrength, engineBlock.turbulence);
        else
        {
            m_particleBook.Clear();
            if (m_particles)
                m_particles->Forget();
        }
        AddVolumeLights();   // (after the particles': the light list's last)
        // (Deforming meshes are moved in there, between the instances and the TLAS: Deform D2, D5.)
        m_gpuScene->SetTlasRefit(!m_tlasRebuildEveryFrame);
        m_gpuScene->SetTlasFastBuild(!m_tlasForTracing);
        m_gpuScene->SetLeanView(camera.position, m_swayEverywhere ? 0.f : m_swayDistance);
        // (An unattended render has no Animate step: held poses and blend shapes put on here, unmoving.)
        if (m_options.headless && m_sceneLoaded)
            UpdateAnimation(0.f);
        m_gpuScene->Update(m_commandList, m_world, m_meshes, m_profiler.get());
        // The shore map for next frame's waves (R4a): after the acceleration structure it traces.
        if (shoreWanted && engineBlock.oceanCascades != 0)
            m_shore->Update(m_commandList, m_gpuScene->GetTlas(), ShorePass::OriginFor(camera.position), ocean.waterLevel, swellOmega,
                m_gpuScene->ContentVersion(), m_surfaceTime, m_profiler.get());
        else if (m_shore)
            m_shore->Forget();
        // The swash for next frame's water (R4b): after the shore map, whose waves drive it.
        if (swashWanted && engineBlock.oceanCascades != 0 && m_shore->Written())
        {
            SwashPass::Shore shore;
            shore.on = true;
            shore.map = m_shore->Readable();
            shore.origin = m_shore->Origin();
            shore.omega = swellOmega;
            shore.amplitude = 0.5f * ocean.swellHeight;
            shore.swellWay = float2(std::sin(swellAngle), std::cos(swellAngle));
            shore.breakingDepth = breakingDepth;
            m_swash->Update(m_commandList, m_gpuScene->GetTlas(), SwashPass::OriginFor(camera.position), ocean.waterLevel, foamStep,
                engineBlock.time, shore, m_gpuScene->ContentVersion(), m_surfaceTime, m_profiler.get());
        }
        else if (m_swash)
            m_swash->Forget();
        // Caustics for next frame (R6): the sun's light followed down through this frame's waves. Not
        // made while none of the map is in view (kept as it was: 2026-11-10, up to 0.5 ms "for
        // something you cant even see half the time"); still wanted, so not forgotten either.
        const bool causticsSeen = CausticsInView(CausticsPass::OriginFor(camera.position), ocean.waterLevel, camera.position, camera.forward,
            camera.up, m_settings.verticalFovDegrees, float(width) / float(std::max(height, 1u)));
        if (causticsWanted && !causticsSeen)
            ;
        else if (causticsWanted && engineBlock.oceanCascades != 0 && engineBlock.shoreTexture >= 0 && m_surfaces.buffer)
            m_caustics->Update(m_commandList, m_surfaces.buffer, m_descriptorTable->GetDescriptorTable(), CausticsPass::OriginFor(camera.position),
                engineBlock.causticSun, uint32_t(m_frameCounter), m_profiler.get());
        else if (m_caustics)
            m_caustics->Forget();
        // Spray and mist over the surf (R5): made where the shore's waves break (with Shore Waves),
        // drawn by the fog's grid (a fog of no thickness when the scene has none).
        m_settings.sprayOn = false;
        // (Real-time modes only: the reference doesn't draw it yet.)
        const bool sprayWanted = shoreWanted && ocean.sprayAmount > 0.f && engineBlock.oceanCascades != 0 && m_shore->Written()
            && m_spray && m_spray->Ready() && m_lighting && m_mode != RenderMode::Reference;
        if (sprayWanted)
        {
            SprayPass::Shore shore;
            shore.map = m_shore->Readable();
            shore.origin = m_shore->Origin();
            shore.omega = swellOmega;
            shore.amplitude = 0.5f * ocean.swellHeight;
            shore.swellWay = float2(std::sin(swellAngle), std::cos(swellAngle));
            shore.curlFootprint = 2.f * OCEAN_RING_TILE / OCEAN_RING_QUADS;   // (the lips as the nearest vertices draw them; measured with Surf off too)
            const float windAngle = ocean.windDirection * 3.14159265f / 180.f;
            const float2 wind = float2(std::sin(windAngle), std::cos(windAngle)) * ocean.windSpeed;
            const float3 sprayOrigin = SprayPass::OriginFor(camera.position, ocean.waterLevel);
            m_spray->Update(m_commandList, sprayOrigin, ocean.waterLevel, foamStep, wind, engineBlock.time, ocean.sprayAmount, shore, m_profiler.get());
            m_settings.sprayOn = true;
            m_settings.sprayOrigin = sprayOrigin;
            // (Out to the grid's far corners from the camera, however high it is: a fog of no
            // thickness only when the scene has none.)
            const float across = 0.5f * SPRAY_NX * SPRAY_CELL * 1.4143f + SPRAY_STEP;
            const float up = std::max(camera.position.y - ocean.waterLevel, 0.f) + SPRAY_NY * SPRAY_CELL;
            m_settings.fog = FogForSpray(m_settings.fog, std::min(std::sqrt(across * across + up * up), 300.f));
        }
        else if (m_spray)
            m_spray->Forget();
        // (No smoke for a couple of seconds: its volume's memory given back.)
        if (m_lighting && m_lighting->Fog())
            m_lighting->Fog()->ReleaseIdleSmoke(m_settings.particleSmoke);
        // Deform D5: instances added to a Per Instance mesh need copies of their own: the meshes
        // again, between frames.
        // Once per change: if the upload that asked for them still came up short (it counted the
        // instances some other way), it isn't asked for again until the scene changes.
        if (!m_gpuScene->NeedsMoreCopies())
            m_copiesRequested = false;
        else if (m_sceneLoaded && m_world.EntityCount() != m_copiesGaveUpAt)
        {
            if (!m_copiesRequested)
            {
                m_refresh = std::max(m_refresh, Refresh::RenderMeshes);
                m_copiesRequested = true;
            }
            else if (m_refresh == Refresh::None)
            {
                log::warning("Deform: a Per Instance material's instances are sharing copies (the count was off); "
                             "they get their own when the scene next changes.");
                m_copiesGaveUpAt = m_world.EntityCount();
                m_copiesRequested = false;
            }
        }
        if (m_sky)
        {
            // Its material (lights and sky K3), worked out again when anything it depends on changed.
            if (sky.shader != m_skyMaterial.shaderGuid || sky.settings != m_skyMaterial.settings || m_skyMaterial.dirty
                || m_skyMaterial.assetsVersion != m_assetsVersion || m_skyMaterial.shadersVersion != m_shadersVersion)
                ResolveSkyMaterial(sky.shader, sky.settings);
            // Its block in the scene's buffer, for its SkyDetail (each ray that reaches the sky): every
            // frame (the buffer may be new), "none" when its shader has no such function, there is no
            // sky, or Tests > No Sky Detail is on.
            if (m_surfaces.buffer)
            {
                const bool detail = sky.enabled && m_skyMaterial.shader != SKY_SHADER_NONE && m_skyMaterial.detail && !m_settings.testNoSkyDetail;
                const SurfaceBlock block = detail ? m_skyMaterial.block : NoSkyDetailBlock();
                m_commandList->writeBuffer(m_surfaces.buffer, block.data(), sizeof(block), kSkyBlockOffset);
                if (block != m_skyDetailWritten)
                {
                    m_skyDetailWritten = block;
                    if (m_pathTrace)
                        m_pathTrace->ResetAccumulation();
                }
            }
            sky.atmosphere = m_skyMaterial.air.atmosphere;
            sky.haze = m_skyMaterial.air.haze;
            sky.groundColour = m_skyMaterial.air.groundColour;
            m_settings.sun = SunThroughSky(sky, sunAsSet);
            SkyShaderChoice choice;
            choice.shader = m_skyMaterial.shader;
            choice.animated = m_skyMaterial.animated;
            choice.time = float(m_surfaceTime);
            choice.materialVersion = m_skyMaterial.version;
            shader::SkyPassConstants skyConstants = MakeSkyPassConstants(sky, sunAsSet, m_settings.sun, choice);
            // The clouds in front of the sky: drawn again when they change, every frame while they drift.
            skyConstants.cloudShader = engineBlock.cloudShader;
            // (Four times a second while they drift: clouds move a few metres in that, too little to see
            // in the light they give; the clouds seen directly and their shadows move every frame.)
            // (And while the volumetric clouds' panorama, which the map is made from, settles: K4b-2.)
            skyConstants.cloudTime = engineBlock.cloudShader != CLOUD_SHADER_NONE
                    && (m_cloudMaterial.animated || (engineBlock.cloudPanoramaTexture >= 0 && m_sky->CloudPanoramaSettling()))
                ? std::floor(engineBlock.time * kCloudSkyRedrawsPerSecond) / kCloudSkyRedrawsPerSecond : 0.f;
            skyConstants.cloudVersion = engineBlock.cloudShader != CLOUD_SHADER_NONE ? CloudVersion(engineAndClouds) : 0u;
            {
                // (Timed: with drifting clouds the map is drawn every frame; near 0 when nothing changed.)
                {
                    GpuScope skyTiming(m_profiler.get(), m_commandList, "Sky and clouds");
                    m_sky->Update(m_commandList, skyConstants, engineAndClouds,   // (only when something changed)
                        m_skyMaterial.shader != SKY_SHADER_NONE ? &m_skyMaterial.block : nullptr, m_descriptorTable->GetDescriptorTable());
                }
                {
                    GpuScope shadowTiming(m_profiler.get(), m_commandList, "Sky and clouds: shadows");
                    m_sky->UpdateCloudShadows(m_commandList, engineAndClouds, m_cloudMaterial.animated, m_descriptorTable->GetDescriptorTable());
                }
                {
                    GpuScope coverTiming(m_profiler.get(), m_commandList, "Sky and clouds: cover map");
                    m_sky->RecordCloudCover(m_commandList, engineAndClouds, m_descriptorTable->GetDescriptorTable());
                }
                if (engineBlock.cloudPanoramaTexture >= 0)
                {
                    // The volumetric clouds as the camera sees them, a share a frame (K4b-2).
                    GpuScope panoramaTiming(m_profiler.get(), m_commandList, "Sky and clouds: panorama");
                    // (An off sun as nothing at all: its other numbers mean nothing.)
                    const bool sunOn = shader::SunEnabled(m_settings.sun);
                    m_sky->UpdateCloudPanorama(m_commandList, engineAndClouds, m_cloudMaterial.animated, camera.position,
                        sunOn ? m_settings.sun.direction : float3(0.f), sunOn ? m_settings.sun.irradiance : float3(0.f),
                        m_descriptorTable->GetDescriptorTable());
                }
            }
            if (findBadPixels)
            {
                // (In the order they're made: the first with bad pixels is where they started.)
                m_badValues->Check(m_commandList, m_sky->ClearSky(), "Sky without clouds");
                if (engineBlock.cloudPanoramaTexture >= 0)
                {
                    m_badValues->Check(m_commandList, m_sky->CloudPanorama(), "Cloud panorama");
                    m_badValues->Probe(m_commandList, m_sky->CloudPanoramaProbe(), SkyPass::kCloudPanoramaProbeBytes);
                }
                m_badValues->Check(m_commandList, m_sky->Environment(), "Sky with clouds (lighting)");
                m_badValues->Check(m_commandList, m_sky->Average(), "Sky's average");
            }
            m_settings.environment = m_sky->Environment();
            m_settings.environmentVersion = m_sky->Version();
            m_settings.environmentPdf = m_sky->BrightnessTable();
            m_settings.environmentLit = m_sky->Lit();
            m_settings.environmentAverage = m_sky->Average();
        }
        else
            m_settings.sun = SunThroughSky(sky, sunAsSet);   // (no sky pass: a clear day's air)
        {
            CpuScope timing(m_profiler.get(), "Record frame");
            m_settings.skin = m_surfaces.skin;
            m_settings.hair = m_surfaces.hair;
            m_settings.waitForOwnPasses = m_options.headless || Recording();   // (a film's first picture has its skin and hair)
            if (m_mode != RenderMode::Reference)
            {
                // The noise meter: the raw light, the picture the denoiser is handed, and the one it gives back.
                const auto measure = [this](NoiseMeter& meter, nvrhi::ICommandList* list, nvrhi::ITexture* picture) {
                    const uint64_t key = (m_lighting->LightKey() * 31u + m_gpuScene->TransformVersion() * 1000003u + m_gpuScene->ContentVersion()) * 31u
                        + DenoiserKey();
                    meter.Add(list, picture, picture->getDesc().width, picture->getDesc().height, m_lighting->GetViewZ(), key);
                };
                const bool measuring = m_noiseMeterOn && m_noiseLight && m_noiseIn && m_noiseOut;
                if (measuring)
                    m_lighting->SetOnNoisyPicture([&](nvrhi::ICommandList* list, nvrhi::ITexture* noisy) { measure(*m_noiseIn, list, noisy); });
                // (Lamps in glass behind glass, limited by what the picture shows: not in a training capture.)
                const float shown = m_post ? m_post->Exposure(m_postSettings) : m_settings.exposure;
                m_settings.laterGlassLimit = shown > 0.f && m_options.capturePath.empty() && m_options.captureTargetsPath.empty()
                    ? m_settings.glassLampLimit / shown : 0.f;
                m_lighting->Render(m_commandList, *m_scene, *m_gpuScene, m_meshes, camera, m_settings, m_frameCounter,
                    m_mode == RenderMode::RealTime, m_denoiser);
                if (measuring)
                {
                    m_lighting->SetOnNoisyPicture(nullptr);
                    measure(*m_noiseLight, m_commandList, m_lighting->GetNoisyDiffuse());
                    measure(*m_noiseOut, m_commandList, m_lighting->GetOutput());
                }
            }
            else
            {
                // The fog's paths sample the lights directly (step F3), and Point and Spot lights are
                // only ever sampled directly (L2): the same light list.
                const bool listedLights = (m_settings.fog.enabled || !m_settings.localLights.empty()) && m_lighting;
                if (listedLights)
                    m_lighting->UpdateLights(m_commandList, *m_scene, *m_gpuScene, m_meshes, m_settings);
                // Smoke (P5d): its volume filled (the fog's passes don't run here), a medium the paths
                // go through. (Standing still: the same every frame.)
                m_settings.smokeVolume = nullptr;
                m_settings.smokeMost = nullptr;
                if (m_settings.particleSmoke && m_lighting && m_lighting->Fog()
                    && m_lighting->Fog()->FillSmoke(m_commandList,
                        FogPass::Particles{ m_settings.particlePool, m_settings.particleChunks, m_settings.particleChunkCount, true,
                            m_settings.particleSmokeOrigin, m_settings.particleSmokeCells, m_settings.particleSmokeCell },
                        m_frameCounter, m_profiler.get()))
                {
                    m_settings.smokeVolume = m_lighting->Fog()->SmokeVolume();
                    m_settings.smokeMost = m_lighting->Fog()->SmokeMost();
                }
                const char* section = m_settings.rayTracingPipeline ? "Path tracing (reference, pipeline)" : "Path tracing (reference)";
                // Slow (thick volumetric clouds): trace part of the screen a frame, so the editor
                // stays usable (2026-10-23: "the entire editor slows to the point where I can
                // barely click ReSTIR back on in the menus").
                const Profiler::Timing* timing = m_profiler ? m_profiler->FindGpuTiming(section) : nullptr;
                if (!m_offscreen && timing && timing->samples != m_referenceTimingsSeen)
                {
                    m_referenceTimingsSeen = timing->samples;
                    m_referencePacing.Update(timing->latest);
                }
                m_pathTrace->SetStep(m_offscreen ? 1u : m_referencePacing.step);
                GpuScope gpuTiming(m_profiler.get(), m_commandList, section);
                m_pathTrace->Render(m_commandList, *m_scene, *m_gpuScene, camera, m_settings, m_frameCounter,
                    listedLights ? m_lighting->LightBuffer() : nullptr, listedLights ? m_lighting->LightPowerTable() : nullptr,
                    listedLights ? m_lighting->GetLightCount() : 0, listedLights ? m_lighting->GetLocalLightCount() : 0);
            }
            if (findBadPixels && m_mode != RenderMode::Reference)
            {
                m_badValues->Check(m_commandList, m_lighting->GetCameraLight(), "Camera's pass: light seen");
                m_badValues->Check(m_commandList, m_lighting->GetGlassReflection(), "Camera's pass: water and glass reflection");
            }
            // The particles over the denoised image, before the post effects (P1).
            if (m_mode != RenderMode::Reference && m_particles && m_particles->ChunkCount() > 0 && m_lighting->GetOutput())
            {
                const float3 f = normalize(camera.forward);
                const float3 r = normalize(cross(f, camera.up));
                shader::ParticleDrawConstants drawConstants = Zeroed<shader::ParticleDrawConstants>();
                drawConstants.cameraPosition = camera.position;
                drawConstants.cameraForward = f;
                drawConstants.cameraRight = r;
                drawConstants.cameraUp = cross(r, f);
                drawConstants.tanHalfFovY = std::tan(radians(m_settings.verticalFovDegrees) * 0.5f);
                const nvrhi::TextureDesc& outputDesc = m_lighting->GetOutput()->getDesc();
                const nvrhi::TextureDesc& depthDesc = m_lighting->GetViewZ()->getDesc();
                drawConstants.aspect = float(outputDesc.width) / float(std::max(outputDesc.height, 1u));
                drawConstants.softDepth = 0.02f;
                drawConstants.outputSize = float2(float(outputDesc.width), float(outputDesc.height));
                drawConstants.viewZSize = float2(float(depthDesc.width), float(depthDesc.height));
                // Lit particles' light (P2a): the fog's grid as it was lit this frame, the sun, the sky's average.
                ParticlePass::Light light;
                FogPass* fog = m_lighting->Fog();
                if (fog && m_lighting->FogLit())
                {
                    const shader::CameraConstants& grid = fog->GridCamera();
                    drawConstants.gridLit = 1u;
                    drawConstants.gridPosition = grid.position;
                    drawConstants.gridRight = grid.right;
                    drawConstants.gridUp = grid.up;
                    drawConstants.gridForward = grid.forward;
                    drawConstants.gridTanHalfFovY = grid.tanHalfFovY;
                    drawConstants.gridAspect = grid.aspect;
                    drawConstants.gridMaxDistance = fog->GridFog().maxDistance;
                    drawConstants.gridSlices = float(fog->GridSize().z);
                    light.arriving = fog->ArrivingLight();
                    light.arrivingDirection = fog->ArrivingDirection();
                    light.integrated = fog->Integrated();
                    if (m_settings.volumeCount > 0)
                    {
                        drawConstants.volumeCount = m_settings.volumeCount;
                        light.volumeBoxes = m_settings.volumeBoxes;
                        light.volumeShape = m_settings.volumeShape;
                    }
                    if (m_settings.particleSmoke)
                    {
                        drawConstants.smokeOn = 1u;
                        drawConstants.smokeOrigin = m_settings.particleSmokeOrigin;
                        drawConstants.smokeCells = m_settings.particleSmokeCells;
                        drawConstants.smokeCell = max(m_settings.particleSmokeCell, float3(1e-3f));
                        light.smokeVolume = fog->SmokeVolume();
                    }
                }
                if (shader::SunEnabled(m_settings.sun))
                {
                    drawConstants.sunDirection = m_settings.sun.direction;
                    drawConstants.sunIrradiance = m_settings.sun.irradiance;
                }
                light.skyAverage = m_settings.environmentAverage;
                light.gbufferPosition = m_lighting->GetGBufferPosition();   // (behind a mirror: hidden by it)
                light.skyRay = m_lighting->GetSkyRay();                     // (a mirror showing the sky: the same)
                m_particles->Draw(m_commandList, m_lighting->GetOutput(), m_lighting->GetViewZ(), light, drawConstants,
                    m_descriptorTable->GetDescriptorTable(), m_profiler.get());
            }
            if (findBadPixels)
                m_badValues->Check(m_commandList, m_mode != RenderMode::Reference ? m_lighting->GetOutput() : m_pathTrace->GetOutput(),
                    m_mode != RenderMode::Reference ? "Real-time image (before bloom)" : "Reference image (before bloom)");
            // The project's compute passes that work on the light (decision 0024): the real-time picture
            // only (the reference renderer's is its running average), not a debug view's values.
            if (m_mode != RenderMode::Reference && m_settings.debugView == uint32_t(DebugView::Final) && m_lighting->GetOutput())
            {
                ComputeFrame frame;
                frame.stage = ComputeStage::BeforePost;
                frame.position = m_lighting->GetGBufferPosition();
                frame.normal = m_lighting->GetGBufferNormal();
                frame.picture = m_lighting->GetOutput();
                frame.camera = camera.position;
                frame.screenWidth = frame.picture->getDesc().width;
                frame.screenHeight = frame.picture->getDesc().height;
                RunComputeStage(frame);
            }
            // Exposure, bloom, grading, lens effects and tone mapping, the same for both (PostPass).
            UpdatePostAssets();
            PostPass::Frame postFrame;
            postFrame.deltaTime = m_frameSeconds;
            // (A Final film's picture is grainy until its last frame: the exposure is measured then, once a picture.)
            const bool filmingFinal = FilmingFinal();
            const bool pictureDone = !filmingFinal || CountFinalSamples();
            if (filmingFinal)
                postFrame.deltaTime = pictureDone ? 1.f / float(FilmFrameRate()) : 0.f;
            postFrame.index = m_frameCounter;
            postFrame.resetExposure = pictureDone && std::exchange(m_resetPostExposure, false);
            // (Depth of field needs the real-time renderer's distances; a debug view shows its values unblurred.)
            if (m_mode != RenderMode::Reference && m_settings.debugView == uint32_t(DebugView::Final))
                postFrame.depth = m_lighting->GetViewZ();
            postFrame.verticalFovDegrees = m_settings.verticalFovDegrees;
            postFrame.time = m_surfaceTime;
            // (The sun's lens flare: the sun, and which way the camera faces.)
            postFrame.toSun = m_settings.sun.direction;
            postFrame.sunIrradiance = m_settings.sun.solidAngle > 0.f ? m_settings.sun.irradiance : float3(0.f);
            postFrame.sunDrawnCosRadius = m_settings.sun.drawnCosRadius;
            postFrame.cameraForward = camera.forward;
            postFrame.cameraUp = camera.up;
            if (m_isometric && !Playing())
                postFrame.depth = nullptr;   // (no depth of field or heat haze: they'd read the camera as far away)
            m_post->Render(m_commandList, m_mode != RenderMode::Reference ? m_lighting->GetOutput() : m_pathTrace->GetOutput(),
                width, height, m_postSettings, postFrame, m_profiler.get());
            // The project's compute passes on the finished picture (decision 0024), then its own
            // full-screen effect over that (neither over a debug view's values).
            if (m_settings.debugView == uint32_t(DebugView::Final) && pictureDone)
            {
                ComputeFrame frame;
                frame.stage = ComputeStage::AfterPost;
                if (m_mode != RenderMode::Reference)
                {
                    frame.position = m_lighting->GetGBufferPosition();
                    frame.normal = m_lighting->GetGBufferNormal();
                }
                frame.picture = m_post->GetOutput();
                frame.camera = camera.position;
                frame.screenWidth = width;
                frame.screenHeight = height;
                RunComputeStage(frame);
            }
            m_postShaderDrawn = false;
            if (m_postShader && m_settings.debugView == uint32_t(DebugView::Final) && !m_settings.testNoPostShader)
            {
                const PostShaderLook& look = ResolvePostShader();
                if (look.shader >= 0)
                    m_postShaderDrawn = m_postShader->Render(m_commandList, m_post->GetOutput(), width, height, uint32_t(look.shader),
                        look.block, float(m_surfaceTime), m_descriptorTable->GetDescriptorTable(), m_profiler.get());
            }
        }
        // An editor click: one ray through the same TLAS, read back a frame or two later.
        if (m_pickRequest && m_pick)
        {
            float3 origin, direction;
            CameraRay(camera.position, camera.forward, camera.up, m_settings.verticalFovDegrees, float(width) / float(height),
                *m_pickRequest, origin, direction);
            const PickPass::Scene traced{ m_gpuScene->GetTlas(), m_gpuScene->GetInstanceBuffer(), m_scene->GetGeometryBuffer(),
                m_scene->GetDescriptorTable() };
            shader::PickRay ray = Zeroed<shader::PickRay>();
            ray.origin = origin;
            ray.direction = direction;
            m_pick->Record(m_commandList, traced, { ray }, {});
            m_pickOrigin = origin;
            m_pickDirection = direction;
            m_pickGpuScene = m_gpuScene.get();
            m_pickContentVersion = m_gpuScene->ContentVersion();
            m_pickRequest.reset();
        }
        // Placing on surfaces: the brush's or the dragged prefab's rays, passing through what is
        // being placed.
        if (m_surfaceRequest && m_surfacePick && !m_surfacePick->Busy() && !m_surfaceRequest->points.empty())
        {
            // The ignore list as bits over the GPU instance list: worked out again only when what is
            // ignored or the list changed (a drag asks with the same list every frame; at 100,000
            // instances a fresh one cost a few ms).
            size_t key = std::hash<size_t>()(m_surfaceRequest->ignore.size());
            for (const flecs::entity_t id : m_surfaceRequest->ignore)
                key = key * 1099511628211ull ^ std::hash<flecs::entity_t>()(id);
            if (key != m_ignoreKey || m_gpuScene.get() != m_ignoreScene || m_gpuScene->ContentVersion() != m_ignoreContent)
            {
                m_ignoreKey = key;
                m_ignoreScene = m_gpuScene.get();
                m_ignoreContent = m_gpuScene->ContentVersion();
                m_ignoreBits.clear();
                if (!m_surfaceRequest->ignore.empty())
                {
                    const std::unordered_set<flecs::entity_t> skipped(m_surfaceRequest->ignore.begin(), m_surfaceRequest->ignore.end());
                    const std::vector<flecs::entity_t>& entities = m_gpuScene->Data().entities;
                    m_ignoreBits.assign((entities.size() + 31) / 32, 0u);
                    for (uint32_t i = 0; i < entities.size(); ++i)
                        if (skipped.count(entities[i]))
                            m_ignoreBits[i >> 5] |= 1u << (i & 31);
                }
            }
            const std::vector<uint32_t>& ignore = m_ignoreBits;
            std::vector<shader::PickRay> rays;
            m_surfaceOrigins.clear();
            m_surfaceDirections.clear();
            for (const float2& point : m_surfaceRequest->points)
            {
                if (rays.size() == PICK_MAX_RAYS)
                    break;
                shader::PickRay ray = Zeroed<shader::PickRay>();
                CameraRay(camera.position, camera.forward, camera.up, m_settings.verticalFovDegrees, float(width) / float(height), point,
                    ray.origin, ray.direction);
                rays.push_back(ray);
                m_surfaceOrigins.push_back(ray.origin);
                m_surfaceDirections.push_back(ray.direction);
            }
            const PickPass::Scene traced{ m_gpuScene->GetTlas(), m_gpuScene->GetInstanceBuffer(), m_scene->GetGeometryBuffer(),
                m_scene->GetDescriptorTable() };
            m_surfacePick->Record(m_commandList, traced, rays, ignore);
            m_surfaceId = m_surfaceRequest->id;
            m_surfaceGpuScene = m_gpuScene.get();
            m_surfaceContentVersion = m_gpuScene->ContentVersion();
            m_surfaceRequest.reset();
        }
        if (findBadPixels)
            m_badValues->EndFrame(m_commandList);
        m_profiler->EndGpuFrame(m_commandList);
        m_commandList->close();
        GetDevice()->executeCommandList(m_commandList);
        m_profiler->EndCpuFrame();
        if (m_lighting)
            m_lighting->Fog()->AfterSubmit();
        if (findBadPixels)
            m_badValues->AfterSubmit();
        for (NoiseMeter* meter : { m_noiseLight.get(), m_noiseIn.get(), m_noiseOut.get() })
            if (meter)
                meter->AfterSubmit();
        ReportFogSpike();
        ReportBadPixels();
        if (m_computePasses)
            m_computePasses->Submitted();
        if (m_pick)
            m_pick->Submitted();
        if (m_surfacePick)
            m_surfacePick->Submitted();
        ++m_frameCounter;
    }

    void Viewer::SetNoiseMeter(bool on)
    {
        if (!on)
            m_noiseMeterFailed = false;   // (its window closed and opened again tries again)
        if (on && !m_noiseIn && !m_noiseMeterFailed && m_shaderFactory)
        {
            m_noiseLight = std::make_unique<NoiseMeter>(GetDevice(), m_shaderFactory);
            m_noiseIn = std::make_unique<NoiseMeter>(GetDevice(), m_shaderFactory);
            m_noiseOut = std::make_unique<NoiseMeter>(GetDevice(), m_shaderFactory);
            if (!m_noiseLight->CreatePipelines() || !m_noiseIn->CreatePipelines() || !m_noiseOut->CreatePipelines())
            {
                log::warning("The noise meter's shaders didn't load (View > Debug > Noise Meter won't measure).");
                m_noiseLight.reset();
                m_noiseIn.reset();
                m_noiseOut.reset();
                m_noiseMeterFailed = true;
            }
        }
        if (on && !m_noiseMeterOn && m_noiseLight && m_noiseIn && m_noiseOut)
        {
            m_noiseLight->StartAgain();
            m_noiseIn->StartAgain();
            m_noiseOut->StartAgain();
        }
        m_noiseMeterOn = on;
    }

    uint64_t Viewer::DenoiserKey() const
    {
        // The denoiser's settings: a change of one starts the noise meter again.
        uint64_t key = 14695981039346656037ull;
        const auto mix = [&key](auto value) {
            uint8_t bytes[sizeof(value)];
            std::memcpy(bytes, &value, sizeof(value));
            for (const uint8_t b : bytes)
                key = (key ^ b) * 1099511628211ull;
        };
        const PathTraceSettings& s = m_settings;
        mix(uint32_t(m_mode) | uint32_t(m_denoiser) << 8);
        mix(s.debugView);
        mix(uint32_t(s.dlssRR) | uint32_t(s.rayDenoiser) << 1 | uint32_t(s.rayDenoiserTrust) << 2 | uint32_t(s.rayDenoiserEnlargePicture) << 3);
        mix(s.rayDenoiserTests);
        mix(s.rayDenoiserJitterCheck);
        mix(s.rayDenoiserEnlarger);
        for (const float value : { s.rayDenoiserHold, s.rayDenoiserUpscaleHistory, s.rayDenoiserSharpening, s.rayDenoiserAgeCap })
            mix(value);
        return key;
    }

    // The fog spikes view: once a second, the worst cell of the grid in the Console, so a firefly
    // can be traced to a place (inside a wall? at the light? next to the camera?).
    // View > Debug > Find Bad Pixels: a Console line when the findings change.
    void Viewer::ReportBadPixels()
    {
        if (!m_findBadPixels || !m_badValues || m_badValues->Latest().empty())
            return;
        // (Said again when which textures have them, or what kinds, change; else every five seconds.)
        std::string key;
        for (const BadValueFinding& f : m_badValues->Latest())
            if (f.count > 0)
                key += f.name + "/" + std::to_string(f.kinds) + ";";
        const auto now = std::chrono::steady_clock::now();
        if (key == m_badPixelsReported && (key.empty() || now - m_badPixelsReportedAt < std::chrono::seconds(5)))
            return;
        if (key.empty() && m_badPixelsReported.empty() && m_badPixelsReportedAt != std::chrono::steady_clock::time_point{})
            return;
        m_badPixelsReported = key;
        m_badPixelsReportedAt = now;
        std::string line = DescribeBadValues(m_badValues->Latest());
        if (line.empty())
        {
            // (With each one's brightest: a view merely far too bright says where its light comes from.)
            line = "Bad pixels: none (brightest:";
            for (const BadValueFinding& f : m_badValues->Latest())
            {
                char text[160];
                std::snprintf(text, sizeof(text), "%s %s %.4g", line.back() == ':' ? "" : ",", f.name.c_str(), f.most);
                line += text;
            }
            line += ").";
        }
        {
            // (What lit them: the sun as the passes had it.)
            const shader::SunConstants& sun = m_settings.sun;
            char text[200];
            std::snprintf(text, sizeof(text), " Sun: %s, towards (%.3f, %.3f, %.3f), light (%.3g, %.3g, %.3g);",
                shader::SunEnabled(sun) ? "on" : "off", sun.direction.x, sun.direction.y, sun.direction.z, sun.irradiance.x,
                sun.irradiance.y, sun.irradiance.z);
            line += text;
            std::snprintf(text, sizeof(text), " as its light has it: %s, towards (%.3f, %.3f, %.3f); the sky %s.",
                shader::SunEnabled(m_sunAsSet) ? "on" : "off", m_sunAsSet.direction.x, m_sunAsSet.direction.y, m_sunAsSet.direction.z,
                m_sky && m_sky->Lit() ? "lit" : "dark");
            line += text;
            // (What the cloud panorama's last march was given and made: sky/CloudPanorama.hlsl's u_Probe.)
            const std::vector<uint32_t>& probe = m_badValues->LatestProbe();
            if (probe.size() >= 17)
            {
                float f[17];
                std::memcpy(f, probe.data(), sizeof(f));
                char more[400];
                std::snprintf(more, sizeof(more),
                    " The panorama's march was given: sun (%.3g, %.3g, %.3g) at height %.3f; the sky straight up (%.3g, %.3g, %.3g) "
                    "from texture %d; at the horizon (%.3g, %.3g, %.3g); clouds %s. A texel came out (%.3g, %.3g, %.3g), %.2f clear; "
                    "the brightest %.4g.",
                    f[0], f[1], f[2], f[3], f[4], f[5], f[6], int(f[7]), f[8], f[9], f[10], f[11] > 0.5f ? "on" : "off", f[12], f[13],
                    f[14], f[15], f[16]);
                line += more;
            }
        }
        if (line.rfind("Bad pixels: none", 0) == 0)
            log::info("%s", line.c_str());
        else
            log::warning("%s", line.c_str());
    }

    void Viewer::ReportFogSpike()
    {
        if (!m_lighting || DebugView(m_settings.debugView) != DebugView::FogSpikes)
            return;
        const FogPass& fog = *m_lighting->Fog();
        const auto now = std::chrono::steady_clock::now();
        if (fog.SpikeSerial() == m_fogSpikeSerial || now - m_fogSpikeReported < std::chrono::seconds(1))
            return;
        m_fogSpikeSerial = fog.SpikeSerial();
        m_fogSpikeReported = now;
        const shader::FogSpike& s = fog.LatestSpike();
        if (s.excess <= 0.f)
        {
            log::info("Fog spikes: none over %gx the neighbours' average", double(FOG_SPIKE_RATIO));
            return;
        }
        const std::string ratio = s.ratio >= 1e6f ? std::string("alone (every neighbour dark)") : std::to_string(int(s.ratio + 0.5f)) + "x its neighbours' average";
        log::info("Fog spike: %s; light %.4g (neighbours' average %.4g, brightest %.4g); %d of 4 shadow rays through; cell (%u, %u, slice %u); "
                  "at (%.2f, %.2f, %.2f) m, %.2f m from the camera; fog %.4g per m",
            ratio.c_str(), s.luminance, s.othersMean, s.othersMax, int(s.through + 0.5f), s.cell.x, s.cell.y, s.cell.z, s.position.x,
            s.position.y, s.position.z, s.distance, s.sigmaT);
    }

    void Viewer::RenderOffscreenFrame()
    {
        // Finish any pending texture uploads before rendering.
        while (m_TextureCache->ProcessRenderingThreadCommands(*m_CommonPasses, 0.f)) { }
        m_offscreen = true;
        // (--test-still: time stands still too, so drifting clouds and moving materials match the
        // reference's, which never advances it.)
        // (And the capture's targets hold one moment: HoldMoment.)
        if (m_mode != RenderMode::Reference && !m_options.testStill && !m_holdingMoment)
            m_surfaceTime += 1.0 / 60.0;   // (the same moving materials every run)
        if (m_options.hasCamera && m_options.hasCameraTo && !m_holdingMoment)
        {
            // --camera-to: the camera along a line from --camera to there and back, each frame's place
            // the same every run; --move-at holds it at one frame's place (for that frame's reference).
            const uint32_t f = m_options.hasMoveAt ? m_options.moveAt : m_moveFrame++;
            const float n = float(m_options.moveFrames);
            const float p = std::fmod(float(f), 2.f * n);
            const float t = p <= n ? p / n : 2.f - p / n;
            const float3 eye0(m_options.cameraEye[0], m_options.cameraEye[1], m_options.cameraEye[2]);
            const float3 eye1(m_options.cameraToEye[0], m_options.cameraToEye[1], m_options.cameraToEye[2]);
            const float3 at0(m_options.cameraTarget[0], m_options.cameraTarget[1], m_options.cameraTarget[2]);
            const float3 at1(m_options.cameraToTarget[0], m_options.cameraToTarget[1], m_options.cameraToTarget[2]);
            m_camera.LookAt(eye0 + (eye1 - eye0) * t, at0 + (at1 - at0) * t);
        }
        RenderToTexture(m_options.width, m_options.height);
        // Without a window nothing paces the frames: the CPU would queue them far ahead of the GPU
        // (thousands of a reference's frames: the driver gave up, "Device Removed", 2026-11-05),
        // nothing finished would be let go (no present runs the garbage collection), and the measured
        // frame time would be the CPU's. So each frame is waited for, and what it used let go.
        GetDevice()->waitForIdle();
        GetDevice()->runGarbageCollection();
    }

    bool Viewer::SaveOutput(const std::string& path)
    {
        GetDevice()->waitForIdle();
        // .pfm: the linear light before exposure, bloom and tone mapping, as floats, so bright
        // pixels aren't clipped (for measuring against the reference).
        if (path.size() > 4 && path.compare(path.size() - 4, 4, ".pfm") == 0)
            return SaveLinearPfm(m_mode != RenderMode::Reference ? m_lighting->GetOutput() : m_pathTrace->GetOutput(), path);
        return engine::SaveTextureToFile(GetDevice(), m_CommonPasses.get(), GetOutput(),
            nvrhi::ResourceStates::UnorderedAccess, path.c_str(), false);
    }

    bool Viewer::SaveLinearPfm(nvrhi::ITexture* texture, const std::string& path)
    {
        if (!texture)
        {
            log::warning("Linear save: no image to save yet");
            return false;
        }
        const nvrhi::TextureDesc& source = texture->getDesc();
        const bool half = source.format == nvrhi::Format::RGBA16_FLOAT;
        if (!half && source.format != nvrhi::Format::RGBA32_FLOAT)
        {
            log::warning("Linear save: the image is %s, not 16- or 32-bit float", nvrhi::getFormatInfo(source.format).name);
            return false;
        }
        nvrhi::TextureDesc desc;
        desc.width = source.width;
        desc.height = source.height;
        desc.format = source.format;
        desc.debugName = "LinearCapture";
        desc.initialState = nvrhi::ResourceStates::CopyDest;
        desc.keepInitialState = true;
        nvrhi::StagingTextureHandle staging = GetDevice()->createStagingTexture(desc, nvrhi::CpuAccessMode::Read);
        if (!staging)
        {
            log::warning("Linear save: couldn't make a %ux%u texture to read it into", desc.width, desc.height);
            return false;
        }
        nvrhi::CommandListHandle commandList = GetDevice()->createCommandList();
        commandList->open();
        const nvrhi::TextureSlice region = nvrhi::TextureSlice().setWidth(desc.width).setHeight(desc.height);
        commandList->copyTexture(staging, region, texture, region);
        commandList->close();
        GetDevice()->executeCommandList(commandList);
        GetDevice()->waitForIdle();
        size_t pitch = 0;
        const auto* pixels = static_cast<const uint8_t*>(
            GetDevice()->mapStagingTexture(staging, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &pitch));
        if (!pixels)
        {
            log::warning("Linear save: couldn't read the image back");
            return false;
        }
        auto halfToFloat = [](uint16_t h)
        {
            const uint32_t sign = uint32_t(h & 0x8000u) << 16, exponent = (h >> 10) & 0x1fu, mantissa = h & 0x3ffu;
            uint32_t bits;
            if (exponent == 0)
            {
                if (mantissa == 0)
                    bits = sign;
                else
                {
                    // (Subnormal: normalised.)
                    int e = -1;
                    uint32_t m = mantissa;
                    do { ++e; m <<= 1; } while ((m & 0x400u) == 0);
                    bits = sign | uint32_t(127 - 15 - e) << 23 | (m & 0x3ffu) << 13;
                }
            }
            else if (exponent == 31)
                bits = sign | 0x7f800000u | mantissa << 13;
            else
                bits = sign | (exponent + 127 - 15) << 23 | mantissa << 13;
            float f;
            std::memcpy(&f, &bits, sizeof(f));
            return f;
        };
        // PFM: a text header, then RGB floats, little-endian (the -1), the bottom row first.
        std::vector<float> rgb(size_t(desc.width) * desc.height * 3);
        for (uint32_t y = 0; y < desc.height; ++y)
        {
            const uint8_t* row = pixels + size_t(y) * pitch;
            float* out = rgb.data() + size_t(desc.height - 1 - y) * desc.width * 3;
            for (uint32_t x = 0; x < desc.width; ++x)
                for (uint32_t c = 0; c < 3; ++c)
                {
                    float v;
                    if (half)
                    {
                        uint16_t h;
                        std::memcpy(&h, row + (size_t(x) * 4 + c) * 2, 2);
                        v = halfToFloat(h);
                    }
                    else
                        std::memcpy(&v, row + (size_t(x) * 4 + c) * 4, 4);
                    out[size_t(x) * 3 + c] = v;
                }
        }
        GetDevice()->unmapStagingTexture(staging);
        FILE* file = std::fopen(path.c_str(), "wb");
        if (!file)
        {
            log::warning("Linear save: couldn't open %s to write (does the folder exist?)", path.c_str());
            return false;
        }
        std::fprintf(file, "PF\n%u %u\n-1.0\n", desc.width, desc.height);
        const bool ok = std::fwrite(rgb.data(), sizeof(float), rgb.size(), file) == rgb.size();
        return std::fclose(file) == 0 && ok;
    }

    bool Viewer::CaptureSceneView(int maxWidth, std::vector<unsigned char>& jpeg, int& width, int& height, std::string& error)
    {
        if (!m_viewportTexture || m_viewportSize.x == 0 || m_viewportSize.y == 0)
        {
            error = "the Scene view isn't showing anything yet";
            return false;
        }
        // Copied to a texture the CPU can read, then read: the image the Scene panel shows (the
        // selection outline included), sRGB-encoded as it's shown.
        nvrhi::TextureDesc desc;
        desc.width = m_viewportSize.x;
        desc.height = m_viewportSize.y;
        desc.format = m_viewportTexture->getDesc().format;
        desc.debugName = "SceneCapture";
        desc.initialState = nvrhi::ResourceStates::CopyDest;
        desc.keepInitialState = true;
        nvrhi::StagingTextureHandle staging = GetDevice()->createStagingTexture(desc, nvrhi::CpuAccessMode::Read);
        if (!staging)
        {
            error = "couldn't make a texture to read it into";
            return false;
        }
        nvrhi::CommandListHandle commandList = GetDevice()->createCommandList();
        commandList->open();
        const nvrhi::TextureSlice region = nvrhi::TextureSlice().setWidth(m_viewportSize.x).setHeight(m_viewportSize.y);
        commandList->copyTexture(staging, region, m_viewportTexture, region);
        commandList->close();
        GetDevice()->executeCommandList(commandList);
        GetDevice()->waitForIdle();
        size_t pitch = 0;
        const void* pixels = GetDevice()->mapStagingTexture(staging, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &pitch);
        if (!pixels)
        {
            error = "couldn't read the picture back";
            return false;
        }
        const bool ok = EncodeJpeg(static_cast<const uint8_t*>(pixels), int(m_viewportSize.x), int(m_viewportSize.y), pitch, maxWidth, 85,
            jpeg, width, height);
        GetDevice()->unmapStagingTexture(staging);
        if (!ok)
            error = "couldn't encode it";
        return ok;
    }

    bool Viewer::ReadPicture(const std::function<bool(const uint8_t*, uint32_t, uint32_t, size_t)>& use, std::string& error)
    {
        // The renderer's own output (sRGB-encoded, before the editor's outline is drawn over a copy),
        // the Scene panel's size of it; the whole window's when there's no panel (a game). Below 100%
        // Resolution Scale: in the editor, as stretched to the panel; in a game, at the size made.
        nvrhi::ITexture* output = m_viewportSize.x > 0 && m_stretched ? m_stretched.Get() : GetOutput();
        const uint32_t width = m_viewportSize.x > 0 ? m_viewportSize.x : (output ? output->getDesc().width : 0);
        const uint32_t height = m_viewportSize.y > 0 ? m_viewportSize.y : (output ? output->getDesc().height : 0);
        if (!output || width == 0 || height == 0 || output->getDesc().width < width || output->getDesc().height < height)
        {
            error = "nothing has been drawn yet";
            return false;
        }
        nvrhi::TextureDesc desc;
        desc.width = width;
        desc.height = height;
        desc.format = output->getDesc().format;
        desc.debugName = "Screenshot";
        desc.initialState = nvrhi::ResourceStates::CopyDest;
        desc.keepInitialState = true;
        nvrhi::StagingTextureHandle staging = GetDevice()->createStagingTexture(desc, nvrhi::CpuAccessMode::Read);
        if (!staging)
        {
            error = "couldn't make a texture to read it into";
            return false;
        }
        nvrhi::CommandListHandle commandList = GetDevice()->createCommandList();
        commandList->open();
        const nvrhi::TextureSlice region = nvrhi::TextureSlice().setWidth(width).setHeight(height);
        commandList->copyTexture(staging, region, output, region);
        commandList->close();
        GetDevice()->executeCommandList(commandList);
        GetDevice()->waitForIdle();
        size_t pitch = 0;
        const void* pixels = GetDevice()->mapStagingTexture(staging, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &pitch);
        if (!pixels)
        {
            error = "couldn't read the picture back";
            return false;
        }
        const bool ok = use(static_cast<const uint8_t*>(pixels), width, height, pitch);
        GetDevice()->unmapStagingTexture(staging);
        return ok;
    }

    bool Viewer::SaveScreenshot(const std::filesystem::path& file, std::string& error)
    {
        return ReadPicture([&](const uint8_t* pixels, uint32_t width, uint32_t height, size_t pitch) {
            return WriteScreenshot(file, pixels, int(width), int(height), pitch, error);
        }, error);
    }

    bool Viewer::StartPhoto()
    {
        if (m_photo)
            return false;
        PhotoState photo;
        photo.before = CurrentGraphics();
        ApplyGraphics(PhotoGraphics(photo.before));
        m_photo = photo;
        log::info("Taking a photo: the light settles for a moment at the highest quality, then the settings go back.");
        return true;
    }

    float Viewer::PhotoProgress() const
    {
        if (!m_photo)
            return 0.f;
        return std::min({ float(m_photo->frames) / float(kPhotoSettleFrames), m_photo->seconds / kPhotoSettleSeconds, 1.f });
    }

    void Viewer::UpdatePhoto(float elapsedSeconds)
    {
        // (Not counted while textures are read again: Texture Quality raised to Full.)
        if (!m_preloading && !Loading())
        {
            ++m_photo->frames;
            m_photo->seconds += elapsedSeconds;
        }
        if (m_photo->frames < kPhotoSettleFrames || m_photo->seconds < kPhotoSettleSeconds)
            return;
        // Where: the Pictures folder's RayEngine folder; a built game's, its own name.
        PhotoResult result;
        const std::string name = m_project ? (m_options.player ? m_project->GameName() : m_project->Name()) : std::string("RayEngine");
        const std::filesystem::path folder = m_options.player && m_project ? ScreenshotFolder(m_project->GameName()) : ScreenshotFolder();
        if (folder.empty())
            result.error = "no Pictures folder was found";
        else
        {
            const std::time_t now = std::time(nullptr);
            std::tm local{};
#ifdef _WIN32
            localtime_s(&local, &now);
#else
            localtime_r(&now, &local);
#endif
            result.file = ScreenshotFile(folder, name + " Photo", local);
            if (!SaveScreenshot(result.file, result.error))
                result.file.clear();
        }
        if (result.error.empty())
            log::info("Photo saved: %s", ToUtf8(result.file).c_str());
        else
            log::warning("Photo not saved: %s.", result.error.c_str());
        const GameGraphics before = m_photo->before;
        m_photo.reset();
        ApplyGraphics(before);
        m_photoResult = result;
    }

    void Viewer::DrawUnfocusedFor(double seconds)
    {
        m_drawUnfocusedUntil = std::max(m_drawUnfocusedUntil, glfwGetTime() + seconds);
    }

    bool Viewer::DrawsUnfocused() const
    {
        return glfwGetTime() < m_drawUnfocusedUntil;
    }

    void Viewer::RenderScene(nvrhi::IFramebuffer* framebuffer)
    {
        ++m_framesDrawn;
        PlaceRecordingCamera();   // (after the game's own camera, while playing)
        const auto& info = framebuffer->getFramebufferInfo();
        if (m_viewportSize.x == 0 || m_viewportSize.y == 0)
        {
            // No editor panel (yet): fill the window (or, between scenes, the frame kept: Settling). An
            // Aspect Ratio: only its picture drawn (fewer pixels), its field of view cropped to match,
            // the rest black.
            const PictureRect picture = PictureOnScreen(info.width, info.height, m_postSettings.aspectRatio, m_settings.verticalFovDegrees);
            const float screenFov = m_settings.verticalFovDegrees;
            m_settings.verticalFovDegrees = picture.fovDegrees;
            // (Resolution Scale: made smaller, stretched into the picture's place by the copy below.)
            const uint2 made = ResolutionScaledSize(m_resolutionScale, picture.width, picture.height);
            RenderToTexture(made.x, made.y);
            m_settings.verticalFovDegrees = screenFov;
            const bool holding = m_settling;
            UpdateSettling();
            m_commandList->open();
            const bool bars = picture.width != info.width || picture.height != info.height;
            if (bars || (holding && !m_heldFrame))
                nvrhi::utils::ClearColorAttachment(m_commandList, framebuffer, 0, nvrhi::Color(0.f));
            nvrhi::ITexture* shown = holding ? m_heldFrame.Get() : GetOutput();
            if (shown)
            {
                engine::BlitParameters blit;
                blit.targetFramebuffer = framebuffer;
                blit.targetViewport = nvrhi::Viewport(float(picture.x), float(picture.x + picture.width), float(picture.y),
                    float(picture.y + picture.height), 0.f, 1.f);
                blit.sourceTexture = shown;
                m_CommonPasses->BlitTexture(m_commandList, blit, &m_bindingCache);
                // The game's UI over its picture (not over a frame held between scenes: the new scene's
                // UI waits for it).
                if (!holding && ShowsUi())
                {
                    m_uiArea = picture;
                    m_uiAreaScreen = float2(float(info.width), float(info.height));
                    PrepareUi(picture.width, picture.height, picture.fovDegrees);
                    DrawUi(nullptr, framebuffer, nvrhi::Viewport(float(picture.x), float(picture.x + picture.width), float(picture.y),
                        float(picture.y + picture.height), 0.f, 1.f));
                }
            }
            m_commandList->close();
            GetDevice()->executeCommandList(m_commandList);
            return;
        }

        // The editor's Scene panel: render at its size, copy into the texture it shows (between scenes,
        // it keeps showing the last frame: Settling).
        const uint2 made = ResolutionScaledSize(m_resolutionScale, m_viewportSize.x, m_viewportSize.y);
        RenderToTexture(made.x, made.y);
        const bool holding = m_settling && m_viewportTexture;
        UpdateSettling();
        if (holding && m_viewportTexture->getDesc().width >= m_viewportSize.x && m_viewportTexture->getDesc().height >= m_viewportSize.y)
        {
            m_commandList->open();
            nvrhi::utils::ClearColorAttachment(m_commandList, framebuffer, 0, nvrhi::Color(0.f));
            m_commandList->close();
            GetDevice()->executeCommandList(m_commandList);
            return;
        }
        if (std::exchange(m_viewportShrink, false))
            m_viewportTexture = nullptr;
        if (!m_viewportTexture || m_viewportTexture->getDesc().width < m_viewportSize.x
            || m_viewportTexture->getDesc().height < m_viewportSize.y)
        {
            // Grow with some room, so dragging a panel edge outward doesn't reallocate every frame.
            const uint32_t oldWidth = m_viewportTexture ? m_viewportTexture->getDesc().width : 0;
            const uint32_t oldHeight = m_viewportTexture ? m_viewportTexture->getDesc().height : 0;
            nvrhi::TextureDesc desc;
            desc.width = std::max(oldWidth, m_viewportSize.x + m_viewportSize.x / 4);
            desc.height = std::max(oldHeight, m_viewportSize.y + m_viewportSize.y / 4);
            desc.format = nvrhi::Format::RGBA8_UNORM;   // as the renderers' output: sRGB-encoded values
            desc.isUAV = true;                          // the selection outline draws into it
            desc.isRenderTarget = true;                 // and the game's UI over it
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "SceneViewport";
            m_viewportTexture = GetDevice()->createTexture(desc);
        }
        // (No memory for the panel's copy, or for the picture itself: nothing to show. Tried again next frame.)
        if (!m_viewportTexture || !GetOutput())
            return;
        m_commandList->open();
        nvrhi::ITexture* picture = StretchedPicture(made);
        const nvrhi::TextureSlice region = nvrhi::TextureSlice().setWidth(m_viewportSize.x).setHeight(m_viewportSize.y);
        m_commandList->copyTexture(m_viewportTexture, region, picture, region);
        if (m_outline && m_outlineEnabled)
        {
            // The mask maps the selection to GPU instance slots, which change when the scene does.
            if (m_outlineMaskVersion != m_outlinedVersion || m_outlineMaskScene != m_gpuScene.get()
                || m_outlineMaskContent != m_gpuScene->ContentVersion() || m_colliderOutlineDirty)
            {
                const std::unordered_set<flecs::entity_t> selected(m_outlined.begin(), m_outlined.end());
                const std::unordered_set<flecs::entity_t> colliders(m_colliderOutlined.begin(), m_colliderOutlined.end());
                const std::vector<flecs::entity_t>& entities = m_gpuScene->Data().entities;
                std::vector<uint32_t> indices, colliderIndices;
                for (uint32_t i = 0; i < entities.size() && !(selected.empty() && colliders.empty()); ++i)
                {
                    if (selected.count(entities[i]))
                        indices.push_back(i);
                    if (colliders.count(entities[i]))
                        colliderIndices.push_back(i);
                }
                m_outline->SetSelection(indices, uint32_t(entities.size()));
                m_outline->SetColliders(colliderIndices);
                uint32_t geometryCount = 0;
                const std::vector<uint32_t> glass = m_meshes.SeeThroughGeometries(geometryCount);
                m_outline->SetSeeThrough(glass, geometryCount);
                m_colliderOutlineDirty = false;
                m_outlineMaskVersion = m_outlinedVersion;
                m_outlineMaskScene = m_gpuScene.get();
                m_outlineMaskContent = m_gpuScene->ContentVersion();
            }
            // Only while something is selected: one ray per pixel, about as costly as the
            // renderer's primary rays (it shows in the Stats panel).
            GpuScope timing(m_outlined.empty() && m_colliderOutlined.empty() ? nullptr : m_profiler.get(), m_commandList, "Selection outline");
            m_outline->Render(m_commandList, m_gpuScene->GetTlas(), GetCameraState(), m_settings.verticalFovDegrees,
                picture, m_viewportTexture, m_viewportSize.x, m_viewportSize.y, m_outlineThickness);
        }
        if (ShowsUi())
        {
            // Where a game would draw it: between the Aspect Ratio's bars; in the UI view, the screen shape chosen.
            if (m_uiViewAspect > 0.f && !Playing())
            {
                m_uiArea = PictureOnScreen(m_viewportSize.x, m_viewportSize.y, m_uiViewAspect, m_settings.verticalFovDegrees);
                // (Inset a little, so the frame drawn round it shows on every side.)
                const uint32_t inset = std::min(m_viewportSize.x, m_viewportSize.y) / 40;
                const float scale = 1.f - 2.f * float(inset) / float(std::min(m_uiArea.width, m_uiArea.height) + 1);
                const uint32_t h = std::max(1u, uint32_t(float(m_uiArea.height) * scale));
                // (Exactly the shape's width for that height: rounding each side alone made 16:9 1919 points wide.)
                const uint32_t w = std::max(1u, uint32_t(std::lround(float(h) * m_uiViewAspect)));
                m_uiArea.x += (m_uiArea.width - w) / 2;
                m_uiArea.y += (m_uiArea.height - h) / 2;
                m_uiArea.width = w;
                m_uiArea.height = h;
                m_uiArea.fovDegrees = 0.f;   // (the UI view: no camera, so UI that follows the world stays put to be edited)
            }
            else
                m_uiArea = PictureOnScreen(m_viewportSize.x, m_viewportSize.y, m_postSettings.aspectRatio, m_settings.verticalFovDegrees);
            m_uiAreaScreen = float2(float(m_viewportSize.x), float(m_viewportSize.y));
            PrepareUi(m_uiArea.width, m_uiArea.height, m_uiArea.fovDegrees);
            DrawUi(m_viewportTexture, nullptr, nvrhi::Viewport(float(m_uiArea.x), float(m_uiArea.x + m_uiArea.width), float(m_uiArea.y),
                float(m_uiArea.y + m_uiArea.height), 0.f, 1.f));
        }
        else
            m_uiList = {};
        nvrhi::utils::ClearColorAttachment(m_commandList, framebuffer, 0, nvrhi::Color(0.f));
        m_commandList->close();
        GetDevice()->executeCommandList(m_commandList);
    }

    nvrhi::ITexture* Viewer::StretchedPicture(const uint2& made)
    {
        nvrhi::ITexture* output = GetOutput();
        if (!output || (made.x == m_viewportSize.x && made.y == m_viewportSize.y))
        {
            m_stretched = nullptr;   // (100%: the output itself, nothing kept)
            m_stretchedFramebuffer = nullptr;
            return output;
        }
        // At the Scene view's size, grown with some room as the panel's copy is.
        if (!m_stretched || m_stretched->getDesc().width < m_viewportSize.x || m_stretched->getDesc().height < m_viewportSize.y)
        {
            nvrhi::TextureDesc desc;
            desc.width = std::max(m_stretched ? m_stretched->getDesc().width : 0u, m_viewportSize.x + m_viewportSize.x / 4);
            desc.height = std::max(m_stretched ? m_stretched->getDesc().height : 0u, m_viewportSize.y + m_viewportSize.y / 4);
            desc.format = output->getDesc().format;
            desc.isRenderTarget = true;
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "ResolutionScaled";
            m_stretched = GetDevice()->createTexture(desc);
            m_stretchedFramebuffer = GetDevice()->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(m_stretched));
        }
        // The output's used part (it may be bigger than this frame's picture: it grows with room too).
        const nvrhi::TextureDesc& from = output->getDesc();
        engine::BlitParameters blit;
        blit.targetFramebuffer = m_stretchedFramebuffer;
        blit.targetViewport = nvrhi::Viewport(0.f, float(m_viewportSize.x), 0.f, float(m_viewportSize.y), 0.f, 1.f);
        blit.sourceTexture = output;
        blit.sourceBox = box2(float2(0.f), float2(float(made.x) / float(from.width), float(made.y) / float(from.height)));
        GpuScope timing(m_profiler.get(), m_commandList, "Resolution Scale (stretch)");
        m_CommonPasses->BlitTexture(m_commandList, blit, &m_bindingCache);
        return m_stretched;
    }

    void Viewer::RenderSplashScreen(nvrhi::IFramebuffer* framebuffer)
    {
        m_loadingShown = true;   // (the editor draws the loading screen over this frame)
        m_commandList->open();
        nvrhi::utils::ClearColorAttachment(m_commandList, framebuffer, 0, nvrhi::Color(0.f));
        m_commandList->close();
        GetDevice()->executeCommandList(m_commandList);
    }

    void Viewer::FinishLoadStep(bool ok)
    {
        m_loadingShownText = m_loadingText;
        m_loadStepStart = std::chrono::steady_clock::now();
        m_justLoaded = ok && !Loading();
        if (!ok)
        {
            m_loadFailed = true;
            log::error("Couldn't open the project (see the messages above).");
            glfwSetWindowShouldClose(GetDeviceManager()->GetWindow(), GLFW_TRUE);
        }
    }

    double Viewer::LoadingStepSeconds() const
    {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - m_loadStepStart).count();
    }

    SoundDataRef Viewer::GameSoundBytes(const Guid& sound, std::string& error)
    {
        // Always Load (the default): read into memory once (when a scene that plays it loads, or first
        // played) and kept (until the project's files change), so plays start at once. Stream (its
        // import setting, S4a): read a little ahead while it plays, never held.
        if (m_soundCacheVersion != m_assetsVersion)
        {
            m_soundCache.clear();
            m_soundCacheVersion = m_assetsVersion;
        }
        SoundDataRef& bytes = m_soundCache[sound];
        if (!bytes)
        {
            const AssetRecord* record = m_assets ? m_assets->Find(sound) : nullptr;
            std::shared_ptr<SoundData> made;
            // In the editor, the sound as prepared (S4c: its import settings worked out, in the cache), once
            // it's made; the source until then. A built game's pack holds it as prepared under the
            // sound's own name.
            const std::filesystem::path prepared = record ? PreparedSound(*record, true) : std::filesystem::path();
            if (record && record->type == AssetType::Sound && record->soundImport.stream)
            {
                made = std::make_shared<SoundData>();
                // (Found by the stream locator: the project's file, the prepared one, or the pack's.)
                made->stream = prepared.empty() ? record->path : ToUtf8(prepared);
            }
            else if (!prepared.empty())
            {
                std::ifstream in(prepared, std::ios::binary);
                made = std::make_shared<SoundData>();
                made->bytes.assign(std::istreambuf_iterator<char>(in), {});
                if (made->bytes.empty())
                    made.reset();
            }
            if (!made)
                if (const std::shared_ptr<const std::vector<uint8_t>> read = ReadSoundAsset(sound, error))
                {
                    made = std::make_shared<SoundData>();
                    made->bytes = *read;
                }
            // Its import settings (S4b): loop points; Normalize's measured loudness (not measured yet:
            // as recorded, until it is: then this is read again).
            if (made && record)
            {
                made->loopStart = record->soundImport.loopStart;
                made->loopEnd = record->soundImport.loopEnd;
                LoudnessMeasure measure;
                if (record->soundImport.normalize && SoundLoudness(*record, measure, true))
                    made->loudness = measure.lufs;
            }
            bytes = made;
        }
        if (!bytes)
        {
            m_soundCache.erase(sound);
            error = "no sound " + sound.ToString().substr(0, 8) + ": " + error;
        }
        return bytes;
    }

    bool Viewer::SoundLoudness(const AssetRecord& record, LoudnessMeasure& measure, bool request)
    {
        if (!m_project || record.type != AssetType::Sound)
            return false;
        // (Of the sound as prepared: Force Mono and the rest change it.)
        const uint64_t hash = PreparedSoundHash(record.contentHash, record.soundImport);
        const std::filesystem::path file = m_project->CacheFolder() / "Sounds" / LoudnessFileName(record.guid.ToString(), hash);
        std::string text;
        if (ContentFiles::ReadText(file, text) && ParseLoudness(text, measure))
            return true;
        if (request && !m_options.player && !m_options.headless && record.file.empty() && !ContentFiles::InPack(file))
            m_loudnessQueue.Request(m_project->AssetsFolder() / FromUtf8(record.path), PrepareOf(record.soundImport),
                PreparedSoundPath(m_project->CacheFolder(), record.guid.ToString(), hash), file, record.guid.ToString());
        return false;
    }

    std::filesystem::path Viewer::PreparedSound(const AssetRecord& record, bool request)
    {
        // The editor's only: a built game has no cache folder (its pack holds the sound as prepared).
        if (!m_project || record.type != AssetType::Sound || m_options.player || !record.file.empty())
            return {};
        const uint64_t hash = PreparedSoundHash(record.contentHash, record.soundImport);
        const std::filesystem::path prepared = PreparedSoundPath(m_project->CacheFolder(), record.guid.ToString(), hash);
        std::error_code ec;
        if (std::filesystem::exists(prepared, ec))
            return prepared;
        if (request && !m_options.headless)
            m_loudnessQueue.Request(m_project->AssetsFolder() / FromUtf8(record.path), PrepareOf(record.soundImport), prepared, {},
                record.guid.ToString());
        return {};
    }

    void Viewer::LoadSceneSounds()
    {
        // The scene's Sound Sources' sounds read now, as it starts, not at their first play (a hitch then).
        // Streamed ones open as they play; sounds only code plays load at their first play.
        m_world.World().each([&](flecs::entity, const SoundSource& source) {
            std::string error;
            if (!source.sound.IsNull())
                GameSoundBytes(source.sound, error);
        });
    }

    bool Viewer::WriteSoundImport(const Guid& sound, const SoundImportSettings& settings)
    {
        const AssetRecord* record = m_project && m_assets ? m_assets->Find(sound) : nullptr;
        if (!record || record->type != AssetType::Sound || !record->file.empty())
        {
            log::error("Couldn't change the import settings: no sound of the project has GUID %s (deleted?)", sound.ToString().c_str());
            return false;
        }
        std::string error;
        bool changed = false;
        if (!WriteMetaSoundImport(MetaPathFor(m_project->AssetsFolder() / FromUtf8(record->path)), settings, changed, error))
        {
            log::error("Couldn't save the import settings of %s: %s", record->path.c_str(), error.c_str());
            return false;
        }
        m_ownWrites.insert(record->path);
        m_assets->SetSoundImport(sound, settings);
        m_soundCache.erase(sound);   // (held or streamed as it now says, from its next play)
        return true;
    }

    std::shared_ptr<const std::vector<uint8_t>> Viewer::ReadSoundAsset(const Guid& sound, std::string& error)
    {
        const AssetRecord* record = m_assets ? m_assets->Find(sound) : nullptr;
        if (!record || record->type != AssetType::Sound)
        {
            error = "it isn't a sound in this project";
            return nullptr;
        }
        const std::shared_ptr<vfs::IBlob> blob = m_rootFs ? m_rootFs->readFile(std::filesystem::path("/project") / FromUtf8(record->path)) : nullptr;
        if (!blob || !blob->data() || blob->size() == 0)
        {
            error = "its file can't be read (" + record->path + ")";
            return nullptr;
        }
        const uint8_t* bytes = static_cast<const uint8_t*>(blob->data());
        return std::make_shared<const std::vector<uint8_t>>(bytes, bytes + blob->size());
    }

    void Viewer::PreloadTextures(const std::vector<std::pair<std::string, TextureUse>>& textures)
    {
        if (!m_TextureCache)
            return;
        if (!m_preloadPool)
            m_preloadPool = std::make_unique<engine::ThreadPool>(std::max(1u, std::thread::hardware_concurrency() / 2));
        // (Read as the scene upload will ask: the same file and colour space, so it finds them loaded.)
        const uint32_t before = m_TextureCache->GetNumberOfRequestedTextures();
        if (!m_preloading)
            m_preloadBase = m_TextureCache->GetNumberOfLoadedTextures();
        for (const auto& [path, use] : textures)
            m_TextureCache->LoadTextureFromFileAsync(TextureFile(path, use),
                engine::TextureLoadOptions{ engine::SRGBModeFromBool(use == TextureUse::Color) }, *m_preloadPool);
        m_preloadQueued += m_TextureCache->GetNumberOfRequestedTextures() - before;
        m_preloading = m_preloadQueued > 0;
    }

    void Viewer::PreloadMeshes(const std::vector<Guid>& meshes)
    {
        if (!m_project || !m_assets)
            return;
        // What the scene's loader will ask the cache for (ProjectContent's mesh loading), read here on the
        // main thread; the import on workers, several at once.
        struct Job { std::filesystem::path source, cache; MeshCacheKey key; };
        auto jobs = std::make_shared<std::vector<Job>>();
        for (const Guid& guid : meshes)
            if (const AssetRecord* record = m_assets->Find(guid); record && record->type == AssetType::Mesh)
                jobs->push_back({ AssetFile(m_project->AssetsFolder(), *record), MeshCachePath(m_project->CacheFolder(), guid),
                    MeshCacheKey{ record->contentHash, record->state.size, kMeshImporterVersion } });
        if (jobs->empty())
            return;
        m_meshPreloadsQueued += jobs->size();
        auto next = std::make_shared<std::atomic<size_t>>(0);
        const unsigned threads = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 6u);
        for (unsigned t = 0; t < threads; ++t)
            m_meshPreloads.push_back(std::async(std::launch::async, [jobs, next, done = m_meshesPreloaded] {
                for (size_t i; (i = (*next)++) < jobs->size();)
                {
                    MeshData mesh;
                    std::string error;
                    std::vector<std::string> warnings;
                    bool cached = false;
                    LoadMeshAsset((*jobs)[i].source, (*jobs)[i].cache, (*jobs)[i].key, mesh, error, warnings, cached);
                    ++*done;   // (a failure is said again, and properly, when the scene loads it)
                }
            }));
    }

    std::pair<size_t, size_t> Viewer::PreloadProgress() const
    {
        // Textures read (one short of done until the last is made on the GPU), and meshes imported.
        size_t done = 0, all = 0;
        if (m_preloading)
        {
            const size_t read = std::min<size_t>(m_TextureCache->GetNumberOfLoadedTextures() - m_preloadBase, m_preloadQueued);
            done += read == m_preloadQueued ? read - 1 : read;
            all += m_preloadQueued;
        }
        if (m_meshPreloadsQueued > 0)
        {
            done += std::min<size_t>(*m_meshesPreloaded, m_meshPreloadsQueued);
            all += m_meshPreloadsQueued;
        }
        return { done, all };
    }

    void Viewer::Animate(float elapsedSeconds)
    {
        SaveNewVulkanPipelines();
        // A photo settling: saved once enough frames have been drawn (the last one before this), then the
        // settings put back.
        if (m_photo)
            UpdatePhoto(elapsedSeconds);
        // Filming: the scene's time goes on by the film's, not the clock's.
        if (m_recording && !Loading())
            elapsedSeconds = UpdateRecording();
        m_filmHeld = m_recording && elapsedSeconds <= 0.f;
        // Preloaded textures made on the GPU, a few milliseconds' worth a frame (each in its own command
        // list, its blits' samplers freed after it); done once all are read and none are left to make.
        // Mesh imports finished: their workers let go.
        if (m_meshPreloadsQueued > 0 && *m_meshesPreloaded >= m_meshPreloadsQueued)
        {
            for (std::future<void>& f : m_meshPreloads)
                f.wait();
            m_meshPreloads.clear();
            m_meshPreloadsQueued = 0;
            *m_meshesPreloaded = 0;
        }
        if (m_preloading)
        {
            const bool allRead = m_TextureCache->GetNumberOfLoadedTextures() - m_preloadBase >= m_preloadQueued;
            m_TextureCache->ProcessRenderingThreadCommands(*m_CommonPasses, 6.f);
            if (allRead)
            {
                // (The last ones read may have been queued after that: made now, so none is left half made.)
                while (m_TextureCache->ProcessRenderingThreadCommands(*m_CommonPasses, 0.f)) { }
                m_preloading = false;
                m_preloadQueued = 0;
            }
        }
        // (The first frame after loading: its time includes the last step's; not a jump in time.)
        if (m_justLoaded)
        {
            elapsedSeconds = std::min(elapsedSeconds, 1.f / 30.f);
            m_justLoaded = false;
            m_resetPostExposure = true;
        }
        m_frameSeconds = elapsedSeconds;
        if (SoundReady())
            m_sound.Update();   // (sounds that ended let go)
        // Still loading (the editor's loading screen): the next step, once the screen saying what it
        // is has been shown (a step blocks the frame it runs in).
        if (Loading())
        {
            if (m_loadFailed)
                return;   // (the window is closing)
            // The renderers' pipelines being made on another thread: the screen keeps drawing.
            if (m_loadTask.valid())
            {
                if (m_loadTask.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
                    FinishLoadStep(m_loadTask.get());
                return;
            }
            // A game's own shaders, after the last step: their pipelines made in the background, the
            // splash kept (Player: until Loading() ends).
            if (m_loadStep >= kLoadSteps)
            {
                if (!m_shaderLoading && m_pendingShaderLoad)
                {
                    ShaderBuildResult pending = std::move(*m_pendingShaderLoad);
                    m_pendingShaderLoad.reset();
                    StartShaderLoad(std::move(pending));
                    // (Said on the splash, with the time so far: 2026-11-04, it was blank.)
                    m_loadingText = "Preparing the game's shaders";
                    m_loadingShownText = m_loadingText;
                    m_loadStepStart = std::chrono::steady_clock::now();
                }
                else if (m_shaderLoading && m_shaderLoadDone)
                {
                    FinishShaderLoad();
                    m_loadingText.clear();
                    m_justLoaded = !Loading();
                }
                return;
            }
            if (m_loadingShown)
            {
                m_loadingShown = false;
                if (m_loadStep <= 1)
                    m_loadTask = std::async(std::launch::async, [this] { return ContinueLoading(); });
                else
                    FinishLoadStep(ContinueLoading());
            }
            return;
        }
        if (m_mode != RenderMode::Reference || m_recording)   // (the Reference's picture adds up: time stands still, but between a film's)
            m_surfaceTime += elapsedSeconds;

        // The project's code: the build's output and result; while playing, the game's frame.
        WatchCode(elapsedSeconds);
        PumpCodeBuild();
        PumpTextureCompression(elapsedSeconds);
        // Looking through a Camera while editing: where it is now (its Transform edited, or undone).
        if (!Playing() && m_cameraView != 0)
        {
            m_world.UpdateTransforms();
            FollowCameraView();
        }
        if (Playing() && !GameHeld())
        {
            {
                // The CPU row "Game code": the project's systems and what they changed written back
                // (engine components included), physics left out (its own row).
                m_playInput.pads = m_gamepads.Read(PollGamepads());
                // The UI's controls (U3a) before the game's code, so it reads this frame's clicks: the
                // pointer against last frame's layout, while the cursor is free.
                {
                    UiPointer pointer;
                    pointer.over = !m_gameRuntime->CursorLocked() && m_playInput.pointerU >= 0.f && m_playInput.pointerV >= 0.f;
                    pointer.x = m_playInput.pointerU * m_uiPixels.x;
                    pointer.y = m_playInput.pointerV * m_uiPixels.y;
                    pointer.held = pointer.over && m_playInput.buttonsHeld[0] != 0;
                    pointer.pressed = pointer.over && m_playInput.buttonsPressed[0] != 0;
                    pointer.moved = pointer.over && (m_playInput.mouseX != 0.f || m_playInput.mouseY != 0.f);
                    pointer.scroll = pointer.over ? m_playInput.scroll : 0.f;
                    // The keys and controllers (U3b), while the cursor is free (a game looking around
                    // with it locked keeps its arrow keys): the arrows and d-pad a step each press, the
                    // left stick a step each time it's pushed past most of the way; Enter or A presses.
                    UiNavigation navigation;
                    if (!m_gameRuntime->CursorLocked())
                    {
                        auto key = [&](ray::Key k) { return m_playInput.keysPressed[static_cast<size_t>(k)] != 0; };
                        auto pad = [&](ray::GamepadButton b) {
                            for (int p = 0; p < kGamepads; ++p)
                                if (m_playInput.pads.pressed[p][static_cast<size_t>(b)])
                                    return true;
                            return false;
                        };
                        navigation.x = (key(ray::Key::Right) || pad(ray::GamepadButton::Right) ? 1 : 0)
                            - (key(ray::Key::Left) || pad(ray::GamepadButton::Left) ? 1 : 0);
                        navigation.y = (key(ray::Key::Down) || pad(ray::GamepadButton::Down) ? 1 : 0)
                            - (key(ray::Key::Up) || pad(ray::GamepadButton::Up) ? 1 : 0);
                        navigation.press = key(ray::Key::Enter) || pad(ray::GamepadButton::A);
                        bool padA = false;
                        for (int p = 0; p < kGamepads; ++p)
                            padA = padA || m_playInput.pads.held[p][static_cast<size_t>(ray::GamepadButton::A)] != 0;
                        navigation.held = navigation.press || padA || m_playInput.keysHeld[static_cast<size_t>(ray::Key::Enter)] != 0;
                        // A Scroll View's (U5a): the right stick, Page Up and Down, Home and End.
                        navigation.page = key(ray::Key::End) ? 2 : key(ray::Key::Home) ? -2
                            : (key(ray::Key::PageDown) ? 1 : 0) - (key(ray::Key::PageUp) ? 1 : 0);
                        for (int p = 0; p < kGamepads; ++p)
                        {
                            if (std::abs(m_playInput.pads.axes[p][2]) > std::abs(navigation.scrollX))
                                navigation.scrollX = m_playInput.pads.axes[p][2];
                            if (std::abs(m_playInput.pads.axes[p][3]) > std::abs(navigation.scrollY))
                                navigation.scrollY = -m_playInput.pads.axes[p][3];   // (up the stick: towards the top)
                        }
                        int stickX = 0, stickY = 0;
                        for (int p = 0; p < kGamepads; ++p)
                        {
                            const float x = m_playInput.pads.axes[p][0], y = m_playInput.pads.axes[p][1];
                            if (std::abs(x) > 0.6f && std::abs(x) >= std::abs(y))
                                stickX = x > 0.f ? 1 : -1;
                            else if (std::abs(y) > 0.6f)
                                stickY = y > 0.f ? -1 : 1;   // (up the stick: up the screen)
                        }
                        if (stickX != m_uiStick[0] || stickY != m_uiStick[1])
                        {
                            if (navigation.x == 0 && navigation.y == 0)
                                navigation.x = stickX, navigation.y = stickY;
                            m_uiStick[0] = stickX, m_uiStick[1] = stickY;
                        }
                        // The way held now, for its repeat: the arrows and d-pad, else the stick.
                        auto down = [&](ray::Key k, ray::GamepadButton b) {
                            if (m_playInput.keysHeld[static_cast<size_t>(k)] != 0)
                                return true;
                            for (int p = 0; p < kGamepads; ++p)
                                if (m_playInput.pads.held[p][static_cast<size_t>(b)] != 0)
                                    return true;
                            return false;
                        };
                        navigation.heldX = (down(ray::Key::Right, ray::GamepadButton::Right) ? 1 : 0)
                            - (down(ray::Key::Left, ray::GamepadButton::Left) ? 1 : 0);
                        navigation.heldY = (down(ray::Key::Down, ray::GamepadButton::Down) ? 1 : 0)
                            - (down(ray::Key::Up, ray::GamepadButton::Up) ? 1 : 0);
                        if (navigation.heldX == 0 && navigation.heldY == 0)
                            navigation.heldX = stickX, navigation.heldY = stickY;
                    }
                    // What was typed, for a Text Field (U6b).
                    UiTyping typing;
                    if (!m_gameRuntime->CursorLocked())
                    {
                        for (int i = 0; i < m_playInput.typedCount; ++i)
                            typing.typed += char32_t(m_playInput.typed[i]);
                        const uint16_t keys = m_playInput.textKeys;
                        typing.left = keys & kTextKeyLeft, typing.right = keys & kTextKeyRight, typing.home = keys & kTextKeyHome;
                        typing.end = keys & kTextKeyEnd, typing.backspace = keys & kTextKeyBackspace, typing.erase = keys & kTextKeyDelete;
                        typing.enter = keys & kTextKeyEnter, typing.escape = keys & kTextKeyEscape, typing.selectAll = keys & kTextKeySelectAll;
                        typing.copy = keys & kTextKeyCopy, typing.cut = keys & kTextKeyCut, typing.paste = keys & kTextKeyPaste;
                        typing.shift = keys & kTextKeyShift, typing.word = keys & kTextKeyWord;
                        typing.pasted = m_playInput.pasted;
                    }
                    const bool wasTyping = m_uiInteraction.Editing() != 0;
                    m_uiInteraction.Update(m_world.World(), m_uiList, pointer, navigation, elapsedSeconds, typing);
                    // While a Text Field is typed into (and on the frame that ends it: the Enter or Esc
                    // was its), the keyboard is its alone: the game's code doesn't see the keys, so WASD
                    // typed into a name doesn't walk the player. The mouse and controllers still reach it.
                    if (wasTyping || m_uiInteraction.Editing() != 0)
                    {
                        std::fill(std::begin(m_playInput.keysHeld), std::end(m_playInput.keysHeld), uint8_t(0));
                        std::fill(std::begin(m_playInput.keysPressed), std::end(m_playInput.keysPressed), uint8_t(0));
                    }
                    m_gameRuntime->UpdateLists(m_uiList);   // (U5b: the rows in view, before the game's code fills them)
                    // (Bars above and below crop the camera's view: the picture's field of view is narrower.)
                    m_gameRuntime->SetPictureSize(m_uiPixels.x, m_uiPixels.y,
                        m_uiAreaScreen.y > 0.f ? float(m_uiArea.height) / m_uiAreaScreen.y : 1.f);
                }
                const Stopwatch tick;
                m_gameRuntime->SetNavigationFocus(DetailPosition());   // (navigation's tiles nearest the camera first)
                if (m_computePasses)
                    m_computePasses->Poll();   // (what the game's code reads back this frame)
                m_gameRuntime->Tick(elapsedSeconds, m_playInput);
                if (m_profiler)
                {
                    const double navigation = m_gameRuntime->LastNavigationMs();
                    const double total = std::max(0.0, tick.Milliseconds() - m_gameRuntime->Physics().LastStats().milliseconds - navigation);
                    m_profiler->AddCpuTime("Game code", total);
                    if (navigation > 0.0)
                        m_profiler->AddCpuTime("Navigation", navigation);   // (while its mesh builds; this thread's share)
                    // Under it, each system (those under a hundredth of a millisecond left out, so a
                    // game's dozens don't flood the list), and what's left: the runtime's own work.
                    double systems = 0.0;
                    const std::vector<double>& times = m_gameRuntime->LastTimes();
                    for (size_t s = 0; s < times.size(); ++s)
                    {
                        systems += times[s];
                        if (times[s] >= 0.01)
                            m_profiler->AddCpuTime(("  " + m_gameRuntime->SystemName(s)).c_str(), times[s]);
                    }
                    if (total - systems >= 0.01)
                        m_profiler->AddCpuTime("  (the engine's, between systems)", total - systems);
                }
            }
            FollowGameCamera();
            // The scene's sounds (sound S2): every Sound Source kept up with, heard from the camera (or a
            // Sound Listener).
            {
                const Stopwatch sounds;
                SoundEars ears;
                ears.position = m_camera.Position();
                ears.forward = m_camera.Forward();
                ears.up = m_camera.Up();
                ears.right = m_camera.Right();
                m_soundScene.Update(Sound(), m_world, ears, [this](const Guid& sound, std::string& error) { return GameSoundBytes(sound, error); });
                if (m_profiler)
                    m_profiler->AddCpuTime("Sound", sounds.Milliseconds());
            }
            m_stats.soundsPlaying = Sound().PlayingCount();
            m_stats.soundsStreaming = Sound().StreamingCount();
            m_stats.soundsHeld = 0;
            m_stats.soundBytesHeld = 0;
            for (const auto& [guid, data] : m_soundCache)
                if (data && data->stream.empty())
                {
                    ++m_stats.soundsHeld;
                    m_stats.soundBytesHeld += data->bytes.size();
                }
            if (m_volumesDirty && std::chrono::steady_clock::now() - m_volumesChangedAt > std::chrono::milliseconds(500))
                SaveVolumes();
            // ray::Scene::Load: the other scene, before the next frame (the game goes on there).
            if (const std::string next = m_gameRuntime->TakeSceneRequest(); !next.empty())
            {
                LoadPlayScene(next);
                LoadSceneSounds();
            }
            // ray::Game::Quit: a game closes; in the editor, as Stop.
            if (m_gameRuntime->TakeQuitRequest())
            {
                if (m_options.player)
                    glfwSetWindowShouldClose(GetDeviceManager()->GetWindow(), GLFW_TRUE);
                else
                    EndPlay();
            }
        }

        // Animation A2: after the game's code (which, from A3, tells Animators what to play).
        if (m_sceneLoaded)
            // (Characters at the game's time scale while playing: 0 under a pause menu, ray::Time::SetScale.)
            UpdateAnimation(Playing() && GameHeld() ? 0.f : elapsedSeconds * (Playing() && m_gameRuntime ? m_gameRuntime->TimeScale() : 1.f));

        // The panel's slower numbers (memory, tables) twice a second; timings update every frame.
        m_statsTimer += elapsedSeconds;
        if (m_statsTimer >= 0.5f)
        {
            m_statsTimer = 0.f;
            UpdateStats();
        }

        // Twice a second is quick enough to feel live after a re-export; listed on another thread.
        if (m_assets)
            WatchAssets(elapsedSeconds);
        // A project's shaders compiled: their pipelines made in the background, then the passes swapped.
        // Saved again meanwhile: compile again (once the loading is done: it reads the compile's folder).
        if (m_shaderLoading && m_shaderLoadDone)
            FinishShaderLoad();
        if (!m_shaderLoading && m_pendingShaderLoad)
        {
            ShaderBuildResult pending = std::move(*m_pendingShaderLoad);
            m_pendingShaderLoad.reset();
            StartShaderLoad(std::move(pending));
        }
        if (!m_shaderLoading)
            if (std::optional<ShaderBuildResult> result = m_shaderBuild.Take())
            {
                if (result->ok)
                    StartShaderLoad(std::move(*result));
                else
                    ApplyShaderBuild(*result);
            }
        if (m_shadersDirty && !m_shaderBuild.Running() && !m_shaderLoading)
        {
            m_shadersDirty = false;
            StartShaderBuild();
        }

        // A Water changed (its settings, or a Plane moved, turned or scaled): its tiles made again
        // once the change has held for a moment, so a drag rebuilds once, when it ends (water W3).
        if (m_sceneLoaded && m_refresh == Refresh::None)
        {
            const uint64_t water = MadeContentSignature();   // (the water's and the terrain's)
            if (water != m_pendingWaterSignature)
            {
                m_pendingWaterSignature = water;
                m_waterSettle = 0.f;
            }
            else if (water != m_appliedWaterSignature && (m_waterSettle += elapsedSeconds) > 0.25f)
                m_refresh = Refresh::RenderMeshes;
            if (m_micromapClipPending && (m_micromapClipSettle += elapsedSeconds) > 0.5f)
            {
                m_micromapClipPending = false;
                m_quietUpdate = true;
                m_refresh = Refresh::RenderMeshes;   // (the micromaps baked again with the new Alpha Clip)
            }
        }
        SyncMadeOwners();
        UpdateWaterLooks();
        UpdateTerrainLooks();
        // An override changed what an instance looks like (the Inspector, or undo): its render
        // mesh must be worked out again.
        if (m_sceneLoaded && m_document && m_document->LookVersion() != m_appliedLookVersion)
            m_refresh = std::max(m_refresh, Refresh::RenderMeshes);
        // The same for prefab edit mode's stage (an edit baked into the prefab, a part's material).
        if (m_stageDocument && m_stageDocument->LookVersion() != m_appliedStageLookVersion)
            m_refresh = std::max(m_refresh, Refresh::RenderMeshes);
        // A prefab placed that the scene didn't use yet (only those it uses have their meshes and
        // textures on the graphics card): collected again, so it has its render mesh.
        // The same when a field comes to name one (a Prefab field set in the Inspector).
        if (m_sceneLoaded && m_document && m_refresh == Refresh::None)
        {
            const uint64_t structure = m_document->StructureVersion() + (m_document->ValuesVersion() << 20)
                + (m_stageDocument ? m_stageDocument->StructureVersion() << 40 : 0);
            if (structure != m_checkedStructure)
            {
                m_checkedStructure = structure;
                const std::vector<flecs::entity_t> missing = m_variants.Uncovered(RenderVariants::UsedPrefabs(m_world, ReferencedPrefabRoots(*m_document)));
                if (!missing.empty())
                {
                    // A game spawning a prefab its scene doesn't name waits for it (2026-11-05: "If
                    // something will be spawned it has to be referenced somewhere in the scene").
                    std::set<std::string> told;
                    if (Playing())
                        for (flecs::entity_t id : missing)
                        {
                            const PrefabInfo* info = flecs::entity(m_world.World(), id).try_get<PrefabInfo>();
                            if (info && told.insert(info->path).second)   // (once per prefab, not per part)
                                log::warning("%s was spawned but the scene doesn't name it, so the game paused to load it. Choose "
                                             "it in a Prefab field of something in the scene, and it's loaded with the scene.",
                                    info->path.c_str());
                        }
                    m_refresh = Refresh::RenderMeshes;
                    m_quietUpdate = true;
                }
            }
        }
        // Rebuild between frames, never in the middle of one. The camera stays where it is. A scene asked
        // for waits a frame, so the frame saying it's opening is on screen while it loads.
        if (m_switchingScene && m_refresh == Refresh::Everything && m_openStage != OpeningStep::None)
            AdvanceSceneOpen();
        if (m_switchingScene && m_refresh == Refresh::Everything && m_openStage != OpeningStep::None)
            ;   // (still reading: the old scene drawn meanwhile)
        else if (m_refresh == Refresh::Everything || (m_refresh != Refresh::None && !m_sceneLoaded))
            BuildContent();
        else if (m_refresh != Refresh::None)
            UpdateSceneInPlace(m_refresh == Refresh::Prefabs);
    }

    void Viewer::SetDenoiser(bool on)
    {
        m_denoiser = on;
        UpdateWindowTitle();
        log::info("Denoiser %s", on ? "on" : "off");
    }

    bool Viewer::DlssRRAvailable() const
    {
        return m_dlss && m_dlss->Available();
    }

    const char* Viewer::DlssRRStatus() const
    {
        return m_dlss ? m_dlss->Status().c_str() : "";
    }

    const char* Viewer::DenoiserPluginName() const
    {
        return m_dlss ? m_dlss->Name().c_str() : "";
    }

    void Viewer::SetDlssRR(bool on)
    {
        m_settings.dlssRR = on && DlssRRAvailable();
        if (m_settings.dlssRR)
            m_settings.rayDenoiser = false;
        log::info("Denoiser: %s", m_settings.dlssRR ? DenoiserPluginName() : m_settings.rayDenoiser ? "RayDenoiser" : "none (the noisy picture)");
    }

    bool Viewer::RayDenoiserAvailable() const
    {
        return m_rayDenoiser && m_rayDenoiser->Ready();
    }

    std::string Viewer::RayDenoiserStatus() const
    {
        return m_rayDenoiser ? m_rayDenoiser->Status() : std::string("not loaded yet");
    }

    bool Viewer::FsrAvailable() const
    {
        return m_rayDenoiser && m_rayDenoiser->Ready() && m_rayDenoiser->FsrReady();
    }

    std::string Viewer::FsrStatus() const
    {
        return m_rayDenoiser && m_rayDenoiser->Ready() ? m_rayDenoiser->FsrStatus() : std::string("RayDenoiser isn't loaded");
    }

    void Viewer::SetRayDenoiser(bool on)
    {
        m_settings.rayDenoiser = on && RayDenoiserAvailable();
        if (m_settings.rayDenoiser)
            m_settings.dlssRR = false;
        log::info("Denoiser: %s", m_settings.rayDenoiser ? "RayDenoiser" : m_settings.dlssRR ? DenoiserPluginName() : "none (the noisy picture)");
    }

    void Viewer::SetFreezeWind(bool on)
    {
        m_freezeWind = on;
        if (m_deform)
            m_deform->SetFrozenTime(on ? float(m_surfaceTime) : -1.f);
        if (m_lean)
            m_lean->SetFrozenTime(on ? float(m_surfaceTime) : -1.f);
    }

    void Viewer::SetDeformInTurn(bool on)
    {
        m_deformInTurn = on;
        if (m_deform)
            m_deform->SetInTurn(on);
    }

    void Viewer::SetCameraPipeline(bool on)
    {
        if (m_shaderLoading)
        {
            m_settings.gbufferPipeline = on;   // (made when the new shaders are applied: StartShaderLoad)
            return;
        }
        // (Made on first use: the Console says how long.)
        m_settings.gbufferPipeline = on && m_lighting && m_lighting->MakeCameraPipeline(uint32_t(m_surfaceShaders.Shaders().size()));
        if (on && !m_settings.gbufferPipeline)
            log::warning("The camera's pass's ray tracing pipeline isn't available here (GPU, driver or shader); using the compute version.");
        if (!m_settings.gbufferPipeline && m_lighting)
        {
            // (The compute version, made only now: the startup trim.)
            if (!m_lighting->MakeComputeVersions(true, false))
                log::error("The camera's pass's compute version didn't load: nothing is drawn (are the shaders built?).");
            WantPasses();
        }
        log::info("The camera's pass: %s", m_settings.gbufferPipeline ? "ray tracing pipeline" : "compute (inline ray queries)");
    }

    void Viewer::SetPathPipeline(bool on)
    {
        if (m_shaderLoading)
        {
            m_settings.ptPipeline = on;   // (made when the new shaders are applied: StartShaderLoad)
            return;
        }
        // (Made on first use: a while, the Console says how long.)
        m_settings.ptPipeline = on && m_lighting && m_lighting->MakePathPipeline(uint32_t(m_surfaceShaders.Shaders().size()));
        if (on && !m_settings.ptPipeline)
            log::warning("The bounce light's ray tracing pipeline isn't available here (GPU, driver or shader); using the compute versions.");
        if (!m_settings.ptPipeline && m_lighting)
        {
            if (!m_lighting->MakeComputeVersions(false, true))
                log::error("The bounce light's compute versions didn't load: no bounce light (are the shaders built?).");
            WantPasses();
        }
        log::info("Bounce light's path passes: %s", m_settings.ptPipeline ? "ray tracing pipeline" : "compute (inline ray queries)");
    }

    void Viewer::SetRayTracingPipeline(bool on)
    {
        m_settings.rayTracingPipeline = on;
        if (m_mode == RenderMode::Reference && !m_shaderLoading)   // (else when the new shaders are applied)
            MakeReference();
        WantPasses();
        log::info("Reference path tracer: %s", m_settings.rayTracingPipeline ? "ray tracing pipeline" : "compute (inline ray queries)");
    }

    bool Viewer::MakeReference()
    {
        // At start and after new shaders (2026-11-01: not mid-use). Its ray tracing pipeline
        // unless the compute version is asked for (--rt-compute, View > Debug > Measurements) or the GPU
        // can't make it; the compute version only then (the startup trim). Compiled without the reference, the engine's own stands
        // in, holding only the library's shaders: the pipeline made for those, the project's drawing as
        // Standard in it until their compile is done (WantPasses).
        if (!m_pathTrace)
            return false;
        if (m_settings.rayTracingPipeline && !m_pathTrace->RayTracingPipelineAvailable())
        {
            const size_t engine = m_engineShaders.Shaders().size(), all = m_surfaceShaders.Shaders().size();
            const uint32_t shaders = uint32_t(m_shadersPasses.reference || all <= engine ? all : engine);
            const auto start = std::chrono::steady_clock::now();
            if (m_pathTrace->CreateRayTracingPipeline(shaders))
                log::info("Reference path tracer: its ray tracing pipeline made in %.1f s.",
                    std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
            else
            {
                log::warning("The ray tracing pipeline version of the reference isn't available here (GPU, driver or shader); using the "
                             "compute version.");
                m_settings.rayTracingPipeline = false;
            }
        }
        if (!m_settings.rayTracingPipeline && !m_pathTrace->HasComputePipeline())
        {
            const auto start = std::chrono::steady_clock::now();
            if (!m_pathTrace->CreatePipeline())
            {
                log::error("The reference's compute version didn't load (are the shaders built?).");
                return false;
            }
            log::info("Reference path tracer: its compute pipeline made in %.1f s.",
                std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
        }
        m_pathTrace->ResetAccumulation();
        return true;
    }

    ShaderPassChoice Viewer::WantedPasses() const
    {
        // (The startup trim, 2026-11-01: the compute versions of the camera's, bounce light's and
        // reference's passes only while one runs, a measurement switch or a GPU without their ray tracing
        // pipelines.)
        ShaderPassChoice wanted;
        wanted.computeVersions = !m_settings.ptPipeline || !m_settings.gbufferPipeline
            || (m_pathTrace && m_mode == RenderMode::Reference && !m_settings.rayTracingPipeline);
        // The reference only while it's on (2026-11-04): its passes were most of every save's
        // compile (about two minutes) and its pipeline most of the wait after. Off, the engine's own
        // stands in (its pipeline made at start and after each compile, holding the library's shaders).
        wanted.reference = !m_options.player && m_mode == RenderMode::Reference;
        wanted.skin = m_options.player || m_surfaces.skin;
        wanted.hair = m_options.player || m_surfaces.hair;
        return wanted;
    }

    void Viewer::WantPasses()
    {
        // A project with shaders of its own whose last compile left a pass now wanted out: the engine's
        // stands in, knowing only the library's shaders, until it's compiled too (a minute or so).
        const ShaderPassChoice wanted = WantedPasses();
        if (m_options.player || !m_project || m_shadersDirty || ProjectShaderFiles().empty()
            || ((!wanted.computeVersions || m_shadersPasses.computeVersions) && (!wanted.reference || m_shadersPasses.reference)
                && (!wanted.skin || m_shadersPasses.skin) && (!wanted.hair || m_shadersPasses.hair)))
            return;
        if (wanted.reference && !m_shadersPasses.reference)
            log::info("Shaders: compiling the Reference for the project's own shaders: this takes a few minutes, in the background "
                      "(the line over the Scene shows how long so far). Until it's done, materials using them draw as Standard in it.");
        else if ((wanted.skin && !m_shadersPasses.skin) || (wanted.hair && !m_shadersPasses.hair))
            log::info("Shaders: compiling skin's or hair's light for the project's own shaders too (until it's done, light bouncing off materials "
                      "using them onto it is as off Standard).");
        else
            log::info("Shaders: compiling the compute versions of the passes for the project's own shaders too (until it's done, "
                      "materials using them draw as Standard there).");
        m_shadersDirty = true;
    }

    void Viewer::SetMirrors(bool on)
    {
        m_settings.primarySurfaceReplacement = on;
        m_lighting->ResetHistory();   // last frame's G-buffer holds the other kind of surface
        UpdateWindowTitle();
        log::info("Mirrors (primary surface replacement): %s", on ? "on" : "off");
    }

    void Viewer::SetDebugView(DebugView view)
    {
        m_settings.debugView = uint32_t(view);
        UpdateWindowTitle();
        log::info("View: %s", DebugViewName(view));
    }

    GameGraphics Viewer::CurrentGraphics() const
    {
        // (While a photo settles: the settings it puts back, not those raised for it.)
        if (m_photo)
            return m_photo->before;
        GameGraphics g = m_graphics;
        // (A game's window as it is: Alt+Enter switches full screen too.)
        if (m_options.player && !m_options.headless)
            if (GLFWwindow* window = GetDeviceManager()->GetWindow())
                g.display = glfwGetWindowMonitor(window) ? GameGraphics::Display::Fullscreen : GameGraphics::Display::Windowed;
        g.resolution = uint32_t(m_resolution);
        g.resolutionScale = m_resolutionScale;
        g.bounces = m_settings.maxBounces;
        g.lightPicking = m_lightSamples;
        g.fogQuality = m_fogQuality;
        g.textureQuality = m_textureQuality;
        return g.Clamped();
    }

    void Viewer::ApplyGraphics(const GameGraphics& settings)
    {
        const GameGraphics g = settings.Clamped();
        m_graphics = g;
        SetQualityResolution(QualityResolution(g.resolution));
        SetResolutionScale(g.resolutionScale);
        SetMaxBounces(g.bounces);
        m_lightSamples = g.lightPicking;   // (both read every frame)
        m_fogQuality = g.fogQuality;
        SetTextureQuality(g.textureQuality);
    }

    void Viewer::MountReducedTextures()
    {
        // Texture Quality's folders: the cache's compressed textures without their biggest mips.
        for (uint32_t quality = 1; quality <= kTextureQualityMost; ++quality)
            m_rootFs->mount(TextureQualityFolder(quality), ReducedTextureFiles(m_rootFs.get(), "/cache", quality));
    }

    std::filesystem::path Viewer::TextureFile(const std::string& path, TextureUse use, bool whole)
    {
        const std::filesystem::path chosen = ChooseTextureFile(path, use, whole);
        m_textureNames[chosen.generic_string()] = path;
        return chosen;
    }

    std::filesystem::path Viewer::ChooseTextureFile(const std::string& path, TextureUse use, bool whole)
    {
        // (Texture Quality: the compressed copies read through a folder that leaves their biggest mips
        // out. The plain pictures, drawn only until their copies are made, are as they are.)
        const std::filesystem::path cache = std::filesystem::path(TextureQualityFolder(whole ? 0u : m_textureQuality)) / "Textures";
        const std::filesystem::path plain = std::filesystem::path("/project") / FromUtf8(path);
        if (!m_project || !m_assets || !m_compressTextures || !CanCompressTexture(path))
            return plain;
        const AssetRecord* record = m_assets->FindByPath(path);
        if (!record || record->contentHash == 0)
            return plain;
        // Its copy for this use; else (while that's made) one made for another use, which differs only
        // in its mips; else the picture.
        const std::filesystem::path compressed = CompressedTexturePath(m_project->CacheFolder(), record->guid, record->TextureHash(), use);
        const std::filesystem::path found = FindCompressedTexture(m_project->CacheFolder(), record->guid, record->TextureHash(), use,
            [](const std::filesystem::path& file) { return ContentFiles::Exists(file); });
        if (found == compressed)
            return cache / found.filename();
        // Not made yet: in the editor, made in the background (the plain picture drawn meanwhile).
        if (!m_options.player && !m_options.headless && !ContentFiles::InPack(compressed))
        {
            if (m_textureQueue.Pending() == 0 && m_texturesCompressed == 0)
                m_textureBatchStart = std::chrono::steady_clock::now();
            m_textureQueue.Request(m_project->AssetsFolder() / FromUtf8(path), use, compressed, record->textureImport);
        }
        return found.empty() ? plain : cache / found.filename();
    }

    std::vector<PackedTexture> Viewer::PackedTextures(const ShaderHeader& header, const MaterialValues& values)
    {
        std::vector<PackedTexture> made;
        if (!m_project || !m_assets || !m_compressTextures || !m_packTextures)
            return made;
        for (const TexturePack& pack : PlanTexturePacks(header, values, [this](const Guid& guid) { return m_assets->Find(guid); }))
        {
            const std::string name = pack.FileName();
            const std::filesystem::path compressed = m_project->CacheFolder() / "Textures" / name;
            if (ContentFiles::Exists(compressed))
            {
                // Its layout (where each map went; a uniform metallic's value), read once.
                auto known = m_packLayouts.find(name);
                if (known == m_packLayouts.end())
                {
                    TexturePackLayout layout;
                    std::string text;
                    if (!ContentFiles::ReadText(TexturePackLayoutPath(compressed), text) || !ParseTexturePackLayout(text, layout))
                    {
                        layout.channels.clear();   // (none: each where the plan put it)
                        for (const TexturePackSource& source : pack.sources)
                            layout.channels.push_back(source.into);
                    }
                    known = m_packLayouts.emplace(name, layout).first;
                }
                made.push_back({ std::filesystem::path(TextureQualityFolder(m_textureQuality)) / "Textures" / name, pack, known->second });
                m_textureNames[made.back().file.generic_string()] = pack.Description();   // (Stats > Memory)
                continue;
            }
            // Not made yet: in the editor, made in the background (its sources drawn meanwhile).
            if (!m_options.player && !m_options.headless && !ContentFiles::InPack(compressed))
            {
                if (m_textureQueue.Pending() == 0 && m_texturesCompressed == 0)
                    m_textureBatchStart = std::chrono::steady_clock::now();
                m_textureQueue.RequestPack(pack, m_project->AssetsFolder(), compressed);
            }
        }
        return made;
    }

    void Viewer::PumpTextureCompression(float elapsedSeconds)
    {
        // Sounds' loudness measured (S4b): read again at their next play, at their bus's target.
        std::vector<std::string> soundFailures;
        for (const std::string& done : m_loudnessQueue.TakeDone(soundFailures))
            if (const std::optional<Guid> guid = Guid::Parse(done))
            {
                m_soundCache.erase(*guid);
                ++m_soundsMeasured;
            }
        for (const std::string& failure : soundFailures)
            log::warning("Sound: couldn't be prepared or measured (it plays as recorded): %s.", failure.c_str());
        std::vector<std::string> failures;
        std::vector<std::filesystem::path> sources;
        const size_t finished = m_textureQueue.TakeFinished(failures, &sources);
        m_texturesFinished.insert(m_texturesFinished.end(), sources.begin(), sources.end());
        for (const std::string& failure : failures)
            log::warning("Textures: not compressed (%s); drawn as the plain picture.", failure.c_str());
        m_texturesCompressed += finished;
        m_textureRefreshTimer += elapsedSeconds;
        const size_t pending = m_textureQueue.Pending();
        if (pending > 0 && !m_textureCompressingSaid)
        {
            m_textureCompressingSaid = true;
            log::info("Textures: compressing %zu for the GPU (BC7) in the background, once; they're drawn as the plain pictures "
                      "until then.", pending);
        }
        // The compressed copies swapped in when all are made, or every 20 seconds while a lot are.
        if (m_texturesCompressed > 0 && (pending == 0 || m_textureRefreshTimer > 20.f))
        {
            if (pending == 0)
            {
                log::info("Textures: %zu compressed in %.0f s.", m_texturesCompressed,
                    std::chrono::duration<double>(std::chrono::steady_clock::now() - m_textureBatchStart).count());
                m_texturesCompressed = 0;
                m_textureCompressingSaid = false;
            }
            m_textureRefreshTimer = 0.f;
            // Only the pictures just compressed read again (as their copies); the rest stay loaded. (Every
            // picture was forgotten until 2026-11-20: a pack's 380, decoded again every 20 seconds while its
            // copies were made, hung the editor for minutes.)
            m_texturesSwap = true;
            m_countPlainTextures = true;
            m_refresh = std::max(m_refresh, Refresh::RenderMeshes);
            m_quietUpdate = true;
        }
    }

    void Viewer::AdvanceSceneOpen()
    {
        switch (m_openStage)
        {
        case OpeningStep::Note:
        {
            // (The frame saying "Opening" is on screen.) Its assets listed on a worker: the scene file, its
            // prefabs, their meshes' sidecars and materials, read and followed (FindSceneAssets).
            const AssetRecord* scene = m_project && m_assets ? m_assets->FindByPath(m_openScene) : nullptr;
            if (!scene)
            {
                m_openStage = OpeningStep::None;
                return;
            }
            // What each texture property holds, from the shaders (as the scene upload decides it).
            auto uses = std::make_shared<std::map<std::string, TextureUse>>();
            for (const SurfaceShader& shader : m_surfaceShaders.Shaders())
                for (const ShaderProperty& p : shader.header.properties)
                    if (p.type == ShaderPropertyType::Texture && !uses->count(p.name))
                        (*uses)[p.name] = p.srgb ? TextureUse::Color : p.fallback == TextureFallback::FlatNormal ? TextureUse::Normal : TextureUse::Data;
            HoldAssetWatch(true);   // (the database is read on the worker: not changed meanwhile)
            m_openListing = std::async(std::launch::async, [project = &*m_project, assets = m_assets.get(), guid = scene->guid, uses] {
                SceneReads reads;
                const GameAssetUse use = FindSceneAssets(*project, *assets, guid, [uses](const std::string& name) -> std::optional<TextureUse> {
                    const auto found = uses->find(name);
                    return found == uses->end() ? std::nullopt : std::optional<TextureUse>(found->second);
                });
                for (const auto& [texture, how] : use.textureUse)
                    if (const AssetRecord* record = assets->Find(texture))
                        reads.textures.push_back({ record->path, how });
                std::error_code ec;
                for (const Guid& asset : use.assets)
                    if (const AssetRecord* record = assets->Find(asset); record && record->type == AssetType::Mesh
                        && !std::filesystem::exists(MeshCachePath(project->CacheFolder(), asset), ec))
                        reads.meshes.push_back(asset);
                return reads;
            });
            m_openStage = OpeningStep::Listing;
            return;
        }
        case OpeningStep::Listing:
        {
            if (m_openListing.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                return;
            const SceneReads reads = m_openListing.get();
            HoldAssetWatch(false);
            if (!m_refreshAfterListing.empty())
                RefreshAssetsNow(std::exchange(m_refreshAfterListing, {}));
            // (Its textures aren't read ahead any more: the switch keeping them dropped the new scene's own,
            // as the upload holds only their table slots; 2026-11-20: "fine to revert whatever it was
            // causing this, its a much worse issue than slightly lower load times". The switch empties the
            // texture cache again, as before, and the upload reads them.)
            PreloadMeshes(reads.meshes);
            m_openStage = OpeningStep::Reading;
            return;
        }
        case OpeningStep::Reading:
            if (!m_preloading && m_meshPreloadsQueued == 0)
                m_openStage = OpeningStep::None;   // (loaded this frame, its reading done)
            return;
        case OpeningStep::None:
            return;
        }
    }

    std::string Viewer::SceneOpeningStep() const
    {
        if (m_openStage == OpeningStep::Listing)
            return "Listing what it uses...";
        if (m_openStage == OpeningStep::Reading)
        {
            const auto [done, all] = PreloadProgress();
            return "Reading its meshes: " + std::to_string(done) + " of " + std::to_string(all);
        }
        return {};
    }

    void Viewer::CountPlainTextures()
    {
        // Every loaded plain picture ("/project/...") whose compressed copy exists: after a swap-in there
        // should be none. Named in the Console, so a miss can be traced.
        if (!m_project || !m_assets || !m_compressTextures)
            return;
        std::vector<std::string> plain;
        {
            const std::string prefix = "/project/";
            for (auto it = m_TextureCache->begin(), end = m_TextureCache->end(); it != end; ++it)
            {
                const std::string& path = it->first.path;
                if (path.rfind(prefix, 0) != 0 || !it->second || !it->second->texture)
                    continue;
                const std::string asset = path.substr(prefix.size());
                const AssetRecord* record = CanCompressTexture(asset) ? m_assets->FindByPath(asset) : nullptr;
                if (!record || record->contentHash == 0)
                    continue;
                const TextureUse use = it->first.options.sRGBMode == engine::SRGBMode::ForceSRGB ? TextureUse::Color : TextureUse::Data;
                if (!FindCompressedTexture(m_project->CacheFolder(), record->guid, record->TextureHash(), use,
                        [](const std::filesystem::path& file) { return ContentFiles::Exists(file); }).empty())
                    plain.push_back(asset);
            }
        }
        m_stats.plainTexturesWithCopies = plain.size();
        if (plain.empty())
            return;
        std::string names;
        for (size_t i = 0; i < plain.size() && i < 5; ++i)
            names += (i ? ", " : "") + plain[i];
        log::warning("Textures: %zu still drawn uncompressed though their copies are made (%s%s). Reopening the scene swaps them; "
                     "please report this.", plain.size(), names.c_str(), plain.size() > 5 ? ", ..." : "");
    }

    void Viewer::SetPackTextures(bool on)
    {
        if (on == m_packTextures)
            return;
        m_packTextures = on;
        m_texturesDirty = true;
        m_refresh = std::max(m_refresh, Refresh::RenderMeshes);
        log::info("Textures: materials' roughness, metallic and height maps %s.",
            on ? "packed into one texture each" : "read from their own textures (the measurement switch: View > Debug)");
    }

    void Viewer::SetCompressTextures(bool on)
    {
        if (on == m_compressTextures)
            return;
        m_compressTextures = on;
        m_texturesDirty = true;
        m_refresh = std::max(m_refresh, Refresh::RenderMeshes);
        log::info("Textures: %s.", on ? "compressed (BC7)" : "plain pictures (the measurement switch: View > Debug)");
    }

    void Viewer::SetTextureQuality(uint32_t quality)
    {
        quality = std::min(quality, kTextureQualityMost);
        if (quality == m_textureQuality)
            return;
        m_textureQuality = quality;
        if (Loading())
            return;   // (nothing read yet: the first load reads them at this quality)
        // Every texture read again, at its new size (as the Compressed Textures switch does).
        m_texturesDirty = true;
        m_refresh = std::max(m_refresh, Refresh::RenderMeshes);
        static const char* const names[] = { "Full", "Half", "Quarter" };
        log::info("Textures: %s quality; read again.", names[quality]);
    }

    void Viewer::SetMaxBounces(uint32_t bounces)
    {
        bounces = std::min(bounces, 4u);
        if (bounces != m_settings.maxBounces)
        {
            m_settings.maxBounces = bounces;
            // (Paths kept from last frame were of the old length: started afresh.)
            if (m_lighting)
                m_lighting->ResetHistory();
            if (m_pathTrace)
                m_pathTrace->ResetAccumulation();
        }
        // 0: no bounce light, ReSTIR DI alone (ReSTIR PT's passes don't run). The editor's reference
        // view is left alone (it takes the number itself).
        if (m_mode != RenderMode::Reference && m_mode != RealtimeMode())
        {
            if (Loading())
                m_mode = RealtimeMode();   // (the renderers aren't made yet)
            else
                SetRenderMode(RealtimeMode());
        }
    }

    bool Viewer::ResolutionApplies() const
    {
        // (As LightingPass decides to use it: its inputs pass must have compiled too.) RayDenoiser renders smaller too,
        // its pixels repeated over the output until its own enlarging (raydenoiser-engine step 6).
        if (m_mode != RenderMode::Reference && m_denoiser && m_settings.rayDenoiser && RayDenoiserAvailable() && m_lighting)
            return true;
        return m_mode != RenderMode::Reference && m_denoiser && m_settings.dlssRR && m_lighting && m_lighting->DlssReady();
    }

    donut::math::uint2 Viewer::RenderSize() const
    {
        const uint2 picture = ResolutionScaledSize(m_resolutionScale, m_viewportSize.x, m_viewportSize.y);
        return ResolutionApplies() ? ScaledRenderSize(m_resolution, picture.x, picture.y) : picture;
    }

    uint64_t Viewer::FogGridOnlyBytes() const
    {
        const FogPass* fog = m_lighting && m_settings.fog.enabled ? m_lighting->Fog() : nullptr;
        return fog ? fog->MemoryBytes() - fog->SmokeBytes() : 0;
    }
}
