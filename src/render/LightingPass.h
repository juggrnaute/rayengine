// RayEngine - real-time lighting: direct light from a light each pixel picks, and bounce light from paths
// traced each frame.
//
// Passes per frame:
//   PrepareLights (only when the scene's lights change): every emissive triangle becomes a light.
//   GBufferInitial (or its ray tracing pipeline): primary rays, G-buffer, motion vectors, each pixel's light
//     picked (OwnLights.hlsli).
//   DirectShade: the final shadow ray, direct light written.
//   The reflection layer (ReflectionLayer.hlsl): for surfaces with a mirror lobe, the surface the
//     mirror sees (Build), lit the same way with a choice of its own; added in (Combine) after bounce light.
//   Bounce light (skipped when indirect light is off): PTInitialSampling (or its ray tracing pipeline): new
//     paths for each pixel, their light written as they are traced (BounceLight.hlsli).
//   With DLSS Ray Reconstruction (docs/plans/dlss-rr.md): DlssInputs puts the light back
//     together and writes its guides, then Streamline runs it. Or RayDenoiser, after the composite.
//   Fog, then Composite: emission + diffuse + specular (or DLSS-RR's image), fog, tone mapped.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <chrono>
#include <functional>
#include <future>
#include <cstdint>
#include "render/Zeroed.h"
#include <memory>
#include <nvrhi/nvrhi.h>
#include <string>
#include <utility>
#include <vector>
#include "render/LightRemap.h"
#include "render/LightSlots.h"

#include "LightingParameters.h"
#include "render/PathTracePass.h"   // PathTraceSettings, CameraState
#include "render/PipelineLibraries.h"
#include "render/FogPass.h"
#include "render/DenoiserPlugin.h"
#include "stats/Profiler.h"

namespace donut::engine { class ShaderFactory; class Scene; }
namespace ray { class GpuScene; class MeshLibrary; class RayDenoiserStage; }

namespace ray
{
    class GpuMemoryTally;
    class LightingPass
    {
    public:
        // Its images and buffers on the graphics card (the Stats panel's Memory: stats/GpuMemoryTally.h).
        void TallyMemory(GpuMemoryTally& tally) const;
        LightingPass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory,
            nvrhi::IBindingLayout* bindlessLayout);
        ~LightingPass();
        // The froxel fog (its debug readouts; AfterSubmit once the frame's commands are executed).
        [[nodiscard]] FogPass* Fog() const { return m_fog.get(); }
        // Whether the fog's grid was lit in the last Render (its light then readable: lit particles, P2a).
        [[nodiscard]] bool FogLit() const { return m_fogLit; }

        bool CreatePipelines();

        // (Re)creates the screen-sized resources. Clears history. Everything is
        // worked out at `width` x `height` (the render size); with DLSS-RR rendering smaller (R4,
        // Edit > Graphics Settings > Resolution), its output, the composite and GetOutput are at the output
        // size (0: the same).
        void Resize(uint32_t width, uint32_t height, uint32_t outputWidth = 0, uint32_t outputHeight = 0);

        // Rebuilds the light list on the next Render (call after the scene's emitters change).
        void InvalidateLights() { m_lightsDirty = true; }
        // The passes made again from the shader files (after a project's shaders were compiled).
        bool ReloadShaders();
        // Bounce light's path pass through a ray tracing pipeline (PathTraceSettings::ptPipeline):
        // made on first use (it takes a while: the Console says how long), for `surfaceShaders` shaders;
        // false where the GPU or driver can't. Each geometry's surface shader picks its hit group.
        bool MakePathPipeline(uint32_t surfaceShaders);
        // Whether the pipelines' shaders are a project's compile, apart (a base and a library per surface
        // shader: PipelineLibraries); else the engine's own, whole. Takes effect as they're made again.
        void SetHitsApart(bool apart) { m_hitsApart = apart; }
        // The pipelines made with `factory`'s shaders, not taken (another thread may make them: Viewer's
        // background loading after a compile); then offered, and taken by the next MakePathPipeline /
        // MakeCameraPipeline if made for the same shaders.
        PreparedPipeline PreparePathPipeline(donut::engine::ShaderFactory& factory, uint32_t surfaceShaders, bool apart) const;
        // The camera's pass holds RayGenSplit and RayGenLights; the measurements' entry points only while their switch
        // is on (2026-12-16: each is a whole copy of the camera's pass for the driver to build, on every save of a
        // shader): `extras`, these bits. Turning one on makes the pipeline again (a moment).
        static constexpr uint32_t kCameraPicksLight = 1u;   // RayGen: Camera's Pass Picks Lights Itself
        static constexpr uint32_t kCameraLean = 2u;         // RayGenLean: Camera Ray and Material Only
        PreparedPipeline PrepareCameraPipeline(donut::engine::ShaderFactory& factory, uint32_t surfaceShaders, bool apart,
            uint32_t extras = 0) const;
        void OfferPathPipeline(PreparedPipeline prepared) { m_offeredPath = std::move(prepared); }
        void OfferCameraPipeline(PreparedPipeline prepared) { m_offeredCamera = std::move(prepared); }
        [[nodiscard]] bool PathPipelineReady() const
        {
            return m_ptRtPipeline && m_ptRtTables[0];
        }
        void SetGeometryShaders(const std::vector<uint32_t>& shaderOfGeometry);
        // The camera's pass (Primary rays, G-buffer) through a ray tracing pipeline
        // (PathTraceSettings::gbufferPipeline, GBufferDxr.hlsl): made on first use, as the above.
        bool MakeCameraPipeline(uint32_t surfaceShaders);
        // The extras the settings want (above).
        [[nodiscard]] static uint32_t CameraExtras(const PathTraceSettings& settings)
        {
            return (settings.testCameraPicksLight ? kCameraPicksLight : 0u) | (settings.testCameraLean ? kCameraLean : 0u);
        }
        // The compute versions of the camera's pass (`camera`) and of the bounce light's three path
        // passes (`paths`): made only when wanted (a measurement switch, or a GPU without the ray
        // tracing pipelines), not at startup (2026-11-01: a game's first start, and every reload of a
        // project's shaders, made them for nothing). Dropped with the other passes on ReloadShaders.
        bool MakeComputeVersions(bool camera, bool paths);
        [[nodiscard]] bool CameraPipelineReady() const { return m_gbufferRtPipeline && (m_gbufferRtTable || m_gbufferRtSplitTable); }
        // The same lights give off different light (a material's emission edited): their radiance is
        // worked out again on the next Render, keeping the list and history.
        void RefreshLightRadiance() { m_lightRadianceDirty = true; }

        // Whether DLSS-RR can denoise (available and its inputs pass compiled): rendering smaller (R4)
        // only makes sense then.
        [[nodiscard]] bool DlssReady() const { return m_dlss && m_dlss->Available() && m_dlssInputsPipeline; }

        // Forgets temporal history (e.g. after a camera cut).
        void ResetHistory() { m_historyDirty = true; }

        // Where to report per-pass timings (the stats panel); none by default.
        void SetProfiler(Profiler* profiler) { m_profiler = profiler; }

        // DLSS Ray Reconstruction, when it can run here. Used when the settings
        // ask for it and the denoiser is on.
        void SetDlss(DenoiserPlugin* dlss) { m_dlss = dlss; }
        // RayDenoiser (docs/plans/raydenoiser-engine.md): run over the output when PathTraceSettings::rayDenoiser asks and
        // the render size is the output size. Not owned.
        void SetRayDenoiser(RayDenoiserStage* stage) { m_rayDenoiser = stage; }

        // Forgets the bound scene buffers and the light list; call when the scene's buffers are
        // replaced (re-import). A new buffer can reuse a freed one's address, so pointer checks
        // alone can't be trusted then.
        void InvalidateBindings()
        {
            m_bindingSets[0] = m_bindingSets[1] = nullptr;
            m_boundTlas = nullptr;
            m_boundInstances = nullptr;
            m_lightsDirty = true;
            if (m_fog)
                m_fog->InvalidateBindings();
            m_historyDirty = true;
        }

        void Render(nvrhi::ICommandList* commandList, const donut::engine::Scene& scene,
            const GpuScene& gpuScene, const MeshLibrary& meshes, const CameraState& camera,
            const PathTraceSettings& settings, uint32_t frameIndex, bool enableIndirect, bool enableDenoiser);

        // Brings the light list (every emissive triangle, then the Point and Spot lights in
        // `settings`: lights and sky L2) up to date with the scene. Render does it; the reference path
        // tracer calls it too, for its fog's light sampling (step F3) and its point lights.
        void UpdateLights(nvrhi::ICommandList* commandList, const donut::engine::Scene& scene, const GpuScene& gpuScene,
            const MeshLibrary& meshes, const PathTraceSettings& settings);

        // The image as linear light (alpha 0: a debug view's own values): render/PostPass.h makes it the picture.
        [[nodiscard]] nvrhi::ITexture* GetOutput() const { return m_output; }
        // Each pixel's distance along the view, metres (at the render size; the sky far beyond): depth of field's.
        [[nodiscard]] nvrhi::ITexture* GetViewZ() const { return m_viewZ; }
        // Called each frame with the picture a denoiser is about to be handed, linear (the noise meter's: NoiseMeter.h). Null: not.
        void SetOnNoisyPicture(std::function<void(nvrhi::ICommandList*, nvrhi::ITexture*)> call) { m_onNoisyPicture = std::move(call); }
        // The noisy diffuse light, over the surfaces' reflectance, before any denoiser (the noise meter's too).
        [[nodiscard]] nvrhi::ITexture* GetNoisyDiffuse() const { return m_diffuseLighting; }
        // Changes when the view, the sun or a setting the light is made by does (this frame's from before that call).
        [[nodiscard]] uint64_t LightKey() const { return m_lightKey; }
        // The last frame rendered's G-buffer positions (xyz: the surface each pixel shows, where it
        // really is, in a mirror too; w its apparent depth): with GetViewZ, where a mirror is.
        [[nodiscard]] nvrhi::ITexture* GetGBufferPosition() const { return m_gbuffers[1 - m_parity].position; }
        // And its normal (length 1 + the lift) and roughness: a project's compute passes read both (decision 0024).
        [[nodiscard]] nvrhi::ITexture* GetGBufferNormal() const { return m_gbuffers[1 - m_parity].normal; }
        // Where a mirror shows the sky: the way out, and how far along the pixel's ray the mirror is (w).
        [[nodiscard]] nvrhi::ITexture* GetSkyRay() const { return m_skyRay; }
        // What the camera's pass saw itself (emission, sky, what's seen in mirrors and through water,
        // the sun's glitter on water) and the part of it that water and glass in front reflect: Find
        // Bad Pixels looks at both (2026-10-28, the laptop's cyan sun glitter).
        [[nodiscard]] nvrhi::ITexture* GetCameraLight() const { return m_lighting; }
        [[nodiscard]] nvrhi::ITexture* GetGlassReflection() const { return m_glassReflection; }
        // The training-data capture (src/capture/Capture.cpp; docs/capture.md lists them): this frame's
        // images as a denoiser receives them, each named. DLSS-RR's own inputs only while it runs.
        [[nodiscard]] std::vector<std::pair<std::string, nvrhi::ITexture*>> CaptureImages() const;
        [[nodiscard]] donut::math::float2 LastJitter() const { return m_lastJitter; }
        [[nodiscard]] donut::math::uint2 RenderSize() const { return { m_width, m_height }; }
        [[nodiscard]] donut::math::uint2 OutputSize() const { return { m_outputWidth, m_outputHeight }; }
        [[nodiscard]] uint32_t GetLightCount() const { return m_lightCount; }
        // The Point and Spot lights: the last this many of the light list (LocalLights.h).
        [[nodiscard]] uint32_t GetLocalLightCount() const { return uint32_t(m_localLights.size()); }
        [[nodiscard]] nvrhi::IBuffer* LightBuffer() const { return m_lightBuffer; }
        // The light list's power table, for picking lights by power (LightPick.h); the fog uses it.
        [[nodiscard]] nvrhi::IBuffer* LightPowerTable() const { return m_lightCdf; }

    private:
        bool CreateShaderPipelines();
        struct GBuffer
        {
            nvrhi::TextureHandle position;
            nvrhi::TextureHandle normal;
            nvrhi::TextureHandle diffuse;
            nvrhi::TextureHandle specular;
        };

        void PrepareLights(nvrhi::ICommandList* commandList, const donut::engine::Scene& scene, const GpuScene& gpuScene,
            const MeshLibrary& meshes);
        void DispatchLightPreparation(nvrhi::ICommandList* commandList, const donut::engine::Scene& scene);
        void CreateBindingSets(const donut::engine::Scene& scene, const GpuScene& gpuScene);
        [[nodiscard]] shader::CameraConstants MakeCamera(const CameraState& camera, float verticalFovDegrees) const;

        nvrhi::DeviceHandle m_device;
        std::shared_ptr<donut::engine::ShaderFactory> m_shaderFactory;
        nvrhi::BindingLayoutHandle m_bindlessLayout;
        nvrhi::SamplerHandle m_sampler;

        // Light preparation
        nvrhi::BindingLayoutHandle m_prepareLayout;
        nvrhi::ComputePipelineHandle m_preparePipeline;
        nvrhi::BindingLayoutHandle m_powerLayout;
        nvrhi::ComputePipelineHandle m_powerPipeline;
        nvrhi::BindingSetHandle m_powerSet;
        nvrhi::TextureHandle m_noEnvironment;   // a black sky, when there is none
        nvrhi::ITexture* m_environment = nullptr;   // the sky's environment map bound (SkyPass), or m_noEnvironment
        nvrhi::SamplerHandle m_skySampler;           // wraps around, clamps at the poles
        nvrhi::TextureHandle m_noEnvironmentPdf;    // ... and its brightness table
        nvrhi::ITexture* m_environmentPdf = nullptr;
        nvrhi::ITexture* m_environmentAverage = nullptr;   // the sky's average (1 x 1), or m_noEnvironment
        nvrhi::ComputePipelineHandle m_fogReflectionPipeline;
        nvrhi::ComputePipelineHandle m_fogFarWeightsPipeline;   // the far fog's sun sums for the sky, at a few points (FogFarWeights.hlsl)
        nvrhi::TextureHandle m_fogFarWeights;
        nvrhi::TextureHandle m_glassReflection;      // what glass and water in front reflect (u_GlassReflection): DLSS-RR's transparency layer
        nvrhi::TextureHandle m_frostHistory;         // frosted glass's width over the frames a still camera holds (u_FrostHistory)
        nvrhi::TextureHandle m_frostSun;             // the sun through frosted glass, as its glow (u_FrostSun)
        nvrhi::TextureHandle m_mirrorWater;          // water seen in a mirror: its real place and way (u_MirrorWater)
        nvrhi::TextureHandle m_glassMirror;          // the first glass or water the camera meets: its mirror for the reflection layer (u_GlassMirror)
        nvrhi::TextureHandle m_skyRay;               // the sky seen in mirrors and through glass (u_SkyRay)  // the fog in glossy reflections (FogReflection.hlsl)
        bool m_noEnvironmentCleared = false;
        nvrhi::BufferHandle m_lightCdf;     // the lights' running power totals (LightPick.h)
        // The light tree (research, docs/plans/nvidia-optional.md step 2; shaders/LightTree.h): its
        // nodes, built on the GPU from the light list (LightTreeBuild.hlsl) only while Light Picking
        // is the tree; the slot table (render/LightSlots.h), made with the light list.
        nvrhi::BufferHandle m_lightTreeNodes;
        nvrhi::BufferHandle m_lightTreeSlots;
        nvrhi::BindingLayoutHandle m_lightTreeLayout;
        nvrhi::ComputePipelineHandle m_lightTreeLeavesPipeline;
        nvrhi::ComputePipelineHandle m_lightTreeLevelsPipeline;
        nvrhi::BindingSetHandle m_lightTreeSet;
        std::vector<LightGroup> m_lightGroups;      // the emissive geometries' triangles, by instance (the slots' groups)
        std::vector<uint32_t> m_lightGroupInstances;    // (each group's instance: where it is)
        uint64_t m_lightPowerVersion = 1;           // counts each time the lights' places or powers were written
        uint64_t m_lightTreeVersion = 0;            // the count the tree was last built at
        bool m_lightTreeWanted = false;             // Light Picking is the tree this frame
        bool m_lightTreeFull = false;               // its buffers are at their real size (one empty node otherwise)
        nvrhi::BufferHandle m_taskBuffer;
        nvrhi::BufferHandle m_lightBuffer;
        nvrhi::BufferHandle m_geometryInstanceToLight;
        // Translating last frame's light numbers after the light list is rebuilt, so the history
        // is kept (render/LightRemap.h): this list's ranges, and the table for the frame after.
        std::vector<LightRange> m_lightRanges;
        nvrhi::BufferHandle m_lightRemap;
        bool m_lightsRemapped = false;          // this frame translates (set by PrepareLights)
        uint32_t m_previousLightCount = 0;
        nvrhi::BindingSetHandle m_prepareSet;
        uint32_t m_prepareTaskCount = 0;
        uint32_t m_lightCount = 0;
        uint32_t m_triangleLightCount = 0;                      // the emissive triangles: the first part of the list
        std::vector<shader::TriangleLight> m_localLights;       // the Point and Spot lights: the rest (as last written)
        std::vector<uint64_t> m_localLightEntities;             // their entities: a change in the set rebuilds the list
        std::vector<uint32_t> m_localLightParts;                // (PathTraceSettings::localLightParts)
        bool m_lightsDirty = true;

        // Resampling passes
        nvrhi::BindingLayoutHandle m_layout;
        nvrhi::ComputePipelineHandle m_gbufferPipeline;
        nvrhi::ComputePipelineHandle m_ptInitialPipeline;
        PipelineLibraries m_ptRtLibraries;                  // PTPathsDxr.hlsl (made on first use)
        bool m_ptRtApart = false;
        nvrhi::rt::PipelineHandle m_ptRtPipeline;
        nvrhi::rt::ShaderTableHandle m_ptRtTables[1];      // new paths
        uint32_t m_ptRtShaders = 0;                        // the surface shaders it has hit groups for
        PipelineLibraries m_gbufferRtLibraries;              // GBufferDxr.hlsl (made on first use)
        bool m_gbufferRtApart = false;
        uint32_t m_gbufferRtExtras = 0;     // the extras the camera's pipeline was made with
        uint32_t m_cameraExtras = 0;        // the extras wanted (Render: from the settings)
        bool m_hitsApart = false;
        PreparedPipeline m_offeredPath;
        PreparedPipeline m_offeredCamera;
        nvrhi::rt::PipelineHandle m_gbufferRtPipeline;
        nvrhi::rt::ShaderTableHandle m_gbufferRtTable;
        nvrhi::rt::ShaderTableHandle m_gbufferRtLeanTable;   // RayGenLean's: the measurement Camera Ray and Material Only
        nvrhi::rt::ShaderTableHandle m_gbufferRtSplitTable;   // RayGenSplit's: the G-buffer, the light picked after it
        nvrhi::rt::ShaderTableHandle m_gbufferRtLightsTable;  // RayGenLights's: each pixel's light picked, from the G-buffer
        uint32_t m_gbufferRtShaders = 0;
        std::vector<uint32_t> m_shaderOfGeometry;          // each geometry's surface shader (for the table)
        nvrhi::ComputePipelineHandle m_compositePipeline;
        nvrhi::ComputePipelineHandle m_frostMaskPipeline;         // which pixels it reads (BlurMask)
        nvrhi::ComputePipelineHandle m_frostReflectAcrossPipeline, m_frostReflectDownPipeline;   // what the glass reflects, blurred on its own
        nvrhi::ComputePipelineHandle m_frostHorizontalPipeline;   // frosted glass's blur (S5c, FrostBlur.hlsl)
        nvrhi::ComputePipelineHandle m_frostVerticalPipeline;
        nvrhi::ComputePipelineHandle m_dlssInputsPipeline;
        // The reflection layer (sharp reflections step 2, shaders/lighting/ReflectionLayer.hlsl).
        nvrhi::ComputePipelineHandle m_layerBuildPipeline;
        nvrhi::ComputePipelineHandle m_directShadePipeline;        // DirectShade.hlsl: direct light from each pixel's chosen light
        nvrhi::ComputePipelineHandle m_layerDirectShadePipeline;
        // Skin's and hair's own light (SkinLight.hlsl, HairLight.hlsl), each made in the background from the first frame with some
        // in the scene (the graphics driver takes seconds or more over a pass that holds every surface shader); plain until
        // it's there.
        struct OwnPass
        {
            const char* name;     // "Skin", "Hair"
            const char* shader;
            nvrhi::ComputePipelineHandle pipeline;
            std::future<nvrhi::ComputePipelineHandle> making;
            std::vector<std::future<nvrhi::ComputePipelineHandle>> dropped;   // (old shaders' still being made: let finish, unused)
            std::chrono::steady_clock::time_point start;
            bool tried = false;
        };
        OwnPass m_skin{ "Skin", "rayengine/lighting/SkinLight.hlsl" };
        OwnPass m_hair{ "Hair", "rayengine/lighting/HairLight.hlsl" };
        bool OwnPassReady(OwnPass& pass, bool wait);
        void DropOwnPass(OwnPass& pass);
        nvrhi::ComputePipelineHandle m_layerCombinePipeline;
        nvrhi::BufferHandle m_constantBuffer;

        // Screen-sized resources. The G-buffer alternates between two copies, so the
        // previous frame's stays readable for temporal reuse.
        GBuffer m_gbuffers[2];
        // The reflection layer's: the surface each smooth pixel's mirror sees (alternating as the main one).
        GBuffer m_layerGbuffers[2];
        nvrhi::TextureHandle m_layerMotionVectors;
        nvrhi::TextureHandle m_layerSeen;      // what the mirror shows directly
        nvrhi::TextureHandle m_layerThrough;   // what's let through on the way, and how far
        nvrhi::TextureHandle m_layerLight;     // its direct light
        nvrhi::TextureHandle m_directChoice;   // each pixel's chosen light, on its way to DirectShade.hlsl (no reuse: OwnLights.hlsli)
        nvrhi::TextureHandle m_layerChoice;    // the reflection layer's
        nvrhi::TextureHandle m_diffuseFactor;  // the light factors (Composite.hlsl), for RayDenoiser's demod
        nvrhi::TextureHandle m_specularFactor;
        nvrhi::TextureHandle m_specularMotion;   // the reflections' motion (Composite.hlsl), for RayDenoiser's specular_history
        nvrhi::TextureHandle m_motionVectors;
        nvrhi::TextureHandle m_lighting;
        nvrhi::TextureHandle m_viewZ;
        bool m_fogLit = false;
        void DispatchLightPower(nvrhi::ICommandList* commandList, const donut::engine::Scene& scene);
        void CreateLightTree(nvrhi::ICommandList* commandList, const GpuScene& gpuScene);
        void WriteLightSlots(nvrhi::ICommandList* commandList, const GpuScene& gpuScene);
        void UpdateLightTree(nvrhi::ICommandList* commandList, const donut::engine::Scene& scene);
        [[nodiscard]] uint32_t LightPickingMode(const PathTraceSettings& settings) const;
        nvrhi::TextureHandle m_diffuseLighting;
        nvrhi::TextureHandle m_specularLighting;
        nvrhi::TextureHandle m_frost;              // blur width through frosted glass, pixels (S5c)
        nvrhi::TextureHandle m_compositeLinear;    // the composite's colour before tone mapping, frosted pixels only
        nvrhi::TextureHandle m_frostTemp;          // the blur across, before the blur down
        nvrhi::TextureHandle m_output;
        // DLSS Ray Reconstruction's inputs and output (shaders/lighting/Bridge.hlsli). 1 x 1 until
        // DLSS-RR is first used, then the screen's size (about 90 MB at 1080p).
        struct DlssImages
        {
            nvrhi::TextureHandle color, diffuseAlbedo, specularAlbedo, normalRoughness, depth, specularHitDistance, motionVectors, output,
                fogLayer, specularMotionVectors;
        } m_dlssImages;
        bool m_dlssFullSize = false;
        bool m_dlssWasOn = false;
        DenoiserPlugin* m_dlss = nullptr;   // the installed denoiser plugin, where it can run (not ours)
        RayDenoiserStage* m_rayDenoiser = nullptr;
        bool m_rayDenoiserWasOn = false;
        void CreateDlssImages(bool fullSize);
        nvrhi::BindingSetHandle m_bindingSets[2];
        nvrhi::rt::IAccelStruct* m_boundTlas = nullptr;
        const nvrhi::IBuffer* m_boundInstances = nullptr;
        const nvrhi::ITexture* m_boundFogGrid = nullptr;
        // The particles' mirror shapes and what they read (P6), as last bound (null: the stand-ins).
        struct ParticleShapesBinding
        {
            nvrhi::rt::IAccelStruct* shapes = nullptr;
            nvrhi::IBuffer* pool = nullptr;
            nvrhi::IBuffer* chunks = nullptr;
        };
        ParticleShapesBinding m_particleShapesBinding;
        nvrhi::BufferHandle m_noParticlePool;
        nvrhi::BufferHandle m_noParticleChunks;
        FogPass::Volumes m_volumes;                            // (the scene's, as bound: decision 0025, step 2)
        nvrhi::BufferHandle m_noVolumeBoxes;
        const nvrhi::ITexture* m_boundSmokeVolume = nullptr;   // (made when smoke is first wanted: the sets made again)   // the fog grid the sets read (it changes with Height Fog's Quality)
        uint64_t m_lightsContentVersion = UINT64_MAX;
        const nvrhi::IBuffer* m_lightsInstances = nullptr;   // the instance buffer the light list was built from
        // The fog follows changes faster while things move (F4d): frames since anything last moved.
        uint64_t m_fogSeenTransforms = 0;
        uint64_t m_fogSeenContent = 0;
        shader::SunConstants m_fogSeenSun = Zeroed<shader::SunConstants>();   // the sun the fog last saw (a change follows faster, as a move does)
        uint32_t m_fogStillFrames = 1000;
        uint64_t m_lightsTransformVersion = UINT64_MAX;
        bool m_lightRadianceDirty = false;

        shader::CameraConstants m_prevCamera = Zeroed<shader::CameraConstants>();
        bool m_saidNoMemory = false;   // the images of this size couldn't all be made (Resize)
        bool m_historyDirty = true;
        uint64_t m_lightKey = 0;
        std::function<void(nvrhi::ICommandList*, nvrhi::ITexture*)> m_onNoisyPicture;
        std::unique_ptr<FogPass> m_fog;         // the froxel fog (fog spike F2), lit before the composite
        bool m_fogReady = false;
        Profiler* m_profiler = nullptr;
        bool m_indirectWasOn = false;
        donut::math::float2 m_lastJitter = { 0.f, 0.f };   // the last frame's camera jitter, pixels
        uint32_t m_width = 0;           // the render size
        uint32_t m_height = 0;
        uint32_t m_outputWidth = 0;     // the output size (larger when DLSS-RR enlarges: R4)
        uint32_t m_outputHeight = 0;
        uint32_t m_parity = 0;
    };
}
