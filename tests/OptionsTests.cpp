// RayEngine - command-line option tests.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "Options.h"

#include <initializer_list>
#include <vector>

using namespace ray;

namespace
{
    // Runs the parser on a list of arguments (the program name is added in front).
    bool Parse(std::initializer_list<const char*> args, Options& options)
    {
        std::vector<const char*> argv = { "RayEngine" };
        argv.insert(argv.end(), args.begin(), args.end());
        return ParseOptions(int(argv.size()), argv.data(), options);
    }
}

TEST_CASE("Options: defaults")
{
    Options options;
    REQUIRE(Parse({}, options));
    CHECK(options.mode == RenderMode::RealTime);   // real time, denoised, mirrors on
    CHECK(options.denoiser);
    CHECK(options.mirrors);
    CHECK(options.showStats);
    CHECK(options.statsPath.empty());
    CHECK(options.benchmarkPath.empty());
    CHECK_FALSE(options.headless);
    CHECK(options.width == 1280);
    CHECK(options.height == 720);
    CHECK(options.frames == 256);
}

TEST_CASE("Options: render modes")
{
    Options options;
    REQUIRE(Parse({ "--mode", "realtime" }, options));
    CHECK(options.mode == RenderMode::RealTime);
    REQUIRE(Parse({ "--mode", "realtime-direct" }, options));
    CHECK(options.mode == RenderMode::RealTimeDirect);
    REQUIRE(Parse({ "--mode", "reference" }, options));
    CHECK(options.mode == RenderMode::Reference);
    CHECK_FALSE(Parse({ "--mode", "raster" }, options));
}

TEST_CASE("Options: headless rendering")
{
    Options options;
    REQUIRE(Parse({ "--headless", "--project", "Game", "--frames", "30", "--output", "out.png", "--no-denoiser" }, options));
    CHECK(options.headless);
    CHECK(options.frames == 30);
    CHECK(options.outputPath == "out.png");
    CHECK_FALSE(options.denoiser);

    // Measuring against the reference: linear .pfm frames, the last few kept, in a window for DLSS-RR,
    // at a chosen resolution mode, the camera moving along a line and back.
    Options measure;
    CHECK_FALSE(measure.headlessWindow);
    CHECK(measure.outputLast == 0);
    CHECK(measure.outputEvery == 1);
    CHECK_FALSE(measure.hasCameraTo);
    REQUIRE(Parse({ "--headless-window", "--project", "Game", "--output", "C:/Measure/a.pfm", "--output-last", "16",
        "--output-every", "4", "--resolution", "performance", "--camera", "0,1,0,1,1,0",
        "--camera-to", "0,1,2,1,1,2", "--move-frames", "40", "--move-at", "319" }, measure));
    CHECK(measure.headless);   // (a headless run, in a window)
    CHECK(measure.headlessWindow);
    CHECK(measure.outputLast == 16);
    CHECK(measure.outputEvery == 4);
    CHECK(measure.resolution == "performance");
    CHECK(measure.hasCamera);
    CHECK(measure.hasCameraTo);
    CHECK(measure.cameraToEye[2] == doctest::Approx(2.f));
    CHECK(measure.cameraToTarget[0] == doctest::Approx(1.f));
    CHECK(measure.moveFrames == 40);
    CHECK(measure.hasMoveAt);
    CHECK(measure.moveAt == 319);
    Options bad;
    CHECK_FALSE(Parse({ "--headless", "--project", "Game", "--output-every", "0" }, bad));
    CHECK_FALSE(Parse({ "--headless", "--project", "Game", "--move-frames", "0" }, bad));
    CHECK_FALSE(Parse({ "--headless", "--project", "Game", "--camera-to", "1,2,3" }, bad));

    // Without a project there's nothing to render (the built-in test scene is gone).
    Options none;
    CHECK_FALSE(Parse({ "--headless" }, none));
    // --scene went with it.
    CHECK_FALSE(Parse({ "--scene", "box.gltf" }, none));
}

TEST_CASE("Options: game projects")
{
    Options options;
    REQUIRE(Parse({}, options));
    CHECK(options.projectPath.empty());

    REQUIRE(Parse({ "--project", "C:/Games/Beach" }, options));
    CHECK(options.projectPath == "C:/Games/Beach");
    CHECK_FALSE(options.newProject);

    Options fresh;
    REQUIRE(Parse({ "--new-project", "Beach" }, fresh));
    CHECK(fresh.projectPath == "Beach");
    CHECK(fresh.newProject);

    Options both;
    CHECK_FALSE(Parse({ "--project", "A", "--new-project", "B" }, both));
    CHECK_FALSE(Parse({ "--project" }, both));
}

TEST_CASE("Options: debug views")
{
    Options options;
    REQUIRE(Parse({}, options));
    CHECK(options.view == DebugView::Final);
    REQUIRE(Parse({ "--mode", "restir", "--view", "reflections-noisy" }, options));
    CHECK(options.view == DebugView::ReflectionsNoisy);
    REQUIRE(Parse({ "--view", "reflection-distance" }, options));
    CHECK(options.view == DebugView::ReflectionDistance);
    // A denoiser plugin: loaded by default where one is installed; its log; not loaded. (The names from before
    // plugins, --dlss-log and --no-dlss, still work: scripts use them.)
    REQUIRE(Parse({ "--denoiser-log" }, options));
    CHECK(options.dlssLog);
    CHECK(options.dlss);
    REQUIRE(Parse({ "--no-denoiser-plugin" }, options));
    CHECK_FALSE(options.dlss);
    REQUIRE(Parse({ "--dlss-log" }, options));
    CHECK(options.dlssLog);
    REQUIRE(Parse({ "--no-dlss" }, options));
    CHECK_FALSE(options.dlss);
    REQUIRE(Parse({ "--dlss" }, options));
    CHECK(options.dlss);
    REQUIRE(Parse({ "--view", "fog-spikes" }, options));
    CHECK(options.view == DebugView::FogSpikes);
    REQUIRE(Parse({ "--view", "dlss-motion" }, options));
    CHECK(options.view == DebugView::DlssMotion);
    REQUIRE(Parse({ "--view", "dlss-normals" }, options));
    CHECK(options.view == DebugView::DlssNormals);
    CHECK_FALSE(Parse({ "--view", "sparkles" }, options));
    CHECK(options.mirrors);
    REQUIRE(Parse({ "--no-mirrors" }, options));
    CHECK_FALSE(options.mirrors);
    CHECK(options.rayTracingPipeline);   // (the Reference's pipeline: the default since 2026-10-30)
    REQUIRE(Parse({ "--rt-compute" }, options));
    CHECK_FALSE(options.rayTracingPipeline);
    REQUIRE(Parse({ "--rt-pipeline" }, options));
    CHECK(options.rayTracingPipeline);

    // Every view has a name and a --view key, and the keys round trip.
    for (uint32_t v = 0; v < uint32_t(DebugView::Count); ++v)
    {
        Options parsed;
        REQUIRE(Parse({ "--view", DebugViewKey(DebugView(v)) }, parsed));
        CHECK(parsed.view == DebugView(v));
        CHECK(std::string(DebugViewName(DebugView(v))).size() > 0);
    }
}

TEST_CASE("Options: scene commands need a project")
{
    Options options;
    REQUIRE(Parse({ "--project", "Game", "--open", "Scenes/Beach.scene" }, options));
    CHECK(options.openScene == "Scenes/Beach.scene");

    Options create;
    REQUIRE(Parse({ "--project", "Game", "--create-prefabs", "--create-scene", "Scenes/Test.scene" }, create));
    CHECK(create.createPrefabs);
    CHECK(create.createScene == "Scenes/Test.scene");

    Options bad;
    CHECK_FALSE(Parse({ "--open", "Scenes/Beach.scene" }, bad));     // no project
    CHECK_FALSE(Parse({ "--create-prefabs" }, bad));
    CHECK_FALSE(Parse({ "--project", "Game", "--open", "A.scene", "--create-scene", "B.scene" }, bad));

    // The 100,000-instance test: a scattered scene.
    Options scatter;
    REQUIRE(Parse({ "--project", "Game", "--create-scene", "Scenes/Field.scene", "--scatter", "100000", "--stats", "stats.json" }, scatter));
    CHECK(scatter.scatter == 100000);
    CHECK(scatter.statsPath == "stats.json");
    CHECK_FALSE(Parse({ "--project", "Game", "--scatter", "100" }, bad));   // nothing to make
    CHECK_FALSE(Parse({ "--project", "Game", "--create-scene", "A.scene", "--scatter", "lots" }, bad));

    // Step 9's measurement: without a window, on a scene.
    Options bench;
    REQUIRE(Parse({ "--project", "Game", "--open", "Scenes/Field.scene", "--benchmark", "bench.json" }, bench));
    CHECK(bench.benchmarkPath == "bench.json");
    CHECK(bench.headless);
    CHECK_FALSE(Parse({ "--project", "Game", "--benchmark", "bench.json" }, bad));   // no scene to measure

    // The fog test scene.
    Options fog;
    REQUIRE(Parse({ "--new-project", "Game", "--create-fog-sample" }, fog));
    CHECK(fog.createFogSample);
    CHECK_FALSE(Parse({ "--create-fog-sample" }, bad));   // no project

    // The glass test scene.
    Options glass;
    REQUIRE(Parse({ "--new-project", "Game", "--create-glass-sample" }, glass));
    CHECK(glass.createGlassSample);
    CHECK_FALSE(Parse({ "--create-glass-sample" }, bad));   // no project
}

TEST_CASE("Options: invalid input is rejected")
{
    Options options;
    CHECK_FALSE(Parse({ "--width", "0" }, options));       // sizes must be positive
    CHECK_FALSE(Parse({ "--width", "wide" }, options));
    CHECK_FALSE(Parse({ "--frames" }, options));           // missing value
    CHECK_FALSE(Parse({ "--teleport" }, options));         // unknown argument
}

TEST_CASE("Options: direct light's sky and BRDF candidates")
{
    Options options;
    REQUIRE(Parse({}, options));
    CHECK(options.diEnvironmentSamples == 1);
    CHECK(options.diBrdfSamples == 1);
    REQUIRE(Parse({ "--sky-samples", "8", "--brdf-samples", "3" }, options));
    CHECK(options.diEnvironmentSamples == 8);
    CHECK(options.diBrdfSamples == 3);
    Options bad;
    CHECK_FALSE(Parse({ "--sky-samples" }, bad));
}

TEST_CASE("Options: light picking (by power by default, the light tree on request)")
{
    Options options;
    REQUIRE(Parse({}, options));
    CHECK(options.lightPicking == 1);     // from the power table
    CHECK(options.lightCandidates == 0);  // (as the game's Light Picking)
    CHECK(options.capturePath.empty());
    CHECK(options.captureSkip == 32);
    CHECK(options.captureAccumulate == 1000);
    CHECK(options.captureLevel == 3);
    REQUIRE(Parse({ "--project", "Game", "--capture", "caps", "--capture-skip", "8", "--capture-level", "0" }, options));
    CHECK(options.capturePath == "caps");
    CHECK(options.headless);
    CHECK(options.captureSkip == 8);
    CHECK(options.captureLevel == 0);
    Options targets;
    REQUIRE(Parse({ "--project", "Game", "--capture-targets", "caps", "--capture-accumulate", "500" }, targets));
    CHECK(targets.captureTargetsPath == "caps");
    CHECK(targets.captureAccumulate == 500);
    CHECK(!Parse({ "--capture-accumulate", "0" }, options));
    CHECK(!Parse({ "--capture-level", "20" }, options));
    CHECK(!Parse({ "--rtxdi" }, options));   // (gone with RTXDI, 2026-12-08)
    CHECK(!Parse({ "--light-picking", "rtxdi" }, options));
    REQUIRE(Parse({ "--light-picking", "tree" }, options));
    CHECK(options.lightPicking == 2);
    REQUIRE(Parse({ "--light-picking", "power" }, options));
    CHECK(options.lightPicking == 1);
    REQUIRE(Parse({ "--light-picking", "tree", "--light-candidates", "4" }, options));
    CHECK(options.lightPicking == 2);
    CHECK(options.lightCandidates == 4);
    Options bad;
    CHECK_FALSE(Parse({ "--light-picking", "fast" }, bad));
    CHECK_FALSE(Parse({ "--light-picking" }, bad));
    CHECK_FALSE(Parse({ "--light-candidates", "65" }, bad));
}

TEST_CASE("Options: the mirror paths test switch")
{
    Options options;
    REQUIRE(Parse({}, options));
    CHECK_FALSE(options.testNoMirrorPaths);
    REQUIRE(Parse({ "--test-no-mirror-paths" }, options));
    CHECK(options.testNoMirrorPaths);
}

TEST_CASE("Options: Measurements' switches from the start")
{
    Options options;
    REQUIRE(Parse({}, options));
    CHECK_FALSE((options.testCameraCompute || options.testBounceCompute || options.testLeavesStopBounces || options.testPlainBounces));
    REQUIRE(Parse({ "--test-camera-compute", "--test-bounce-compute", "--test-leaves-stop-bounces", "--test-plain-bounces" }, options));
    CHECK((options.testCameraCompute && options.testBounceCompute && options.testLeavesStopBounces && options.testPlainBounces));
    CHECK_FALSE(options.testBouncePipeline);
    REQUIRE(Parse({ "--test-bounce-pipeline" }, options));
    CHECK(options.testBouncePipeline);
}

TEST_CASE("Options: the first bounce's test switch")
{
    Options options;
    REQUIRE(Parse({}, options));
    CHECK_FALSE(options.testRandomFirstBounce);
    REQUIRE(Parse({ "--test-pt-random-first" }, options));
    CHECK(options.testRandomFirstBounce);
    // (The reuse switches left with RTXDI, 2026-12-08.)
    CHECK_FALSE(Parse({ "--test-no-pt-reuse" }, options));
}

TEST_CASE("Options: DLSS-RR's preset")
{
    Options options;
    REQUIRE(Parse({}, options));
    CHECK(options.dlssPreset == 0);
    REQUIRE(Parse({ "--dlss-preset", "e" }, options));
    CHECK(options.dlssPreset == 5);
    Options bad;
    CHECK_FALSE(Parse({ "--dlss-preset", "Z" }, bad));
}


TEST_CASE("Options: the camera's start and the still test (Deform D6)")
{
    Options options;
    REQUIRE(Parse({}, options));
    CHECK_FALSE(options.hasCamera);
    CHECK_FALSE(options.testStill);
    REQUIRE(Parse({ "--camera", "1,1.7,-30,25.5,0,0", "--test-still" }, options));
    CHECK(options.hasCamera);
    CHECK(options.testStill);
    CHECK(options.cameraEye[1] == doctest::Approx(1.7f));
    CHECK(options.cameraEye[2] == doctest::Approx(-30.f));
    CHECK(options.cameraTarget[0] == doctest::Approx(25.5f));
    Options bad;
    CHECK_FALSE(Parse({ "--camera", "1,2,3" }, bad));
    CHECK_FALSE(Parse({ "--camera", "1,2,3,4,5,6,7" }, bad));
    CHECK_FALSE(Parse({ "--camera", "1,2,3,1,2,3" }, bad));
    CHECK_FALSE(Parse({ "--camera", "a,b,c,d,e,f" }, bad));
}

TEST_CASE("Options: --bounces wins over View > Quality > Bounces")
{
    Options options;
    REQUIRE(Parse({}, options));
    CHECK(options.maxBounces == 3);
    CHECK_FALSE(options.maxBouncesGiven);   // (the menu's choice applies)
    Options given;
    REQUIRE(Parse({ "--bounces", "2" }, given));
    CHECK(given.maxBounces == 2);
    CHECK(given.maxBouncesGiven);
}

TEST_CASE("Options: --build-code needs an existing project (agents A1)")
{
    Options options;
    REQUIRE(Parse({ "--build-code", "--project", "Game" }, options));
    CHECK(options.buildCode);
    Options none;
    CHECK_FALSE(Parse({ "--build-code" }, none));
    Options fresh;
    CHECK_FALSE(Parse({ "--build-code", "--new-project", "Game" }, fresh));
}

TEST_CASE("Options: --compile-shaders needs an existing project (game builds GB3)")
{
    Options options;
    REQUIRE(Parse({ "--compile-shaders", "--project", "Game" }, options));
    CHECK(options.compileShaders);
    Options none;
    CHECK_FALSE(Parse({ "--compile-shaders" }, none));
    Options fresh;
    CHECK_FALSE(Parse({ "--compile-shaders", "--new-project", "Game" }, fresh));
}

TEST_CASE("Options: the editor's development menus are hidden unless --developer-menus")
{
    // (View > Debug and RayDenoiser's Development checks: 2026-12-13, hidden for the release.)
    Options options;
    REQUIRE(Parse({ "--project", "Game" }, options));
    CHECK(!options.developerMenus);
    Options shown;
    REQUIRE(Parse({ "--project", "Game", "--developer-menus" }, shown));
    CHECK(shown.developerMenus);
}

TEST_CASE("Options: --raydenoiser-half-layers takes a list of layer names")
{
    Options options;
    REQUIRE(Parse({ "--raydenoiser-half-layers", "enc_conv0,dec_conv1b,,bottleneck" }, options));
    CHECK(options.rayDenoiserHalfLayers == std::vector<std::string>{ "enc_conv0", "dec_conv1b", "bottleneck" });
    CHECK_FALSE(options.rayDenoiserHalf);
    Options none;
    REQUIRE(Parse({}, none));
    CHECK(none.rayDenoiserHalfLayers.empty());
}

TEST_CASE("Options: --no-pipeline-cache")
{
    Options options;
    CHECK(options.pipelineCache);
    REQUIRE(Parse({ "--no-pipeline-cache" }, options));
    CHECK_FALSE(options.pipelineCache);
}

TEST_CASE("Options: --vulkan-undeclared-micromaps")
{
    Options options;
    CHECK(options.declareVulkanMicromaps);
    REQUIRE(Parse({ "--vulkan-undeclared-micromaps" }, options));
    CHECK_FALSE(options.declareVulkanMicromaps);
}

TEST_CASE("Options: --raydenoiser-kernels times the network without a window")
{
    Options options;
    CHECK_FALSE(options.rayDenoiserKernels);
    REQUIRE(Parse({ "--raydenoiser-kernels", "--project", "somewhere" }, options));
    CHECK(options.rayDenoiserKernels);
    CHECK(options.headless);
    Options without;
    CHECK_FALSE(Parse({ "--raydenoiser-kernels" }, without));   // (any project: none, nothing runs)
}

TEST_CASE("Options: --raydenoiser-joined-input")
{
    Options options;
    REQUIRE(Parse({}, options));
    CHECK_FALSE(options.rayDenoiserJoinedInput);
    REQUIRE(Parse({ "--raydenoiser-joined-input" }, options));
    CHECK(options.rayDenoiserJoinedInput);
}

TEST_CASE("Options: --raydenoiser-watch names a layer")
{
    Options options;
    REQUIRE(Parse({ "--raydenoiser-watch", "dec_conv1b" }, options));
    CHECK(options.rayDenoiserWatch == "dec_conv1b");
    CHECK_FALSE(Parse({ "--raydenoiser-watch" }, options));
}

TEST_CASE("Options: --raydenoiser-exposure-floor takes a share under 1")
{
    Options options;
    REQUIRE(Parse({}, options));
    CHECK(options.rayDenoiserExposureFloor < 0.f);   // (the engine's own)
    REQUIRE(Parse({ "--raydenoiser-exposure-floor", "0" }, options));
    CHECK(options.rayDenoiserExposureFloor == 0.f);
    REQUIRE(Parse({ "--raydenoiser-exposure-floor", "0.25" }, options));
    CHECK(options.rayDenoiserExposureFloor == doctest::Approx(0.25f));
    CHECK_FALSE(Parse({ "--raydenoiser-exposure-floor", "1.5" }, options));
    CHECK_FALSE(Parse({ "--raydenoiser-exposure-floor", "abc" }, options));
}

TEST_CASE("Options: --raydenoiser-input-dither takes off, light or all")
{
    Options options;
    REQUIRE(Parse({}, options));
    CHECK(options.rayDenoiserInputDither == -1);   // (the engine's own)
    REQUIRE(Parse({ "--raydenoiser-input-dither", "off" }, options));
    CHECK(options.rayDenoiserInputDither == 0);
    REQUIRE(Parse({ "--raydenoiser-input-dither", "light" }, options));
    CHECK(options.rayDenoiserInputDither == 1);
    REQUIRE(Parse({ "--raydenoiser-input-dither", "all" }, options));
    CHECK(options.rayDenoiserInputDither == 2);
    CHECK_FALSE(Parse({ "--raydenoiser-input-dither", "some" }, options));
}

TEST_CASE("Options: lamps left out of glass's reflections, one kind at a time")
{
    Options options;
    REQUIRE(Parse({}, options));
    CHECK_FALSE((options.testNoLampsFirstGlass || options.testNoLampsLaterGlass || options.testNoLampsTurnedBack));
    REQUIRE(Parse({ "--test-no-lamps-later-glass" }, options));
    CHECK((!options.testNoLampsFirstGlass && options.testNoLampsLaterGlass && !options.testNoLampsTurnedBack));
    REQUIRE(Parse({ "--test-no-lamps-first-glass", "--test-no-lamps-turned-back" }, options));
    CHECK((options.testNoLampsFirstGlass && options.testNoLampsTurnedBack));
}
