// RayEngine - reference path tracer pass: compute with inline ray tracing, or (the option B spike,
// docs/plans/master-shaders.md) a ray tracing pipeline with a closest-hit shader per surface shader.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "FogParameters.h"
#include "render/PipelineLibraries.h"
#include "render/Zeroed.h"

#include <nvrhi/nvrhi.h>
#include <donut/core/math/math.h>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "ShaderParameters.h"
#include "LightingParameters.h"   // TriangleLight

namespace donut::engine { class ShaderFactory; class Scene; }
namespace ray { class GpuScene; }

    // Whether bounce light goes through its ray tracing pipeline unless asked otherwise. Not on a Mac: the pipeline
    // pays for itself with ray reordering, which Metal doesn't have; through compute, Bistro's bounce light took 20.0 ms,
    // not 24.4, at Native on an M3 Max (2026-12-21; docs/plans/mac.md, "Bistro").
#ifdef __APPLE__
    inline constexpr bool kBounceLightPipeline = false;
#else
    inline constexpr bool kBounceLightPipeline = true;
#endif

namespace ray
{
    struct PathTraceSettings
    {
        uint32_t maxBounces = 3;   // how many times light bounces on its way to the surface seen; 0: direct light only
        // The scene's Waters' Underwater Bounces (EffectiveUnderwaterBounces; 0 or maxBounces: no limit):
        // ReSTIR PT's new paths from what's seen through water bounce at most this often (water R7).
        uint32_t underwaterBounces = 0;
        // ReSTIR DI's candidates per pixel per frame for the sky (environment map) and along the BRDF
        // (each of those a ray). 2026-10-15: glossy metals (roughness 0.1 to 0.3) reflecting a
        // sunset sky show drifting bright blotches in ReSTIR DI alone; to measure against these.
        uint32_t diEnvironmentSamples = 1;
        uint32_t diBrdfSamples = 1;
        bool testNoMirrorPaths = false;   // --test-no-mirror-paths (LightingParameters.h: LIGHTING_TEST_NO_MIRROR_PATHS)
        bool testPlainBounces = false;    // View > Debug > Measurements (LIGHTING_TEST_PLAIN_BOUNCES): bounce hits plain grey, to time shading
        bool testSolidCutoutBounces = false;   // View > Debug > Measurements (LIGHTING_TEST_SOLID_CUTOUT_BOUNCES): bounce rays see cutouts solid
        bool testExactCutoutBounces = false;   // View > Debug > Measurements (LIGHTING_TEST_EXACT_CUTOUT_BOUNCES): bounces ask Cutout materials, not micromaps
        bool testNoPathStopping = false;  // View > Debug > Measurements (LIGHTING_TEST_NO_PATH_STOPPING): bounce paths never stopped early
        // View > Debug > Measurements, the camera's pass at water in parts (LightingParameters.h, water R7).
        bool testNoGlassReflection = false;   // LIGHTING_TEST_NO_GLASS_REFLECTION
        bool testNoWaterLight = false;        // LIGHTING_TEST_NO_WATER_LIGHT
        bool testPlainUnderGlass = false;     // LIGHTING_TEST_PLAIN_UNDER_GLASS
        bool testCameraAsLight = false;       // LIGHTING_TEST_CAMERA_AS_LIGHT
        bool testWaterNoShore = false;        // LIGHTING_TEST_WATER_NO_SHORE
        bool testShoreMapPlain = false;       // a measurement: the shore's waves read the shore map blended in straight lines, as before 2026-11-26 (SHORE_TEXTURE_PLAIN)
        bool testWaterNoFoam = false;         // LIGHTING_TEST_WATER_NO_FOAM
        bool testWaterFlat = false;           // LIGHTING_TEST_WATER_FLAT
        bool testGlassTracedTwice = false;    // LIGHTING_TEST_GLASS_TRACED_TWICE (View > Debug > Measurements)
        // ReSTIR PT's path passes (new paths, both reuse passes) traced through a ray tracing pipeline
        // (lighting/PTPathsDxr.hlsl), each surface by its own shader's hit group: the default since
        // 2026-10-30 (decision 0004's option B in real time: 28% less on the author's laptop), where the GPU
        // and driver can make it. Off: the compute versions (View > Debug > Measurements > Bounce Light
        // Through Compute Shaders), as before. On a Mac the compute versions (kBounceLightPipeline).
        bool ptPipeline = kBounceLightPipeline;
        // The camera's pass (Primary rays, G-buffer) through a ray tracing pipeline (lighting/GBufferDxr.hlsl),
        // each surface by its own shader's hit group: the default since 2026-10-30 (5.28 to 4.0 ms on
        // the author's laptop), where the GPU and driver can make it. Off: the compute version (View > Debug >
        // Measurements > Camera's Pass Through a Compute Shader).
        bool gbufferPipeline = true;
        // Shader Execution Reordering in the pipelines' surface rays (LIGHTING_TEST_REORDER): the
        // default since 2026-10-30 (DirectX 12; on Vulkan bounce light's, where the driver can: VulkanRayReordering).
        // the author's RTX 4070 SUPER, terrain benchmark, DirectX 12, 2026-12-19: bounce light 3.13 ms, about 11 without. Off: View >
        // Debug > Measurements > Don't Reorder Rays.
        bool reorderRays = true;
        bool cameraNoReorder = true;    // the camera's rays not reordered (LIGHTING_TEST2_CAMERA_NO_REORDER), the default since 2026-12-16; off: Camera's Rays Reordered
        bool testLeavesStopBounces = false;   // View > Debug > Measurements (LIGHTING_TEST_LEAVES_STOP_BOUNCES)
        // Bounce light's first bounce from independent random numbers, as before 2026-11-06, instead
        // of evenly spread ones (LIGHTING_PT_EVEN_FIRST, used while bounce reuse is off): View > Debug >
        // Measurements > Random First Bounces, --test-pt-random-first.
        bool testRandomFirstBounce = false;
        bool lightsInMirrors = false;         // View > Debug > Lights Seen in Mirrors (LIGHTING_TEST_LIGHTS_IN_MIRRORS)
        bool testNoSmokeInMirrors = false;    // View > Debug > Measurements > Particles Not in Mirrors (LIGHTING_TEST_NO_SMOKE_IN_MIRRORS)
        // The reflection layer's mirror rays meeting the water, as before 2026-11-10 (normally they pass
        // through it): View > Debug > Measurements > Reflections See the Water (LIGHTING_TEST_REFLECTION_SEES_WATER).
        bool testReflectionSeesWater = false;
        // The reflection layer's mirror rays split (2026-11-10: 6.1 ms over the open sea): not
        // traced (LIGHTING_TEST_LAYER_NO_TRACE), the sky plain (LIGHTING_TEST_LAYER_PLAIN_SKY).
        bool testLayerNoTrace = false;
        bool testLayerPlainSky = false;
        bool testWaterEven = false;   // LIGHTING_TEST2_WATER_EVEN: the camera's waves read evenly, as before 2026-11-13
        bool testWaterSmooth2 = false;   // LIGHTING_TEST2_WATER_SMOOTH_2: a diagnostic, the sea's ripples over twice the footprint
        bool testMirrorFogFixed = false;   // LIGHTING_TEST2_MIRROR_FOG_FIXED: a mirror's fog lit at the same points every frame, as before 2026-11-13
        // The camera's pass, its direct light (2026-11-13: three rays a pixel there, the camera's, direct
        // light's BRDF ray and its first shadow ray): each a measurement.
        bool testNoSkyDetail = false;          // a measurement: the Sky shader's SkyDetail (stars) not run
        bool testNoSurfaceEffect = false;      // a measurement: the scene's Surface Effect not run (surfaces as their own shaders leave them)
        bool testNoPostShader = false;        // a measurement: the project's Post Shader not run (the picture as the engine's effects leave it)
        bool testNoVolumes = false;           // a measurement: no Volume filled, lit or drawn (decision 0025, step 2)
        bool testNoVolumeShadows = false;     // and only their shadows on surfaces left out
        bool testNoFogShader = false;         // a measurement: the Fog's own Shader not run (the even fog; decision 0025)
        bool testNoComputePasses = false;     // a measurement: the project's Compute Passes not run (what they made stays as it was)
        bool testNoUiTextures = false;        // a measurement: no Screen drawn into a texture (the textures' own pictures show)
        bool testNoDecals = false;            // a measurement: no decals drawn (the shaders told there are none)
        bool testCameraAllSolid = false;      // LIGHTING_TEST2_CAMERA_ALL_SOLID: a measurement, no any-hit shader for the camera's rays
        bool testCameraLean = false;          // a measurement: the camera's pass only traces the camera's ray and runs the material (RayGenLean); wrong picture
        bool testCameraPicksLight = false;    // as before 2026-12-16: the camera's pass picks each pixel's light itself (RayGen), no pass of its own
        bool testFirstGlassEnds = false;      // LIGHTING_TEST2_FIRST_GLASS_ENDS: a measurement, the first water or glass ends the pixel as sky
        bool testNoContactLook = false;       // LIGHTING_TEST2_NO_CONTACT_LOOK: a measurement, no look for ground touching water going in
        bool testNoLampsFirstGlass = false;   // LIGHTING_TEST2_NO_LAMPS_FIRST_GLASS, _LATER_GLASS, _TURNED_BACK: measurements, which of glass's
        bool testNoLampsLaterGlass = false;   // reflections shows the lamps smaller than a pixel that speckle
        bool testNoLampsTurnedBack = false;
        bool testNothingPastGlass = false;    // LIGHTING_TEST2_NOTHING_PAST_GLASS: a measurement, the view not followed through water and glass
        bool testSkyStill = false;            // LIGHTING_TEST2_SKY_STILL: no-surface pixels' motion zero, as before 2026-12-13
        bool testFrostNotBlurred = false;     // frosted glass's blur not run: what it would blur, to look at (LightingPass.cpp's frost)
        bool testFrostReflectionWithGlass = false;   // LIGHTING_TEST2_FROST_REFLECTION_WITH_GLASS: frosted glass's reflection blurred with what's seen through it, as before 2026-12-20
        bool testFrostReadsEdges = false;     // LIGHTING_TEST2_FROST_READS_EDGES: frosted glass's blur reads the glass's edge pixels too, as before 2026-12-20
        // The scene has skin (decision 0027): its diffuse light has a pass of its own (SkinLight.hlsl). testSkinPlain,
        // a measurement: that pass not run, skin drawn as the plain surface the other passes light.
        bool skin = false;
        bool testSkinPlain = false;
        // And hair (decision 0029): all its light has a pass of its own (HairLight.hlsl). testHairPlain: not run;
        // testHairFew: its light followed through 4 strands instead of 20.
        bool hair = false;
        bool testHairPlain = false;
        bool testHairFew = false;
        bool waitForOwnPasses = false;   // (headless: the first frame with skin or hair waits for its shader)
        bool testFrostEachFrame = false;      // LIGHTING_TEST2_FROST_EACH_FRAME: frosted glass's width from each frame alone, as before 2026-12-13
        // The training-data capture's targets (src/capture/Capture.cpp): the camera's jitter within a
        // pixel even with no DLSS-RR, so frames added up are anti-aliased.
        bool captureJitter = false;
        // Light Picking (docs/plans/nvidia-optional.md step 2; LightTree.h's LIGHT_PICKING_*): how each pixel's
        // candidate lights are picked. 1, from the power table: the default; 2, from the light tree. How many
        // candidates from the light list are drawn per pixel: the game's Light Picking (GameGraphics.h), unless
        // lightCandidates (a measurement's, --light-candidates) says another number (0: it doesn't).
        uint32_t lightPicking = 1;
        uint32_t lightSamples = 8;
        uint32_t lightCandidates = 0;
        bool testDiNoBrdfRay = false;          // no BRDF ray at all (sharp reflections of the sky and of glowing surfaces noisier)
        bool testDiBrdfEverywhere = false;     // LIGHTING_TEST2_DI_BRDF_EVERYWHERE: the BRDF ray from rough surfaces too, as before 2026-11-13
        bool testDiFirstRaysExact = false;     // LIGHTING_TEST2_DI_FIRST_RAYS_EXACT: those two rays ask the leaves' materials, as before 2026-11-13
        bool testDiFirstShadowRay = false;     // the light picked is checked for shadow by the pass that picks it too (it is always checked when shaded; off since 2026-12-16: the shading pass's ray says what stopped it, RayDenoiser's moving-caster rule)
        bool testFarFogEveryPixel = false;   // LIGHTING_TEST2_FAR_FOG_EVERY_PIXEL: the sky's far fog summed for every pixel, as before 2026-11-13
        bool testNoFarFog = false;   // LIGHTING_TEST2_NO_FAR_FOG: a measurement, the fog past Max Distance and its Sun Glow dark
        bool testCameraMicromaps = false;   // LIGHTING_TEST2_CAMERA_OMM_2_STATE: a measurement, the camera's rays settle leaf edges from the micromaps
        bool testWaterSmooth4 = false;   // LIGHTING_TEST2_WATER_SMOOTH_4: ... four times
        bool testLayerCandidateRays = false;   // LIGHTING_TEST_LAYER_CANDIDATE_RAYS: as before 2026-11-10
        bool testGlassSkyOnGlass = false;      // LIGHTING_TEST_GLASS_SKY_ON_GLASS: sky through any glass told to DLSS-RR as on it, as before 2026-11-11
        bool testFrostedSkyWidest = false;     // LIGHTING_TEST_FROSTED_SKY_WIDEST: as before 2026-11-12
        bool testMirrorWaterAtRandom = false;  // LIGHTING_TEST_MIRROR_WATER_AT_RANDOM: as before 2026-11-11
        bool testFogBehindGlassSunOnly = false; // LIGHTING_TEST_FOG_BEHIND_GLASS_SUN_ONLY: as before 2026-11-11
        bool testWindowKeepsMirror = false;    // LIGHTING_TEST_WINDOW_KEEPS_MIRROR: water behind a window never takes its reflection over, as before 2026-11-11
        bool testWaterDlssAsFloor = false;     // LIGHTING_TEST_WATER_DLSS_AS_FLOOR: DLSS-RR told the floor under water, as before 2026-11-11
        bool testWaterRawMirror = false;       // LIGHTING_TEST_WATER_RAW_MIRROR: the water's reflection unlifted, as before 2026-11-11
        bool testNoSmokeShadows = false;      // View > Debug > Measurements > No Smoke Shadows (LightingConstants.smokeShadows 0: P3b)
        bool testGlitterNoShadow = false;     // LIGHTING_TEST_GLITTER_NO_SHADOW
        bool testWaterHardEdge = false;        // LIGHTING_TEST2_WATER_HARD_EDGE: the swash's sheet keeps water's look to its edge, as before 2026-11-24
        bool testWaterFoamOverSwash = false;   // the shore's waves' breaking makes foam over the swash's water too, as before 2026-11-24
        bool testWaterShowFoam = false;       // LIGHTING_TEST_WATER_SHOW_FOAM (a view: foam green, whitewater red)
        bool testFogNoSkyLight = false;
        bool testFogSkySingleBounce = false;
        bool testFogLightHidden = false;   // the fog's grid lights the cells behind what the camera sees too (no tile depths), to compare
        bool testFogSkyPerRay = false;        // View > Debug > Measurements: the fog's sky light per ray, all round, as #392 (skyLight 3)  // View > Debug > Measurements: the fog's sky light as before 2026-11-13 (FogPassConstants::skyLight 2)       // View > Debug > Measurements: the fog's grid without the sky's light (FogPassConstants::skyLight)
        float exposure = 1.0f;
        // Lamps mirrored in glass past the first (shaders/lighting/GlassLimits.h): the most one shows in a frame, times the exposure
        // (1: about the brightest a lit white wall is; 0: no limit, the default: it hardly calmed them), and that as light for this
        // frame's exposure (Viewer sets it).
        float glassLampLimit = 0.0f;
        bool testLaterLampsInLayer = false;   // LIGHTING_TEST2_LATER_LAMPS_IN_LAYER: not denoised by a plugin, as before 2026-12-31
        float laterGlassLimit = 0.0f;
        nvrhi::ITexture* environment = nullptr;   // the sky's environment map (Viewer: SkyPass; SkyParameters.h); null: black
        uint32_t environmentVersion = 0;          // changes when the map is drawn again
        nvrhi::ITexture* environmentPdf = nullptr; // where it is bright (SkyPass::BrightnessTable): real time's sky light
        bool environmentLit = false;              // there is light in the sky (ReSTIR DI samples it)
        nvrhi::ITexture* environmentAverage = nullptr; // the sky's light averaged over every direction (1 x 1): the far fog's
        float verticalFovDegrees = 50.0f;
        uint32_t debugView = 0;         // DebugView (Options.h): real-time modes only
        bool primarySurfaceReplacement = true;   // real-time modes: see through mirrors (GBufferInitial.hlsl)
        shader::FogConstants fog = Zeroed<shader::FogConstants>();  // the scene's height fog (Viewer: the first Height Fog that is on)
        shader::SunConstants sun = Zeroed<shader::SunConstants>();  // the scene's sun (Viewer: the first Directional Light that is on)
        // Spray and mist over the surf (water R5; Viewer: SprayPass): drawn with the fog, real-time
        // modes only (not yet in the reference).
        bool sprayOn = false;
        donut::math::float3 sprayOrigin = { 0.f, 0.f, 0.f };
        // Lit particles (particles P2a; render/ParticlePass): the pool and this frame's chunks, for the
        // fog's grid to light the cells they're in (no chunks: none).
        nvrhi::IBuffer* particlePool = nullptr;
        nvrhi::IBuffer* particleChunks = nullptr;
        uint32_t particleChunkCount = 0;
        bool particleSmoke = false;   // soft particles among them (P3): smoke in the fog's grid
        donut::math::float3 particleSmokeOrigin = donut::math::float3(0.f);   // its volume (SmokeVolumeFor):
        uint32_t particleSmokeCells = 0;                                       // cells a side (FOG_SMOKE_CELLS)
        // Sharp particles in mirrors and through glass and water (P6): this frame's shapes
        // (ParticlePass::Shapes), over particlePool and particleChunks. Null: none this frame.
        nvrhi::rt::IAccelStruct* particleShapes = nullptr;
        // The scene's Volumes (decision 0025, step 2; render/VolumePass): how many, their boxes, their texture, their glow's and each
        // one's thickest cell; `volumesVersion` changes with what's in them. 0: none (the rest are then stand-ins).
        uint32_t volumeCount = 0;
        nvrhi::IBuffer* volumeBoxes = nullptr;
        nvrhi::ITexture* volumeShape = nullptr;
        nvrhi::ITexture* volumeGlow = nullptr;
        nvrhi::IBuffer* volumeMost = nullptr;
        uint64_t volumesVersion = 0;
        // The Reference renderer's smoke (P5d): the smoke's volume (FogPass::FillSmoke, over
        // particleSmokeOrigin, Cells and Cell) and its thickest cell (FogPass::SmokeMost). Null: none.
        nvrhi::ITexture* smokeVolume = nullptr;
        nvrhi::IBuffer* smokeMost = nullptr;
        donut::math::float3 particleSmokeCell = donut::math::float3(0.f);     // and their size along x, y, z
        std::vector<shader::TriangleLight> localLights;   // the scene's Point and Spot lights (Viewer: SceneLights)
        std::vector<uint64_t> localLightEntities;         // their entities, in the same order
        // Each one's part of its entity, for matching lights between lists (LightRemap.h); empty, or
        // shorter: a Point Light's or Spot Light's own. Particle lights (P2b) number theirs.
        std::vector<uint32_t> localLightParts;
        // Glows as lights: the last of `localLights` are placeholders written each frame on the GPU, given the light buffer
        // and their first light's number: the particles' (P2b, ParticlePass::WriteLights), then the Volumes' (decision 0025,
        // VolumePass::WriteLights), in this order. The power table is made again after.
        struct GlowLights
        {
            const char* row = "";   // its row in Stats
            uint32_t count = 0;
            std::function<void(nvrhi::ICommandList*, nvrhi::IBuffer*, uint32_t)> write;
        };
        std::vector<GlowLights> glowLights;
        bool dlssRR = false;            // real-time modes, denoiser on: the DLSS plugin's Ray Reconstruction instead of RayDenoiser (when it can run)
        bool rayDenoiser = false;       // real-time modes, denoiser on: RayDenoiser instead (when it can run; raydenoiser-engine)
        bool rayDenoiserTrust = false;  // RayDenoiser: show where its history is trusted instead of the picture
        uint64_t rayDenoiserTests = 0;  // (bits 32 on: the moving-caster rule's settings, RayDenoiserTemporal::SetTests; 40 to 42: the network's kernel, 43 and 44: the light coupling, RayDenoiserStage::SetTests) RayDenoiser's checks: 1 no history, 2 no memory, 4 the exposure frozen, 16 plain depth test, 32768 the hand-built keep
        float rayDenoiserHold = 0.f;    // RayDenoiser's check: a fixed share of the history kept after the network
        float rayDenoiserUpscaleHistory = 16.f;   // RayDenoiser's enlarging below Native: its history counts as at most this many frames
        bool rayDenoiserEnlargePicture = true;   // a network trained on the jittered samples hands the enlarging its blended picture (off: its estimate, which flickers; 2026-12-06)
        float rayDenoiserSharpening = 1.f;        // FSR 3.1's own sharpening, 0 to 1 (0: off; 1 the default: 2026-12-06)
        uint32_t rayDenoiserJitterCheck = 0;   // check: 1 the enlarging told there's no jitter (as for a centred network), 2 FSR's jitter flipped   // check: a network trained on the jittered samples hands the enlarging its blended picture, not its estimate
        uint32_t rayDenoiserEnlarger = 1;   // RayDenoiser's enlarging below Native: 0 its own, 1 AMD FSR 3.1 (the default where it runs: 2026-12-06)
        // RayDenoiser: its history's age held to this many frames (32: off); 25 because above it net7mse locks worms into
        // dim floors (2026-12-05).
        float rayDenoiserAgeCap = 25.f;
        bool rayTracingPipeline = true;  // reference: the ray tracing pipeline (PathTraceDxr.hlsl), when it can run (the default since 2026-10-30)
    };

    struct CameraState
    {
        donut::math::float3 position;
        donut::math::float3 forward;
        donut::math::float3 up;
    };

    class GpuMemoryTally;
    class PathTracePass
    {
    public:
        // Its images and buffers on the graphics card (the Stats panel's Memory: stats/GpuMemoryTally.h).
        void TallyMemory(GpuMemoryTally& tally) const;
        PathTracePass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory,
            nvrhi::IBindingLayout* bindlessLayout);

        // The compute version (PathTrace.hlsl): made only when wanted (the ray tracing pipeline can't be
        // made, or View > Debug > Measurements > Reference Through a Compute Shader), not at startup.
        bool CreatePipeline();
        void DropComputePipeline() { m_pipeline = nullptr; m_shader = nullptr; }
        // Both versions let go (new shaders compiled: made again when the reference is next wanted).
        void DropPipelines() { DropComputePipeline(); m_rtPipeline = nullptr; m_rtShaderTable = nullptr; m_rtSurfaceShaders = 0; }
        [[nodiscard]] bool HasComputePipeline() const { return m_pipeline != nullptr; }

        // The ray tracing pipeline version (PathTraceDxr.hlsl), with a hit group per surface shader
        // (`surfaceShaders`: how many the compiled shaders hold). False where the GPU or its driver
        // has no ray tracing pipelines, or the shader didn't load: the compute version is used then.
        bool CreateRayTracingPipeline(uint32_t surfaceShaders);
        // Whether PathTraceDxr is a project's compile, apart (a base and a library per surface shader:
        // PipelineLibraries); else the engine's own, whole. For the next CreateRayTracingPipeline.
        void SetHitsApart(bool apart) { m_hitsApart = apart; }
        // The pipeline made with `factory`'s shaders, not taken (another thread may make it: Viewer's
        // background loading after a compile); then offered, and taken by the next
        // CreateRayTracingPipeline if made for the same shaders.
        PreparedPipeline PrepareRayTracingPipeline(donut::engine::ShaderFactory& factory, uint32_t surfaceShaders, bool apart) const;
        void OfferRayTracingPipeline(PreparedPipeline prepared) { m_offeredRt = std::move(prepared); }
        [[nodiscard]] bool RayTracingPipelineAvailable() const { return m_rtPipeline != nullptr; }
        // Each Donut geometry's surface shader, by its global geometry index: the shader table's
        // hit groups (a TLAS instance's offset into it is its mesh's first geometry). Call after
        // every upload.
        void SetGeometryShaders(const std::vector<uint32_t>& shaderOfGeometry);

        // (Re)creates the accumulation and output textures. Resets accumulation.
        void Resize(uint32_t width, uint32_t height);

        // Forgets accumulated frames (call when the camera or scene changes).
        void ResetAccumulation()
        {
            if (!m_keepAdding)
                m_accumulatedFrames = 0;
        }

        // Filming a moment held still (Viewer): the picture goes on adding up whatever is redrawn round it (clouds settling would start
        // it over again and again). Only another size, or the scene's buffers replaced, still starts it over.
        void KeepAdding(bool on) { m_keepAdding = on; }

        // One pixel in step x step traced a frame (1, 2, 4, 8 or 16: render/ReferencePacing.h decides); a
        // new step goes on with the picture.
        void SetStep(uint32_t step)
        {
            step = step >= 16 ? 16 : step >= 8 ? 8 : step >= 4 ? 4 : step >= 2 ? 2 : 1;
            m_step = step;   // (each pixel counts its own samples: the picture goes on)
        }

        // Forgets the bound scene buffers; call when the scene's buffers are replaced (re-import).
        // (Comparing buffer pointers isn't enough: a new buffer can reuse a freed one's address.)
        void InvalidateBindings() { m_bindingSet = nullptr; m_rtBindingSet = nullptr; m_boundTlas = nullptr; m_boundInstances = nullptr; m_boundLights = nullptr; m_accumulatedFrames = 0; }

        // `lights`: the light list (LightingPass::UpdateLights; may be null), which paths scattered in
        // the fog sample directly (step F3), picked by power from `lightPower` (LightPick.h).
        void Render(nvrhi::ICommandList* commandList, const donut::engine::Scene& scene,
            const GpuScene& gpuScene, const CameraState& camera, const PathTraceSettings& settings,
            uint32_t frameIndex, nvrhi::IBuffer* lights, nvrhi::IBuffer* lightPower, uint32_t lightCount, uint32_t localLightCount = 0);

        // The running mean, linear light: render/PostPass.h makes it the picture (as ReSTIR's).
        [[nodiscard]] nvrhi::ITexture* GetOutput() const { return m_accumulation; }
        [[nodiscard]] uint32_t GetAccumulatedFrames() const { return m_accumulatedFrames; }

    private:
        nvrhi::DeviceHandle m_device;
        std::shared_ptr<donut::engine::ShaderFactory> m_shaderFactory;
        nvrhi::BindingLayoutHandle m_bindlessLayout;

        nvrhi::ShaderHandle m_shader;
        nvrhi::BindingLayoutHandle m_bindingLayout;
        nvrhi::ComputePipelineHandle m_pipeline;
        std::vector<uint32_t> m_geometryShaders;   // each geometry's surface shader (SetGeometryShaders)
        nvrhi::SamplerHandle m_sampler;

        // The ray tracing pipeline version.
        PipelineLibraries m_rtLibraries;   // PathTraceDxr's (whole, or apart: SetHitsApart)
        bool m_hitsApart = false;
        PreparedPipeline m_offeredRt;
        nvrhi::BindingLayoutHandle m_rtBindingLayout;
        nvrhi::rt::PipelineHandle m_rtPipeline;
        nvrhi::rt::ShaderTableHandle m_rtShaderTable;
        nvrhi::BindingSetHandle m_rtBindingSet;
        uint32_t m_rtSurfaceShaders = 0;
        bool m_lastUsedPipeline = false;

        uint32_t m_step = 1;
        nvrhi::TextureHandle m_accumulation;
        nvrhi::TextureHandle m_output;
        nvrhi::BindingSetHandle m_bindingSet;
        nvrhi::rt::IAccelStruct* m_boundTlas = nullptr;
        const nvrhi::IBuffer* m_boundInstances = nullptr;
        const nvrhi::IBuffer* m_boundLights = nullptr;
        const nvrhi::IBuffer* m_boundLightPower = nullptr;
        nvrhi::BufferHandle m_noLightPower;   // its power table (one zero)
        nvrhi::TextureHandle m_noEnvironment; // a black sky, when there is none
        nvrhi::SamplerHandle m_skySampler;    // its map: wraps around, clamps at the poles
        bool m_noEnvironmentCleared = false;
        const nvrhi::ITexture* m_boundEnvironment = nullptr;
        uint32_t m_lastEnvironmentVersion = 0;
        nvrhi::BufferHandle m_fogConstants;
        nvrhi::BufferHandle m_noLights;     // bound when there is no light list (one empty light)
        shader::FogConstants m_lastFog = Zeroed<shader::FogConstants>();
        shader::SunConstants m_lastSun = Zeroed<shader::SunConstants>();
        std::vector<shader::TriangleLight> m_lastLocalLights;
        uint32_t m_lastLightCount = 0;
        // Sharp particles (P5d): their shapes, pool and chunk list as bound (stand-ins when there are
        // none: the scene's TLAS, never traced then, and one empty particle and chunk).
        const nvrhi::rt::IAccelStruct* m_boundParticleShapes = nullptr;
        const nvrhi::IBuffer* m_boundParticlePool = nullptr;
        const nvrhi::IBuffer* m_boundParticleChunks = nullptr;
        nvrhi::BufferHandle m_noParticles;
        nvrhi::BufferHandle m_noParticleChunks;
        bool m_lastParticles = false;
        // Smoke (P5d): as bound, and as last traced (a change starts the picture over).
        const nvrhi::ITexture* m_boundSmokeVolume = nullptr;
        const nvrhi::IBuffer* m_boundSmokeMost = nullptr;
        const nvrhi::ITexture* m_boundVolumeShape = nullptr;   // (the Volumes': decision 0025, step 2)
        const nvrhi::ITexture* m_boundVolumeGlow = nullptr;
        nvrhi::BufferHandle m_noVolumeBoxes;
        uint64_t m_lastVolumesVersion = 0;
        nvrhi::TextureHandle m_noSmoke;
        nvrhi::SamplerHandle m_smokeSampler;
        bool m_lastSmoke = false;
        donut::math::float3 m_lastSmokeOrigin = donut::math::float3(0.f);
        donut::math::float3 m_lastSmokeCell = donut::math::float3(0.f);

        uint32_t m_width = 0;
        uint32_t m_height = 0;
        bool m_keepAdding = false;   // KeepAdding
        uint32_t m_accumulatedFrames = 0;
    };
}
