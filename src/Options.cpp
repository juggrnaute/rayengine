// RayEngine - command-line options.
// Copyright (c) 2026 RayEngine contributors.

#include "Options.h"

#include <donut/core/log.h>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <string_view>

namespace ray
{
    const char* RenderModeName(RenderMode mode)
    {
        switch (mode)
        {
        case RenderMode::RealTime: return "Real time";
        case RenderMode::RealTimeDirect: return "Real time, direct light only";
        default: return "reference path tracer";
        }
    }

    const char* DebugViewName(DebugView view)
    {
        switch (view)
        {
        case DebugView::Reflections: return "reflections";
        case DebugView::ReflectionsNoisy: return "reflections before the denoiser";
        case DebugView::Diffuse: return "diffuse light";
        case DebugView::ReflectionDistance: return "reflection distance";
        case DebugView::Roughness: return "roughness";
        case DebugView::FogLight: return "fog light only";
        case DebugView::FogThisFrame: return "fog light, this frame only";
        case DebugView::FogSpikes: return "fog spikes";
        case DebugView::DlssMotion: return "Plugin motion";
        case DebugView::DlssNormals: return "Plugin normals";
        default: return "final image";
        }
    }

    const char* DebugViewKey(DebugView view)
    {
        switch (view)
        {
        case DebugView::Reflections: return "reflections";
        case DebugView::ReflectionsNoisy: return "reflections-noisy";
        case DebugView::Diffuse: return "diffuse";
        case DebugView::ReflectionDistance: return "reflection-distance";
        case DebugView::Roughness: return "roughness";
        case DebugView::FogLight: return "fog";
        case DebugView::FogThisFrame: return "fog-frame";
        case DebugView::FogSpikes: return "fog-spikes";
        case DebugView::DlssMotion: return "dlss-motion";
        case DebugView::DlssNormals: return "dlss-normals";
        default: return "final";
        }
    }

    static void PrintUsage()
    {
        donut::log::info(
            "RayEngine [options]\n"
            "  --api dx12|vulkan     graphics API (default dx12 on Windows, vulkan elsewhere)\n"
            "  --project <folder>    open a game project (Assets/ is watched for changes)\n"
            "  --new-project <folder>\n"
            "                        create a game project in a new or empty folder, then open it\n"
            "  --build-code          with --project: build the project's code as the editor does, print\n"
            "                        the build's messages and what the code holds, then quit (no window,\n"
            "                        no GPU; for coding agents: exit code 0 built, 1 errors, 2 no code)\n"
            "  --write-pack <file>   with --project: write the project's game data into a pack file that\n"
            "                        RayPlayer --pack plays (its code's library beside it), then quit (no\n"
            "                        window, no GPU; compile the shaders first with --compile-shaders)\n"
            "  --build-game <folder> with --project: build the game into the folder (File > Build Game): its\n"
            "                        code, shaders for both graphics APIs, pack, the player renamed to the\n"
            "                        game's name with its icon, and the engine's files it needs; then quit\n"
            "                        (no window, no GPU; exit code 0 built)\n"
            "  --compile-shaders     with --project: compile the project's shaders for every graphics API the\n"
            "                        engine was built for (what RayPlayer loads instead of compiling), print\n"
            "                        what happened, then quit (no window, no GPU; exit code 0 compiled)\n"
            "  --open <Scenes/Name.scene>\n"
            "                        open a scene of the project (path inside Assets)\n"
            "  --create-prefabs      make a prefab next to every mesh that has none\n"
            "  --create-scene <Scenes/Name.scene>\n"
            "                        make a scene placing every prefab once, then open it\n"
            "  --scatter <n>         with --create-scene: place n instances of the prefabs at random\n"
            "                        spots instead (the 100,000-instance test: --scatter 100000)\n"
            "  --create-fog-sample   with a new project's cube: make Scenes/FogTest.scene (a foggy room\n"
            "                        with a doorway and a light panel outside it) and FogTorches.scene\n"
            "                        (the same with 30 small torches), whichever is missing; open the first\n"
            "  --create-wind-sample  with a new project's cube: make Scenes/WindTest.scene (a field of\n"
            "                        stalks leaning in the wind; a project shader with Lean) and open it\n"
            "  --create-deform-sample in a project the engine made: make Scenes/DeformTest.scene (a\n"
            "                        field of grass bending in the wind; a project shader with Deform)\n"
            "  --create-wave-sample  in a project the engine made: make Scenes/WaveTest.scene (water\n"
            "                        tiles with waves that meet at their edges; Per Instance) and open it\n"
            "  --create-field-sample in a project the engine made: make Scenes/FieldTest.scene (40,000\n"
            "                        Grass-shader clumps and 16 water tiles, for measuring Deform)\n"
            "  --create-physics-sample in a project the engine made: make Scenes/PhysicsTest.scene (crates,\n"
            "                        balls and a ramp with Colliders and Rigidbodies: press Play)\n"
            "  --create-bounce-sample in a project the engine made: make Scenes/BounceTest.scene (a closed\n"
            "                        room lit by the sun through one window: nearly all bounce light)\n"
            "  --create-water-sample in a project the engine made: make Scenes/WaterTest.scene (Water\n"
            "                        Simple over a sea floor sloping from a beach into deep water)\n"
            "  --create-ocean-sample in a project the engine made: make Scenes/OceanTest.scene (a Water in\n"
            "                        Ocean mode to the horizon, rocks, and a pond on an island)\n"
            "  --create-beach-sample in a project the engine made: make Scenes/BeachTest.scene (the\n"
            "                        Water shader's sea to the horizon off a sloping sand beach, rocks in the surf)\n"
            "  --create-terrain-sample in a project the engine made: make Scenes/TerrainTest.scene (a 1 km\n"
            "                        Terrain: hills, a valley, mountains; grass, dirt, rock and snow)\n"
            "  --create-glass-sample with a new project's cube: make Scenes/GlassTest.scene (glass, water\n"
            "                        and a diamond before a striped wall, and two window panes); open it\n"
            "  --width <n> --height <n>\n"
            "  --mode realtime|reference|realtime-direct\n"
            "                        renderer: Real time (default, real time), the reference\n"
            "                        path tracer, or direct light alone\n"
            "  --no-denoiser         real-time modes: show the raw, noisy image\n"
            "  --no-mirrors          real-time modes: no primary surface replacement (key P toggles)\n"
            "  --rt-compute          reference mode: trace with the compute shader, not the ray tracing pipeline\n"
            "  --view <name>         real-time modes: final (default), reflections, reflections-noisy,\n"
            "                        diffuse, reflection-distance, roughness, fog, fog-frame, fog-spikes,\n"
            "                        dlss-motion, dlss-normals\n"
            "                        (View > Debug > Debug Views in the editor)\n"
            "  --bounces <n>         how many times light bounces, 0 to 4 (default 3; 0: direct light only)\n"
            "  --sky-samples <n>     direct light: sky candidates per pixel (default 1)\n"
            "  --brdf-samples <n>    direct light: BRDF-ray candidates per pixel, a ray each (default 1)\n"
            "  --light-picking <how> Direct light's candidates by power (the default) or tree (research)\n"
            "  --light-candidates <n> With power or tree, candidates from the light list per pixel (default 8, at most 64)\n"
            "  --test-no-mirror-paths  a test: bounce light's paths through smooth surfaces' mirrors left out\n"
            "  --test-pt-random-first  a test: bounce light's first bounce from independent random numbers\n"
            "                        (as before 2026-11-06), not ones spread evenly over pixels and frames\n"
            "  --test-camera-compute, --test-bounce-compute, --test-leaves-stop-bounces, --test-plain-bounces\n"
            "                        tests: these switches of View > Debug > Measurements on from the start (Camera's Pass\n"
            "                        Through a Compute Shader, Bounce Light Through Compute Shaders, Leaves Stop Bounce\n"
            "                        Light, Plain Bounce Materials), to measure them without a window\n"
            "  --test-no-lamps-first-glass, --test-no-lamps-later-glass, --test-no-lamps-turned-back\n"
            "                        tests: lamps left out of one kind of reflection in glass (the three No Lamps switches of\n"
            "                        View > Debug > Measurements), to find which makes the bright specks in it\n"
            "  --test-bounce-pipeline  a test: bounce light through its ray tracing pipeline (the default but on a Mac)\n"
            "  --denoiser-preset <A..H>  which of an installed denoiser plugin's trained models (default: its own choice)\n"
            "  --debug               enable graphics API validation\n"
            "  --gpu-validation      DirectX 12: also check every resource shaders read, on the GPU\n"
            "                        (very slow); its messages in the Console and the log file\n"
            "  --no-denoiser-plugin  don't load an installed denoiser plugin\n"
            "  --denoiser-log        ask an installed denoiser plugin for its own detailed log (when it won't start)\n"
            "  --headless            render without a window and save an image\n"
            "  --frames <n>          headless: frames to render before saving (default 256)\n"
            "  --output <file.png>   headless: output image (default render.png); a .pfm saves the linear\n"
            "                        light before exposure and tone mapping, as floats (to compare with the reference)\n"
            "  --output-last <n>     headless: save the last n frames, <file>_000 and on (to measure flicker)\n"
            "  --output-every <k>    with --output-last: every k-th frame (default 1)\n"
            "  --resolution native|quality|balanced|performance\n"
            "                        headless: the renderer's resolution mode (default: the project's)\n"
            "  --headless-window     a headless run that opens a window, so a denoiser plugin that needs one can run\n"
            "  --camera x,y,z,tx,ty,tz  where the camera starts (metres) and the point it looks at\n"
            "  --camera-to x,y,z,tx,ty,tz  headless: the camera moves from --camera to here and back,\n"
            "                        --move-frames <n> each way (default 120); --move-at <f>: held at frame f's place\n"
            "  --test-still          a test: nothing leans or deforms (to measure what the motion costs)\n"
            "  --capture <folder>    headless: each frame as a denoiser receives it, saved (docs/capture.md);\n"
            "                        --capture-skip <n> frames first not saved (default 32)\n"
            "  --capture-targets <folder>  each captured frame held still and added up, its target;\n"
            "                        --capture-accumulate <n> frames (default 1000)\n"
            "  --capture-level <0..19>  the capture's zstd level (default 3; 0: not compressed)\n"
            "  --stats <file.json>   write the stats panel's numbers to a file when the run ends\n"
            "  --no-stats            (kept for older scripts: Stats is the Scene toolbar's Stats button)\n"
            "  --developer-menus     show the editor's development menus: View > Debug, and RayDenoiser's Development\n"
            "                        checks under Edit > Graphics Settings > Denoiser (hidden otherwise)\n"
            "  --deform-bench <file.json>\n"
            "      Deform's measurement (moving vertices): what refitting and rebuilding ray tracing\n"
            "      structures costs on this machine; needs --project (any project).\n"
            "  --raydenoiser <network.rdnn>\n"
            "      RayDenoiser's network, for Edit > Graphics Settings > Denoiser > RayDenoiser (default:\n"
            "      raydenoiser.rdnn beside the program); needs a driver with Shader Model 6.10\n"
            "  --raydenoiser-half   RayDenoiser's network in half precision throughout (by default the layers\n"
            "      trained for 8 bits run in 8 bits where the driver can)\n"
            "  --raydenoiser-half-layers <a,b,...>   those layers only in half precision (names as the log's\n"
            "      \"RayDenoiser's layers\" line), to find which 8-bit layers clip in a scene\n"
            "  --raydenoiser-exposure-floor <share>   RayDenoiser's exposure works its scale out from no less than that\n"
            "      share of the frame's mean brightness (0.15 unless given; 0: the median alone, as before 2026-12-20)\n"
            "  --raydenoiser-input-dither off|light|all   RayDenoiser's input rounded to 8 bits with a random part of a\n"
            "      step added first: the frame's light (as it runs unless given), every channel, or none (as before\n"
            "      2026-12-20: faint rings in a lamp's smooth falloff), to compare\n"
            "  --raydenoiser-watch <layer>  (or all) about once a second the log says what that layer of RayDenoiser's network\n"
            "      reads against the range it rounds in: how much is cut off at the top, how much rounded to nothing\n"
            "  --no-pipeline-cache    Vulkan: don't keep the graphics card's versions of the shaders between starts\n"
            "  --vulkan-undeclared-micromaps  Vulkan: shaders and ray tracing pipelines don't declare that they\n"
            "                        trace opacity micromaps, as before (to compare the time)\n"
            "  --raydenoiser-joined-input   the layer joining the network's input back in rounds it at its own,\n"
            "      coarser step, as before 2026-12-19 (to compare: rings in smooth light without it)\n"
            "  --raydenoiser-check <network.rdnn> <frame.rdin | clip.rdclip>\n"
            "      run RayDenoiser on what tools/denoiser/export_engine.py exported and compare with PyTorch:\n"
            "      a frame (the network alone) or a clip (frames in a row: the exposure, the history, the\n"
            "      packing too); needs --project (any project) and a driver with Shader Model 6.10\n"
            "  --raydenoiser-kernels\n"
            "      time each version of the code that runs RayDenoiser's network, layer by layer, compare their\n"
            "      outputs, and quit; needs --project (any project)\n"
            "  --benchmark <file.json>\n"
            "                        with a project and a scene: measure the responsiveness budgets\n"
            "                        (open, move everything, a prefab edit, save) without a window,\n"
            "                        write them to the file and quit; the scene file isn't changed");
    }

    static bool ParseUint(const char* text, uint32_t& value)
    {
        char* end = nullptr;
        unsigned long v = std::strtoul(text, &end, 10);
        if (end == text || *end != '\0' || v == 0)
            return false;
        value = uint32_t(v);
        return true;
    }

    // The same, 0 allowed (--capture-level 0: stored as they are; --capture-skip 0: from the first frame).
    static bool ParseUintOrZero(const char* text, uint32_t& value)
    {
        char* end = nullptr;
        unsigned long v = std::strtoul(text, &end, 10);
        if (end == text || *end != '\0')
            return false;
        value = uint32_t(v);
        return true;
    }

    // "x,y,z,tx,ty,tz": six numbers, the camera's place and the point it looks at.
    static bool ParseCamera(const char* text, float (&eye)[3], float (&target)[3])
    {
        float values[6];
        const char* p = text;
        for (int i = 0; i < 6; ++i)
        {
            char* end = nullptr;
            values[i] = std::strtof(p, &end);
            if (end == p || (i < 5 && *end != ',') || (i == 5 && *end != '\0'))
                return false;
            p = end + 1;
        }
        for (int i = 0; i < 3; ++i)
        {
            eye[i] = values[i];
            target[i] = values[i + 3];
        }
        if (values[0] == values[3] && values[1] == values[4] && values[2] == values[5])
            return false;   // (looking at itself: no direction)
        return true;
    }

    bool ParseOptions(int argc, const char* const* argv, Options& options)
    {
#if !defined(_WIN32) && !defined(__APPLE__)   // (a Mac's Metal goes by D3D12's name: WindowDevice.h)
        options.api = nvrhi::GraphicsAPI::VULKAN;
#endif
        for (int i = 1; i < argc; ++i)
        {
            std::string_view arg = argv[i];
            const char* next = (i + 1 < argc) ? argv[i + 1] : nullptr;
            auto needValue = [&]() -> bool {
                if (!next) { donut::log::error("Missing value for %s", argv[i]); return false; }
                ++i;
                return true;
            };

            if (arg == "--help" || arg == "-h") { PrintUsage(); return false; }
            else if (arg == "--headless") options.headless = true;
            else if (arg == "--headless-window") { options.headlessWindow = true; options.headless = true; }
            else if (arg == "--output-last") { if (!needValue() || !ParseUint(argv[i], options.outputLast)) return false; }
            else if (arg == "--output-every") { if (!needValue() || !ParseUint(argv[i], options.outputEvery) || options.outputEvery == 0) return false; }
            else if (arg == "--resolution") { if (!needValue()) return false; options.resolution = argv[i]; }
            else if (arg == "--compile-shaders") options.compileShaders = true;
            else if (arg == "--build-game")
            {
                if (!needValue()) return false;
                options.buildGame = argv[i];
            }
            else if (arg == "--write-pack")
            {
                if (!needValue()) return false;
                options.writePack = argv[i];
            }
            else if (arg == "--debug") options.debugLayer = true;
            else if (arg == "--gpu-validation")
            {
                options.debugLayer = true;
                options.gpuValidation = true;
            }
            else if (arg == "--denoiser-log" || arg == "--dlss-log") options.dlssLog = true;   // (the second: its name before plugins)
            else if (arg == "--dlss") options.dlss = true;        // the default; kept so older command lines still work
            else if (arg == "--no-pipeline-cache") options.pipelineCache = false;
            else if (arg == "--vulkan-undeclared-micromaps") options.declareVulkanMicromaps = false;
            else if (arg == "--no-denoiser-plugin" || arg == "--no-dlss") options.dlss = false;
            else if (arg == "--no-denoiser") options.denoiser = false;
            else if (arg == "--no-mirrors") options.mirrors = false;
            else if (arg == "--rt-pipeline") options.rayTracingPipeline = true;   // (the default since 2026-10-30)
            else if (arg == "--rt-compute") options.rayTracingPipeline = false;
            else if (arg == "--no-stats") options.showStats = false;
            else if (arg == "--developer-menus") options.developerMenus = true;
            else if (arg == "--api")
            {
                if (!needValue()) return false;
                std::string_view v = argv[i];
#ifdef __APPLE__
                if (v != "metal") { donut::log::error("--api %s: a Mac has only metal", argv[i]); return false; }
#else
                if (v == "dx12") options.api = nvrhi::GraphicsAPI::D3D12;
                else if (v == "vulkan") options.api = nvrhi::GraphicsAPI::VULKAN;
                else { donut::log::error("Unknown API '%s'", argv[i]); return false; }
#endif
            }
            else if (arg == "--mode")
            {
                if (!needValue()) return false;
                std::string_view v = argv[i];
                if (v == "reference") options.mode = RenderMode::Reference;
                else if (v == "realtime" || v == "restir") options.mode = RenderMode::RealTime;   // (the old names still work)
                else if (v == "realtime-direct" || v == "restir-di") options.mode = RenderMode::RealTimeDirect;
                else { donut::log::error("Unknown mode '%s'", argv[i]); return false; }
            }
            else if (arg == "--project" || arg == "--new-project")
            {
                if (!needValue()) return false;
                if (!options.projectPath.empty()) { donut::log::error("Only one --project or --new-project at a time"); return false; }
                options.projectPath = argv[i];
                options.newProject = (arg == "--new-project");
            }
            else if (arg == "--open") { if (!needValue()) return false; options.openScene = argv[i]; }
            else if (arg == "--create-prefabs") options.createPrefabs = true;
            else if (arg == "--create-scene") { if (!needValue()) return false; options.createScene = argv[i]; }
            else if (arg == "--view")
            {
                if (!needValue()) return false;
                bool found = false;
                for (uint32_t v = 0; v < uint32_t(DebugView::Count); ++v)
                    if (std::string_view(argv[i]) == DebugViewKey(DebugView(v)))
                    {
                        options.view = DebugView(v);
                        found = true;
                    }
                if (!found) { donut::log::error("Unknown view '%s'", argv[i]); return false; }
            }
            else if (arg == "--output") { if (!needValue()) return false; options.outputPath = argv[i]; }
            else if (arg == "--stats") { if (!needValue()) return false; options.statsPath = argv[i]; }
            else if (arg == "--create-fog-sample") options.createFogSample = true;
            else if (arg == "--create-glass-sample") options.createGlassSample = true;
            else if (arg == "--create-wind-sample") options.createWindSample = true;
            else if (arg == "--create-deform-sample") options.createDeformSample = true;
            else if (arg == "--create-wave-sample") options.createWaveSample = true;
            else if (arg == "--create-field-sample") options.createFieldSample = true;
            else if (arg == "--create-bounce-sample") options.createBounceSample = true;
            else if (arg == "--create-physics-sample") options.createPhysicsSample = true;
            else if (arg == "--build-code") options.buildCode = true;
            else if (arg == "--create-water-sample") options.createWaterSample = true;
            else if (arg == "--create-ocean-sample") options.createOceanSample = true;
            else if (arg == "--create-beach-sample") options.createBeachSample = true;
            else if (arg == "--create-terrain-sample") options.createTerrainSample = true;
            else if (arg == "--benchmark")
            {
                if (!needValue()) return false;
                options.benchmarkPath = argv[i];
                options.headless = true;   // measured without a window
            }
            else if (arg == "--raydenoiser")
            {
                if (!needValue()) return false;
                options.rayDenoiser = argv[i];
            }
            else if (arg == "--raydenoiser-half") options.rayDenoiserHalf = true;
            else if (arg == "--raydenoiser-joined-input") options.rayDenoiserJoinedInput = true;
            else if (arg == "--raydenoiser-exposure-floor")
            {
                if (!needValue()) return false;
                char* end = nullptr;
                options.rayDenoiserExposureFloor = std::strtof(argv[i], &end);
                if ((end && *end) || !(options.rayDenoiserExposureFloor >= 0.f) || options.rayDenoiserExposureFloor >= 1.f)
                {
                    std::fprintf(stderr, "--raydenoiser-exposure-floor takes a share from 0 to under 1 (0.25): %s\n", argv[i]);
                    return false;
                }
            }
            else if (arg == "--raydenoiser-input-dither")
            {
                if (!needValue()) return false;
                const std::string which = argv[i];
                if (which != "off" && which != "light" && which != "all")
                {
                    std::fprintf(stderr, "--raydenoiser-input-dither takes off, light or all: %s\n", argv[i]);
                    return false;
                }
                options.rayDenoiserInputDither = which == "off" ? 0 : which == "light" ? 1 : 2;
            }
            else if (arg == "--raydenoiser-watch")
            {
                if (!needValue()) return false;
                options.rayDenoiserWatch = argv[i];
            }
            else if (arg == "--raydenoiser-half-layers")
            {
                if (!needValue()) return false;
                std::string list = argv[i];
                for (size_t at = 0; at <= list.size();)
                {
                    const size_t comma = std::min(list.find(',', at), list.size());
                    if (comma > at)
                        options.rayDenoiserHalfLayers.push_back(list.substr(at, comma - at));
                    at = comma + 1;
                }
            }
            else if (arg == "--raydenoiser-check")
            {
                if (i + 2 >= argc) { donut::log::error("--raydenoiser-check needs two files: the network and the frame or clip"); return false; }
                options.rayDenoiserCheckNetwork = argv[++i];
                options.rayDenoiserCheckFrame = argv[++i];
                options.headless = true;
            }
            else if (arg == "--raydenoiser-kernels")
                options.rayDenoiserKernels = options.headless = true;
            else if (arg == "--deform-bench")
            {
                if (!needValue()) return false;
                options.deformBenchPath = argv[i];
                options.headless = true;   // measured without a window
            }
            else if (arg == "--scatter") { if (!needValue() || !ParseUint(argv[i], options.scatter)) return false; }
            else if (arg == "--width") { if (!needValue() || !ParseUint(argv[i], options.width)) return false; }
            else if (arg == "--height") { if (!needValue() || !ParseUint(argv[i], options.height)) return false; }
            else if (arg == "--frames") { if (!needValue() || !ParseUint(argv[i], options.frames)) return false; }
            else if (arg == "--bounces")
            {
                // (0 is a number here: direct light only. ParseUint takes none.)
                if (!needValue())
                    return false;
                if (std::string(argv[i]) == "0")
                    options.maxBounces = 0;
                else if (!ParseUint(argv[i], options.maxBounces))
                    return false;
                options.maxBouncesGiven = true;
            }
            else if (arg == "--sky-samples") { if (!needValue() || !ParseUint(argv[i], options.diEnvironmentSamples)) return false; }
            else if (arg == "--test-no-mirror-paths") options.testNoMirrorPaths = true;
            else if (arg == "--test-pt-random-first") options.testRandomFirstBounce = true;
            else if (arg == "--test-no-lamps-first-glass") options.testNoLampsFirstGlass = true;
            else if (arg == "--test-no-lamps-later-glass") options.testNoLampsLaterGlass = true;
            else if (arg == "--test-no-lamps-turned-back") options.testNoLampsTurnedBack = true;
            else if (arg == "--test-camera-compute") options.testCameraCompute = true;
            else if (arg == "--test-bounce-compute") options.testBounceCompute = true;
            else if (arg == "--test-bounce-pipeline") options.testBouncePipeline = true;
            else if (arg == "--test-leaves-stop-bounces") options.testLeavesStopBounces = true;
            else if (arg == "--test-plain-bounces") options.testPlainBounces = true;
            else if (arg == "--test-still") options.testStill = true;
            else if (arg == "--camera")
            {
                if (!needValue())
                    return false;
                if (!ParseCamera(argv[i], options.cameraEye, options.cameraTarget))
                {
                    donut::log::error("--camera wants six numbers, the camera's place and what it looks at: x,y,z,tx,ty,tz");
                    return false;
                }
                options.hasCamera = true;
            }
            else if (arg == "--camera-to")
            {
                if (!needValue())
                    return false;
                if (!ParseCamera(argv[i], options.cameraToEye, options.cameraToTarget))
                {
                    donut::log::error("--camera-to wants six numbers, like --camera");
                    return false;
                }
                options.hasCameraTo = true;
            }
            else if (arg == "--move-frames") { if (!needValue() || !ParseUint(argv[i], options.moveFrames) || options.moveFrames == 0) return false; }
            else if (arg == "--move-at") { if (!needValue() || !ParseUint(argv[i], options.moveAt)) return false; options.hasMoveAt = true; }
            else if (arg == "--denoiser-preset" || arg == "--dlss-preset")
            {
                if (!needValue())
                    return false;
                const char c = static_cast<char>(std::toupper(static_cast<unsigned char>(argv[i][0])));
                if (c < 'A' || c > 'H' || argv[i][1] != 0)
                {
                    donut::log::error("--denoiser-preset takes a letter, A to H");
                    return false;
                }
                options.dlssPreset = uint32_t(c - 'A' + 1);
            }
            else if (arg == "--brdf-samples") { if (!needValue() || !ParseUint(argv[i], options.diBrdfSamples)) return false; }
            else if (arg == "--capture") { if (!needValue()) return false; options.capturePath = argv[i]; options.headless = true; }
            else if (arg == "--capture-skip") { if (!needValue() || !ParseUintOrZero(argv[i], options.captureSkip)) return false; }
            else if (arg == "--capture-targets") { if (!needValue()) return false; options.captureTargetsPath = argv[i]; options.headless = true; }
            else if (arg == "--capture-accumulate") { if (!needValue() || !ParseUint(argv[i], options.captureAccumulate) || options.captureAccumulate == 0) return false; }
            else if (arg == "--capture-level") { if (!needValue() || !ParseUintOrZero(argv[i], options.captureLevel) || options.captureLevel > 19) return false; }
            else if (arg == "--light-picking")
            {
                if (!needValue()) return false;
                std::string_view v = argv[i];
                if (v == "power") options.lightPicking = 1;
                else if (v == "tree") options.lightPicking = 2;
                else { donut::log::error("Unknown light picking '%s' (power or tree)", argv[i]); return false; }
            }
            else if (arg == "--light-candidates")
            {
                if (!needValue() || !ParseUint(argv[i], options.lightCandidates)) return false;
                if (options.lightCandidates > 64) { donut::log::error("--light-candidates: at most 64"); return false; }
            }
            else
            {
                donut::log::error("Unknown argument '%s'", argv[i]);
                PrintUsage();
                return false;
            }
        }
        const bool projectCommand = !options.openScene.empty() || options.createPrefabs || !options.createScene.empty() || options.createFogSample
            || options.createGlassSample || options.createWindSample || options.createDeformSample || options.createWaveSample || options.createFieldSample || options.createBounceSample || options.createPhysicsSample || options.createWaterSample || options.createOceanSample
            || options.createBeachSample || options.createTerrainSample;
        if (projectCommand && options.projectPath.empty())
        {
            donut::log::error("--open, --create-prefabs, --create-scene, --create-fog-sample, --create-glass-sample, --create-wind-sample, --create-deform-sample, --create-wave-sample, --create-field-sample, --create-bounce-sample, --create-physics-sample, --create-water-sample, --create-ocean-sample, --create-beach-sample and --create-terrain-sample need a project (--project <folder>)");
            return false;
        }
        if (!options.writePack.empty() && (options.projectPath.empty() || options.newProject))
        {
            donut::log::error("--write-pack needs an existing project: --project <folder>");
            return false;
        }
        if (!options.buildGame.empty() && (options.projectPath.empty() || options.newProject))
        {
            donut::log::error("--build-game needs an existing project: --project <folder>");
            return false;
        }
        if (options.compileShaders && (options.projectPath.empty() || options.newProject))
        {
            donut::log::error("--compile-shaders needs an existing project: --project <folder>");
            return false;
        }
        if (options.buildCode && (options.projectPath.empty() || options.newProject))
        {
            donut::log::error("--build-code needs an existing project: --project <folder>");
            return false;
        }
        if (options.headless && options.projectPath.empty())
        {
            donut::log::error("--headless needs a project to render: --project <folder> (the built-in test scene is gone)");
            return false;
        }
        if (!options.benchmarkPath.empty() && options.openScene.empty() && options.createScene.empty())
        {
            donut::log::error("--benchmark needs a scene: --project <folder> --open <Scenes/Name.scene> (or --create-scene with --scatter)");
            return false;
        }
        if (options.scatter && options.createScene.empty())
        {
            donut::log::error("--scatter needs --create-scene <Scenes/Name.scene> (the scene to make)");
            return false;
        }
        if (!options.openScene.empty() && !options.createScene.empty())
        {
            donut::log::error("Use --open or --create-scene, not both (--create-scene opens the new scene)");
            return false;
        }
        return true;
    }
}
