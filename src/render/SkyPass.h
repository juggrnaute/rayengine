// RayEngine - the sky pass (lights and sky K2): draws the procedural sky into the environment map
// the renderers look up (shaders/sky/Sky.hlsl). Runs only when the sun or the sky's settings
// change: the air's tables when the air changes, the map when the sun moves (and every frame while
// clouds drift). The clouds (K4a) go in front of the sky in the map; the sky without them is kept
// too, for the camera's rays to draw the clouds over sharply.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "SkyParameters.h"
#include "render/Zeroed.h"
#include "sky/CloudVolume.h"
#include "assets/SurfaceShaders.h"
#include "render/SceneClouds.h"

#include <donut/core/math/math.h>
#include <nvrhi/nvrhi.h>
#include <memory>
#include <vector>

namespace donut::engine { class ShaderFactory; }

namespace ray
{
    class GpuMemoryTally;
    class SkyPass
    {
    public:
        // Its images and buffers on the graphics card (the Stats panel's Memory: stats/GpuMemoryTally.h).
        void TallyMemory(GpuMemoryTally& tally) const;
        // The compute passes' textures this frame (kComputeBlockOffset), for ComputeTexture in a Sky or Clouds
        // shader (read only when the sky is drawn again: an `animated` sky every frame).
        void SetComputeBlock(const SurfaceBlock& block) { m_computeBlock = block; }
        // `bindlessLayout`: the scene's textures, for Sky shaders' texture properties (K3).
        SkyPass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory,
            nvrhi::IBindingLayout* bindlessLayout);
        bool CreatePipelines();

        // Draws the sky for these constants if they changed (MakeSkyPassConstants; nothing to draw:
        // black). `engine`: the engine's block as the scene's passes read it (EngineBlock.h: the time,
        // the wind, the clouds and their shader's values); `material`: the Sky shader's material's
        // property block (constants.skyShader; null without one), read by the shader as a surface
        // shader reads its material's; `textures`: the bindless table its texture properties point into.
        void Update(nvrhi::ICommandList* commandList, const shader::SkyPassConstants& constants, const SurfaceBlock& engine,
            const SurfaceBlock* material, nvrhi::IDescriptorTable* textures);

        // The environment map (SkyParameters.h): every direction's sky, its clouds in front. Black
        // until a sky is drawn.
        [[nodiscard]] nvrhi::ITexture* Environment() const { return m_environment; }
        // The same without the clouds (the camera's rays draw them sharply over it: sky/Clouds.hlsli).
        [[nodiscard]] nvrhi::ITexture* ClearSky() const { return m_clearSky; }

        // The clouds' shadow map (kCloudShadowSize square): their density over the square of the layer
        // `engine` names (EngineBlock.h, cloudShadowCenter and cloudShadowSize), drawn every frame
        // there are clouds with shadows, after Update; every pass then reads it (bindless) instead of
        // running the clouds' shader for each ray towards the sun.
        static constexpr uint32_t kCloudShadowSize = 512;
        // `moving`: the clouds drift (drawn every frame); still ones only when they or the map's place change.
        void UpdateCloudShadows(nvrhi::ICommandList* commandList, const SurfaceBlock& engine, bool moving, nvrhi::IDescriptorTable* textures);
        [[nodiscard]] nvrhi::ITexture* CloudShadows() const { return m_cloudShadow; }

        // The cloud panorama (lights and sky K4b-2; sky/CloudPanorama.hlsl): volumetric clouds as seen
        // from `camera`, CLOUD_PANORAMA_WIDTH x HEIGHT over the sky above the horizon, one texel in
        // 8 x 8 marched a frame. `engine` as for the shadows (with a volumetric Clouds shader); `sunDir`
        // towards the sun, `sunIrradiance` its light. Still clouds stop being marched once the panorama
        // has settled (kPanoramaSettledRounds rounds), until they, the sun or the camera's place change.
        // Every pass then reads it (bindless, EngineBlock::cloudPanoramaTexture).
        static constexpr uint32_t kPanoramaSettledRounds = 4;
        static constexpr float kPanoramaMoveMetres = 25.f;   // the camera this far from where it was: marched again
        void UpdateCloudPanorama(nvrhi::ICommandList* commandList, const SurfaceBlock& engine, bool moving,
            const donut::math::float3& camera, const donut::math::float3& sunDir, const donut::math::float3& sunIrradiance,
            nvrhi::IDescriptorTable* textures);
        [[nodiscard]] nvrhi::ITexture* CloudPanorama() const { return m_cloudPanorama; }
        // What the panorama's last march was given and made (sky/CloudPanorama.hlsl's u_Probe), for View >
        // Debug > Find Bad Pixels: the sun (rgb, its height), the sky straight up (rgb, the clear sky's
        // texture number), the sky at the horizon (rgb, clouds on), a texel's result (rgba), then the
        // brightest texel's largest channel (a float's bits).
        static constexpr uint32_t kCloudPanoramaProbeBytes = 80;
        [[nodiscard]] nvrhi::IBuffer* CloudPanoramaProbe() const { return m_cloudPanoramaProbe; }
        [[nodiscard]] bool CloudPanoramaMarched() const { return m_cloudPanoramaMarched; }

        // The clouds' baked noise (K4b-2b; sky/CloudNoise.hlsl, surface/CloudNoise.hlsli): two 3D
        // textures made once, the first time this is called (later calls do nothing). One level each:
        // the graphics library's view of a 3D texture's smaller level for writing is invalid on D3D12
        // (it keeps the whole depth), which corrupted memory (the author's crashes).
        static constexpr uint32_t kCloudShapeTexels = 128;
        static constexpr uint32_t kCloudDetailTexels = 64;   // (32 until 2026-10-25: 1 MB now)
        void MakeCloudNoise(nvrhi::ICommandList* commandList);
        [[nodiscard]] bool CloudNoiseMade() const { return m_cloudNoiseMade; }
        [[nodiscard]] nvrhi::ITexture* CloudShapeNoise() const { return m_cloudShape; }
        [[nodiscard]] nvrhi::ITexture* CloudDetailNoise() const { return m_cloudDetail; }
        [[nodiscard]] bool CanDrawCloudPanorama() const { return m_cloudPanoramaPipeline != nullptr; }
        // View > Debug > Cloud Redraw (2026-10-24): the panorama redrawn every two seconds instead of
        // every one (half the blocks a frame): half its cost; drifting clouds catch up half as often.
        void SetPanoramaHalfRate(bool on) { m_panoramaHalfRate = on; }
        [[nodiscard]] bool PanoramaHalfRate() const { return m_panoramaHalfRate; }
        // View > Debug > Measurements: the panorama's clouds' light worked out at every step, as before
        // it was kept (CLOUD_LIGHT_KEEP), to see what keeping it saves.
        void SetPanoramaLightEveryStep(bool on) { m_panoramaLightEveryStep = on; }
        [[nodiscard]] bool PanoramaLightEveryStep() const { return m_panoramaLightEveryStep; }
        // (A measurement: near clouds' fine steps a quarter of the long ones, as before 2026-10-25.)
        // A measurement: the panorama redrawn as before 2026-10-26, without filling in the texels not yet
        // redrawn after a change (dots for about a second) or going quick when the sun moves far.
        void SetPanoramaNoFill(bool on) { m_panoramaNoFill = on; }
        [[nodiscard]] bool PanoramaNoFill() const { return m_panoramaNoFill; }
        void SetPanoramaCoarseNear(bool on) { m_panoramaCoarseNear = on; }
        [[nodiscard]] bool PanoramaCoarseNear() const { return m_panoramaCoarseNear; }

        // The clouds' cover map (sky/CloudCover.hlsl): first, before the engine's block is filled in,
        // what to do about it (PlanCloudCover: drop the copy read if it's wrong now, start a new one);
        // then the copy to read this frame (ReadyCloudCover: 0 or 1, CloudCoverTexture's; -1 none);
        // and once the block is filled in, make the next rows of the copy being made
        // (RecordCloudCover), which is read from the next frame once finished. `key`: CloudVersion.
        void PrepareCloudCover(bool wanted, uint32_t key, const donut::math::float2& camera, float time);
        [[nodiscard]] int ReadyCloudCover() const { return m_coverReady; }
        [[nodiscard]] const CloudCoverCopy& ReadyCloudCoverCopy() const { return m_coverCopies[m_coverReady >= 0 ? m_coverReady : 0]; }
        void RecordCloudCover(nvrhi::ICommandList* commandList, const SurfaceBlock& engine, nvrhi::IDescriptorTable* textures);
        [[nodiscard]] nvrhi::ITexture* CloudCoverTexture(int copy) const { return m_cloudCover[copy & 1]; }
        // It was marched last frame and hasn't settled yet (the sky map, made from it, is then drawn
        // again a few times a second even for still clouds).
        [[nodiscard]] bool CloudPanoramaSettling() const
        {
            return m_cloudPanoramaMarched
                && m_cloudPanoramaFrame < CLOUD_PANORAMA_STEP * CLOUD_PANORAMA_STEP * kPanoramaSettledRounds * (m_panoramaHalfRate ? 2u : 1u);
        }
        [[nodiscard]] bool CanDrawCloudShadows() const { return m_cloudShadowPipeline != nullptr; }
        // Where the sky is bright (SkyParameters.h: SKY_PDF_SIZE square, SKY_PDF_MIPS levels), for
        // ReSTIR DI's environment light.
        [[nodiscard]] nvrhi::ITexture* BrightnessTable() const { return m_pdf; }
        // The sky's light averaged over every direction (1 x 1): what evenly scattering fog gets from it.
        [[nodiscard]] nvrhi::ITexture* Average() const { return m_average; }
        // There is a sky with light in it (a sun to light it).
        [[nodiscard]] bool Lit() const { return m_lit; }
        // Counts the times the map was drawn again (the reference starts its picture over).
        [[nodiscard]] uint32_t Version() const { return m_version; }

    private:
        nvrhi::DeviceHandle m_device;
        std::shared_ptr<donut::engine::ShaderFactory> m_shaderFactory;
        nvrhi::BindingLayoutHandle m_layout;
        nvrhi::BindingLayoutHandle m_bindlessLayout;
        nvrhi::BufferHandle m_constants;
        nvrhi::SamplerHandle m_sampler;
        nvrhi::SamplerHandle m_materialSampler;   // (Sky shaders' textures: repeating, as surface textures)
        nvrhi::BufferHandle m_properties;         // the engine's block (Time), then the sky material's (t17)
        SurfaceBlock m_computeBlock = NoComputeTexturesBlock();
        nvrhi::TextureHandle m_transmittance;
        nvrhi::TextureHandle m_multiScattering;
        nvrhi::TextureHandle m_environment;
        nvrhi::TextureHandle m_clearSky;
        nvrhi::TextureHandle m_cloudShadow;
        nvrhi::ComputePipelineHandle m_cloudShadowPipeline;
        nvrhi::BindingSetHandle m_cloudShadowSet;
        SurfaceBlock m_cloudShadowFor = {};   // the engine's block the map was last drawn for (its time aside)
        donut::math::float3 m_cloudShadowSun = { 0.f, 0.f, 0.f };   // and the sun (volumetric clouds' depth depends on it)
        bool m_cloudShadowValid = false;
        nvrhi::TextureHandle m_cloudPanorama;
        nvrhi::BindingLayoutHandle m_cloudPanoramaLayout;
        nvrhi::BindingSetHandle m_cloudPanoramaSet;
        nvrhi::BufferHandle m_cloudPanoramaProbe;
        nvrhi::ComputePipelineHandle m_cloudPanoramaPipeline;
        nvrhi::ComputePipelineHandle m_cloudPanoramaFillPipeline;
        nvrhi::BufferHandle m_cloudPanoramaFillTable;   // (PanoramaFillTable, for the Fill)
        donut::math::float3 m_panoramaSun = { 0.f, 0.f, 0.f };        // the sun at its last start over (its key's)
        donut::math::float3 m_panoramaSunLight = { 0.f, 0.f, 0.f };
        donut::math::float3 m_panoramaLastSun = { 0.f, 0.f, 0.f };    // last frame's (how fast it moves)
        donut::math::float3 m_panoramaLastSunLight = { 0.f, 0.f, 0.f };
        uint32_t m_panoramaRestarts = 0;       // (logged: why it started over)
        SurfaceBlock m_panoramaLastEngine = {};
        uint64_t m_panoramaFresh = 0;          // the 8 x 8 cells redrawn since it started over (PanoramaCellsMarched)
        uint64_t m_panoramaFillTableFor = 0;   // the cells the table was written for
        bool m_panoramaFillShape = false;      // the clouds changed (not only their light): their shape filled in too
        donut::math::float3 m_panoramaQuickSun = { 0.f, 0.f, 0.f };   // the sun when it last went quick for the sun
        nvrhi::TextureHandle m_cloudCover[2];
        nvrhi::BindingLayoutHandle m_cloudCoverLayout;
        nvrhi::BindingSetHandle m_cloudCoverSets[2];
        nvrhi::ComputePipelineHandle m_cloudCoverPipeline;
        CloudCoverCopy m_coverCopies[2];
        int m_coverReady = -1;      // the copy read (-1: none)
        int m_coverMaking = -1;     // the copy being made (-1: none)
        uint32_t m_coverRow = 0;    // its next row
        bool m_panoramaHalfRate = true;   // (Cloud Redraw: Every Two Seconds by default, games too: 2026-11-10)
        bool m_panoramaLightEveryStep = false;
        bool m_panoramaCoarseNear = false;
        bool m_panoramaNoFill = false;
        uint32_t m_cloudPanoramaKey = 0;        // the clouds and the sun it was marched for (PanoramaKey)
        donut::math::float3 m_cloudPanoramaCamera = { 1e30f, 1e30f, 1e30f };
        uint32_t m_cloudPanoramaFrame = 0;      // frames marched since it was last started over
        uint32_t m_cloudPanoramaTurn = 0;       // frames marched ever: whose turn each frame is (never reset, so
                                                // a sun moved every frame still reaches every texel)
        bool m_cloudPanoramaCleared = false;
        bool m_cloudPanoramaMarched = false;    // marched last frame
        uint32_t m_cloudSettingsFor = 0;        // the clouds' settings it was marched for (CloudVersion)
        uint32_t m_cloudPanoramaQuick = 0;      // frames left of marching quickly (a sixteenth a frame) after an edit
        uint32_t m_cloudPanoramaQuickTurn = 0;  // quick frames ever (whose turn, never reset)
        static constexpr uint32_t kPanoramaQuickStep = 4;   // right after an edit: the whole sky in 16 frames
        nvrhi::TextureHandle m_cloudShape;
        nvrhi::TextureHandle m_cloudDetail;
        nvrhi::BindingLayoutHandle m_cloudNoiseLayout;
        nvrhi::ComputePipelineHandle m_cloudNoiseMake;
        bool m_cloudNoiseMade = false;
        std::vector<nvrhi::BindingSetHandle> m_cloudNoiseSets;   // the making's sets, kept alive
        nvrhi::ComputePipelineHandle m_cloudsPipeline;
        nvrhi::BindingSetHandle m_cloudsSet;
        nvrhi::ComputePipelineHandle m_transmittancePipeline;
        nvrhi::ComputePipelineHandle m_multiScatteringPipeline;
        nvrhi::ComputePipelineHandle m_environmentPipeline;
        nvrhi::ComputePipelineHandle m_pdfBasePipeline;
        nvrhi::ComputePipelineHandle m_pdfDownPipeline;
        nvrhi::ComputePipelineHandle m_averagePipeline;
        nvrhi::TextureHandle m_average;
        nvrhi::BindingSetHandle m_averageSet;
        nvrhi::TextureHandle m_pdf;
        nvrhi::BindingSetHandle m_pdfSets[SKY_PDF_MIPS];   // [0]: the map into the table; [k]: level k - 1 into k
        nvrhi::BindingSetHandle m_transmittanceSet;
        nvrhi::BindingSetHandle m_multiScatteringSet;
        nvrhi::BindingSetHandle m_environmentSet;

        shader::SkyPassConstants m_last = Zeroed<shader::SkyPassConstants>();
        shader::SkyPassConstants m_clearSkyFor = Zeroed<shader::SkyPassConstants>();   // what the sky without clouds was last drawn for
        bool m_clearSkyValid = false;
        shader::AtmosphereConstants m_tablesAtmosphere = Zeroed<shader::AtmosphereConstants>();   // the air the tables were made for
        bool m_tablesValid = false;
        bool m_environmentValid = false;   // (the map was cleared or drawn at least once)
        uint32_t m_version = 0;
        bool m_lit = false;
        bool m_sunLit = false;
    };
}
