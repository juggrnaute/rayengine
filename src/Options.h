// RayEngine - command-line options.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <nvrhi/nvrhi.h>
#include <cstdint>
#include <string>
#include <vector>

namespace ray
{
    enum class RenderMode
    {
        Reference,  // brute-force path tracer, accumulates over frames (ground truth)
        RealTime,       // the real-time renderer: direct and bounce light
        RealTimeDirect, // direct light only, for comparison
    };

    const char* RenderModeName(RenderMode mode);

    // What the real-time modes show: the final image, or one ingredient of it, for finding out
    // where noise comes from. Cycled with V; --view picks one for headless renders.
    enum class DebugView : uint32_t
    {
        Final,
        Reflections,          // specular light only (after the denoiser when it's on)
        ReflectionsNoisy,     // specular light as it goes into the denoiser
        Diffuse,              // diffuse light only (after the denoiser when it's on)
        ReflectionDistance,   // how far reflected rays travel (the denoiser's blur guide)
        Roughness,            // roughness as the denoiser sees it
        FogLight,             // the fog's light only (the scene hidden)
        FogThisFrame,         // the fog's light from this frame alone: no firefly rejection, blur or blend
        FogSpikes,            // per column, the fog cell that stands out most from its neighbours (and the Console names the worst)
        DlssMotion,           // the motion DLSS Ray Reconstruction is told, as colour (2026-11-11)
        DlssNormals,          // the normal and roughness DLSS Ray Reconstruction is told, as colour
        Count,
    };

    const char* DebugViewName(DebugView view);      // for the window title and logs
    const char* DebugViewKey(DebugView view);       // for --view

    struct Options
    {
        nvrhi::GraphicsAPI api = nvrhi::GraphicsAPI::D3D12;
        std::string projectPath;        // game project folder to open (empty = none)
        bool newProject = false;        // create the project folder first (--new-project)
        bool buildCode = false;         // build the project's code, print what happened, and quit (--build-code: agents A1)
        std::string writePack;          // write the project's game data into this pack file and quit (--write-pack <file>: game builds GB4)
        std::string buildGame;          // build the game into this folder and quit (--build-game <folder>: game builds GB4)
        bool compileShaders = false;    // compile the project's shaders for every API, print what happened, and quit (--compile-shaders: game builds GB3)
        std::string openScene;          // project scene to open, Assets-relative (empty = asset preview)
        bool createPrefabs = false;     // make a prefab for every mesh that has none
        std::string createScene;        // make a scene placing every prefab once, then open it
        uint32_t scatter = 0;           // with createScene: that many instances at random spots instead
        bool createFogSample = false;   // make the fog test scene (a room, a light panel, Height Fog), then open it
        bool createWindSample = false;  // make the wind test scene (a field of leaning stalks, Deform D1), then open it
        bool createDeformSample = false; // make the deform test scene (a field of bending grass, Deform D2), then open it
        bool createOceanSample = false; // make the ocean test scene (a Water in Ocean mode, a pond: water W3), then open it
        bool createBeachSample = false; // make the beach test scene (the Water shader on a sand beach: water realism R1), then open it
        bool createTerrainSample = false; // make the terrain test scene (a 1 km Terrain, four layers: terrain T1), then open it
        bool createWaterSample = false; // make the water test scene (Water over a sloping sea floor, water W1), then open it
        bool createPhysicsSample = false; // make the physics test scene (crates, balls, a ramp: physics PH1), then open it
        bool createBounceSample = false; // make the bounce light test scene (a room lit through one window, performance P6), then open it
        bool createFieldSample = false; // make the field test scene (40,000 grass clumps and 16 water tiles, Deform D6), then open it
        bool createWaveSample = false;  // make the wave test scene (water tiles, Per Instance, Deform D5), then open it
        bool createGlassSample = false; // make the glass test scene (Transparent materials before stripes), then open it
        uint32_t width = 1280;
        uint32_t height = 720;
        uint32_t maxBounces = 3;
        bool maxBouncesGiven = false;   // --bounces was given: it wins over Edit > Graphics Settings > Bounces
        uint32_t diEnvironmentSamples = 1;   // --sky-samples: ReSTIR DI's sky candidates per pixel
        uint32_t diBrdfSamples = 1;          // --brdf-samples: ReSTIR DI's BRDF-ray candidates per pixel
        uint32_t lightPicking = 1;           // --light-picking power|tree: how direct light's candidates are picked (power: the default; docs/plans/nvidia-optional.md)
        uint32_t lightCandidates = 0;        // --light-candidates: how many of them from the light list, with power or tree (0: as the game's Light Picking, 8 by default)
        bool testNoMirrorPaths = false;      // --test-no-mirror-paths: ReSTIR PT's paths through smooth surfaces' mirrors left out (a test; biased)
        bool testStill = false;              // --test-still: nothing leans or deforms (Deform D6: what the motion costs)
        bool hasCamera = false;              // --camera x,y,z,tx,ty,tz: where the camera starts, and what it looks at
        float cameraEye[3] = { 0.f, 0.f, 0.f };
        float cameraTarget[3] = { 0.f, 0.f, 0.f };
        // --camera-to, --move-frames, --move-at: a headless run's camera moving there and back, the same
        // place at the same frame every run; --move-at holds it at one frame's place, for its reference.
        bool hasCameraTo = false;
        float cameraToEye[3] = { 0.f, 0.f, 0.f };
        float cameraToTarget[3] = { 0.f, 0.f, 0.f };
        uint32_t moveFrames = 120;
        bool hasMoveAt = false;
        uint32_t moveAt = 0;
        bool testRandomFirstBounce = false;  // --test-pt-random-first: bounce light's first bounce from independent random numbers (a test)
        // View > Debug > Measurements' switches, from the start (to measure them without a window):
        // --test-no-lamps-first-glass, -later-glass, -turned-back: lamps left out of one kind of reflection in glass (where its specks come from)
        bool testNoLampsFirstGlass = false;
        bool testNoLampsLaterGlass = false;
        bool testNoLampsTurnedBack = false;
        bool testCameraCompute = false;      // --test-camera-compute: Camera's Pass Through a Compute Shader
        bool testBounceCompute = false;      // --test-bounce-compute: Bounce Light Through Compute Shaders
        bool testBouncePipeline = false;     // --test-bounce-pipeline: that switch off (a Mac starts with it on)
        bool testLeavesStopBounces = false;  // --test-leaves-stop-bounces: Leaves Stop Bounce Light
        bool testPlainBounces = false;       // --test-plain-bounces: Plain Bounce Materials
        uint32_t dlssPreset = 0;             // --denoiser-preset <A..H>: which of a denoiser plugin's trained models (0: its default)
        bool debugLayer = false;        // graphics API validation
        bool gpuValidation = false;     // --gpu-validation: DirectX 12's GPU-based validation too (implies debugLayer), its messages in the log
        bool dlss = true;               // an installed denoiser plugin is loaded (render/DenoiserPlugin.h); --no-denoiser-plugin: not
        bool pipelineCache = true;   // --no-pipeline-cache: off, Vulkan's pipelines not kept between starts (render/VulkanPipelineCache)
        bool declareVulkanMicromaps = true;   // --vulkan-undeclared-micromaps: off, as before 2026-12-20 (render/VulkanMicromaps)
        bool dlssLog = false;           // --denoiser-log: a denoiser plugin's own detailed log, for when it won't start
        RenderMode mode = RenderMode::RealTime;
        bool denoiser = true;           // a denoiser on the real-time modes (RayDenoiser, or DLSS Ray Reconstruction)
        DebugView view = DebugView::Final;
        bool mirrors = true;            // primary surface replacement in the real-time modes
        // Reference mode: the ray tracing pipeline version (decision 0004's option B; the default since
        // 2026-10-30, 18% faster in the author's terrain scene); --rt-compute for the compute version.
        bool rayTracingPipeline = true;

        // Headless mode: render a fixed number of accumulated frames and save a PNG, no window.
        bool headless = false;
        // RayPlayer (game builds GB2): the game alone, no editor. The project's first scene in File >
        // Build Settings, its code as last built by the editor (not built again), playing at once.
        bool player = false;
        bool windowed = false;          // RayPlayer --windowed: a window, not the full screen
        std::string packPath;           // RayPlayer --pack <file>: a built game's pack (game builds GB4), mounted as its project
        std::string playerQuality;      // RayPlayer --quality native|quality|balanced|performance (empty: the editor's)
        uint32_t frames = 256;
        std::string outputPath = "render.png";
        uint32_t outputLast = 0;            // --output-last <n>: headless, the last n frames saved as <output>_000 and on (0: the last, as <output>)
        uint32_t outputEvery = 1;           // --output-every <k>: with --output-last, every k-th frame
        std::string resolution;             // --resolution: the renderer's resolution mode (empty: the project's)
        bool headlessWindow = false;        // --headless-window: a headless run in a window, so DLSS-RR can run
        // The training-data capture (docs/capture.md): --capture <folder>, a headless run's frames as a
        // denoiser receives them (from frame --capture-skip on, so the history has settled); then
        // --capture-targets <folder>, each of those frames again, held still and --capture-accumulate
        // frames added up (native resolution, no denoiser). --capture-level: zstd's level, 0 none.
        std::string capturePath;
        uint32_t captureSkip = 32;
        std::string captureTargetsPath;
        uint32_t captureAccumulate = 1000;
        uint32_t captureLevel = 3;

        bool showStats = true;          // the stats panel (F3)
        bool developerMenus = false;    // View > Debug and RayDenoiser's Development checks shown (--developer-menus; 2026-12-13: hidden for the release)
        std::string statsPath;          // write the stats to this file when the run ends (empty: don't)
        // Step 9's measurement (--benchmark): on the open scene, without a window, time the
        // responsiveness budgets (load, move everything, a prefab edit, save) and write them here.
        std::string benchmarkPath;
        // Deform's measurement (D0, docs/plans/deform.md): BLAS refits and rebuilds, tracing through
        // bent BLASes, the TLAS of leaning instances; written here (DeformBench.cpp).
        std::string deformBenchPath;
        // RayDenoiser's network (.rdnn) for the Denoiser list's RayDenoiser; empty: raydenoiser.rdnn beside the program.
        std::string rayDenoiser;
        bool rayDenoiserHalf = false;   // --raydenoiser-half: every layer in half precision, even those trained for 8 bits
        std::vector<std::string> rayDenoiserHalfLayers;   // --raydenoiser-half-layers a,b: those layers only (by name)
        float rayDenoiserExposureFloor = -1.f; // --raydenoiser-exposure-floor 0.25: the exposure's brightness no less than that share of the mean (under 0: the engine's own, 0.15; 0: none)
        int rayDenoiserInputDither = -1;       // --raydenoiser-input-dither off|light|all: 0, 1 or 2 (RayDenoiserTemporal::SetInputDither); -1: the engine's own, the light
        std::string rayDenoiserWatch;          // --raydenoiser-watch <layer>: the log says what it reads against its range
        bool rayDenoiserJoinedInput = false;   // --raydenoiser-joined-input: the input rounded at the joining layer's step
        // RayDenoiser checked against PyTorch (docs/plans/raydenoiser-engine.md, steps 2 and 3): its weights file (.rdnn)
        // and a frame (.rdin) or a clip (.rdclip) with PyTorch's results, from tools/denoiser/export_engine.py.
        bool rayDenoiserKernels = false;          // --raydenoiser-kernels: time the network's kernels and quit (RunRayDenoiserKernels)
        std::string rayDenoiserCheckNetwork;
        std::string rayDenoiserCheckFrame;
    };

    // Parses argv. Returns false (after printing usage) on --help or a bad argument.
    bool ParseOptions(int argc, const char* const* argv, Options& options);
}
