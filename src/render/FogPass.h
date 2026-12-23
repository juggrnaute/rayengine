// RayEngine - the froxel fog (step F2 of the fog spike, docs/plans/fog-spike.md): height fog lit by
// the scene's own lights, with shadows, so light shafts appear. Three compute passes run after the
// denoiser, before the composite:
//   FogLight: per cell of a camera-aligned grid (the screen / Cell Size across, Slice Count slices
//     deep out to Max Distance: Height Fog's Quality), the fog's thickness and this frame's light scattered towards the
//     camera, from a few resampled lights, each with a shadow ray.
//   FogAccumulate: that light softened with the neighbouring cells', blended with last frame's.
//   FogIntegrate: per column, front to back, the light gathered and the transmittance up to each
//     slice, which the composite looks up per pixel.
// The renderer's denoiser never sees fog. Real-time modes only; the reference gets fog in step F3.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "FogPassParameters.h"
#include "particles/Particles.h"
#include "render/Zeroed.h"
#include "stats/Profiler.h"

#include <nvrhi/nvrhi.h>
#include <memory>

namespace donut::engine { class ShaderFactory; }

namespace ray
{
    // What the fog's shadow rays read to see through Cutout surfaces (step S4a): the scene's
    // instances, geometry, materials' property blocks, bindless buffers and textures.
    struct FogSceneAccess
    {
        nvrhi::IBuffer* instances = nullptr;
        nvrhi::IBuffer* geometry = nullptr;
        nvrhi::IBuffer* surfaceProperties = nullptr;
        nvrhi::ISampler* sampler = nullptr;
        nvrhi::IDescriptorTable* bindless = nullptr;
        // The sky with its clouds (the environment map), lighting the fog from above where it can see
        // it (2026-10-24: without it, the fog under a cloud's shadow went dark up to Max Distance and
        // glowed beyond, where the far fog has the sky's light). Null, or `skyLight` false: none.
        nvrhi::ITexture* skyEnvironment = nullptr;
        // The sky's average all round and which way it leans (4 x 1, SkyPass): the sky's light on the fog's
        // grid, worked out per column (fog/FogSky.hlsli, 2026-11-13). Null: none.
        nvrhi::ITexture* skyAverage = nullptr;
        bool skyLight = false;
        bool lightHidden = false;       // (View > Debug > Measurements: cells behind what the camera sees lit too, the tile depths unused)
        bool skySingleBounce = false;   // (View > Debug > Measurements: the sky's light as before 2026-11-13)
        bool skyPerRay = false;         // (View > Debug > Measurements: the sky's light per ray, all round, as #392)
    };

    class GpuMemoryTally;
    class FogPass
    {
    public:
        // Its images and buffers on the graphics card (the Stats panel's Memory: stats/GpuMemoryTally.h).
        void TallyMemory(GpuMemoryTally& tally) const;
        FogPass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory, nvrhi::IBindingLayout* bindlessLayout);
        // Forgets the bound scene buffers (they were replaced; a new one can reuse a freed address).
        void InvalidateBindings() { m_lightSet = nullptr; }
        bool CreatePipelines();
        // The two passes that run a project's shaders (cut-out surfaces' holes in FogLight; the Fog's own Shader
        // in FogVolume), from `factory`'s files. Safe on another thread: the driver can take a while.
        struct ShaderPipelines
        {
            nvrhi::ComputePipelineHandle light, volume;
        };
        [[nodiscard]] ShaderPipelines PrepareShaderPipelines(donut::engine::ShaderFactory& factory) const;
        void OfferShaderPipelines(ShaderPipelines prepared) { m_offered = std::move(prepared); }
        // The project's shaders were compiled again: those two from the new ones (the offered, or made now).
        void ReloadShaders();
        // The spray's grid (SprayPass::Result, R5), read by the light and integrate passes; null: none.
        void SetSpray(nvrhi::ITexture* spray);

        // The grid for a render size; its textures are made again (and the history forgotten).
        void Resize(uint32_t width, uint32_t height);
        // The grid for Height Fog's Quality (FogConstants.cellSize and sliceCount); a change makes
        // the textures again, like Resize. 0: the default (Medium's 8 pixels, 64 slices).
        void SetQuality(uint32_t cellSize, uint32_t sliceCount);
        void ResetHistory() { m_historyValid = false; }

        // Lights and integrates the grid for this frame (when the fog is on). `debugMode`: FOG_DEBUG_*.
        // False if it couldn't (no light list yet, the shaders missing): the composite falls back
        // to the fog dimming alone.
        // `lightPower`: the light list's power table (lights are picked by power; LightPick.h).
        // `sceneMoving`: something moved lately (lights or objects): the blend follows changes faster (F4d).
        // `sun`: the scene's sun (lights and sky L1): every sample takes it too.
        // `viewZ`: the G-buffer's depth (cells hidden behind every surface aren't lit, F4e; may be null).
        // `spray`: the spray over the surf this frame (R5), drawn with the fog.
        struct Spray
        {
            bool on = false;
            donut::math::float3 origin = { 0.f, 0.f, 0.f };   // its grid's corner
        };
        // Lit particles (particles P2a): the pool and this frame's chunk list (render/ParticlePass); the
        // cells their lit particles are in are lit, with the fog or without. No chunks: none.
        struct Particles
        {
            nvrhi::IBuffer* pool = nullptr;
            nvrhi::IBuffer* chunks = nullptr;
            uint32_t chunkCount = 0;
            bool smoke = false;   // soft particles among them (P3): added to the smoke's volume
            // The smoke's volume this frame (SmokeVolumeFor): its corner, its cells a side
            // (FOG_SMOKE_CELLS; the volume is made again if it changes) and its cells' size in metres
            // along x, y and z.
            donut::math::float3 smokeOrigin = donut::math::float3(0.f);
            uint32_t smokeCells = FOG_SMOKE_CELLS;
            donut::math::float3 smokeCell = donut::math::float3(0.1f);
        };
        // The scene's Volumes (render/VolumePass): lit and shadowed with the smoke. None: a count of 0.
        struct Volumes
        {
            nvrhi::IBuffer* boxes = nullptr;
            nvrhi::ITexture* shape = nullptr;
            nvrhi::ITexture* glow = nullptr;
            uint32_t count = 0;
        };
        // An empty 3D texture to bind in their place.
        [[nodiscard]] nvrhi::ITexture* NoVolume() const { return m_noSmoke; }
        bool Render(nvrhi::ICommandList* commandList, nvrhi::rt::IAccelStruct* tlas, const FogSceneAccess& scene, nvrhi::IBuffer* lights, nvrhi::IBuffer* lightPower,
            nvrhi::ITexture* viewZ, uint32_t lightCount,
            const shader::CameraConstants& camera, const shader::CameraConstants& prevCamera, const shader::FogConstants& fog,
            const shader::SunConstants& sun, const Spray& spray, const Particles& particles,
            uint32_t frameIndex, uint32_t debugMode, bool sceneMoving, Profiler* profiler, const Volumes& volumes);

        // FOG_DEBUG_SPIKES: the latest worst cell read back from the GPU (a few frames old), and
        // a number that changes each time a new one arrives.
        [[nodiscard]] const shader::FogSpike& LatestSpike() const { return m_spike; }
        [[nodiscard]] uint64_t SpikeSerial() const { return m_spikeSerial; }
        // Call after the frame's command list is executed: marks when the spike copy is done.
        void AfterSubmit();

        // The light arriving at each cell as the last Render left it (S0, S1: FogInScattered), the
        // camera and fog it was made for: lit particles read it (P2a). Valid while Render's last call
        // returned true this frame.
        [[nodiscard]] nvrhi::ITexture* ArrivingLight() const { return m_scatter[1 - m_current]; }
        [[nodiscard]] nvrhi::ITexture* ArrivingDirection() const { return m_scatter1[1 - m_current]; }
        [[nodiscard]] const shader::CameraConstants& GridCamera() const { return m_gridCamera; }
        // Both copies of the light arriving (they take turns: the next Render writes `NextIndex()`'s),
        // and the smoke's volume (P3; a 1 x 1 x 1 stand-in before smoke is first wanted): the
        // composite marches each pixel's ray through the smoke with them (FogOverPixel.hlsli).
        [[nodiscard]] nvrhi::ITexture* ArrivingLight(uint32_t i) const { return m_scatter[i & 1u]; }
        [[nodiscard]] nvrhi::ITexture* ArrivingDirection(uint32_t i) const { return m_scatter1[i & 1u]; }
        [[nodiscard]] uint32_t NextIndex() const { return m_current; }
        [[nodiscard]] nvrhi::ITexture* SmokeVolume() const { return m_smokeVolume ? m_smokeVolume.Get() : m_noSmoke.Get(); }
        // Its thickest cell's extinction per metre (one float, as its bits, written by the resolve; null
        // before smoke is first wanted): the bound the Reference renderer's tracking through it needs (P5d).
        [[nodiscard]] nvrhi::IBuffer* SmokeMost() const { return m_smokeMost; }
        // Once a frame (whether the fog is drawn or not): with no smoke for kSmokeIdleFrames frames in a
        // row, the smoke's volume is let go (its memory back; made again when smoke returns).
        void ReleaseIdleSmoke(bool smokeThisFrame);
        // The smoke's volume filled from the soft particles (Stats: "Particles (smoke into fog)"): by
        // Render if not yet this frame (`frameIndex`), or earlier, before the surfaces' light, whose
        // shadows read it (P3b), and for the Reference renderer, which doesn't run the fog's passes
        // (P5d). False: no smoke (or no pipeline).
        bool FillSmoke(nvrhi::ICommandList* commandList, const Particles& particles, uint32_t frameIndex, Profiler* profiler);
        // The smoke's volume's memory now (0: not made).
        [[nodiscard]] uint64_t SmokeBytes() const { return m_smoke ? uint64_t(m_smokeCells) * m_smokeCells * m_smokeCells * (16 + 8) : 0; }
        static constexpr uint32_t kSmokeIdleFrames = 120;
        [[nodiscard]] const shader::FogConstants& GridFog() const { return m_lastFog; }

        // What the composite reads: the integrated grid, and a linear, clamping sampler.
        [[nodiscard]] nvrhi::ITexture* Integrated() const { return m_integrated; }
        [[nodiscard]] nvrhi::ISampler* Sampler() const { return m_sampler; }
        [[nodiscard]] uint64_t MemoryBytes() const;
        [[nodiscard]] donut::math::uint3 GridSize() const { return m_grid; }

    private:
        nvrhi::DeviceHandle m_device;
        std::shared_ptr<donut::engine::ShaderFactory> m_shaderFactory;
        // One layout per pass: a texture can't be read and written in the same dispatch.
        nvrhi::BindingLayoutHandle m_lightLayout;
        nvrhi::BindingLayoutHandle m_accumulateLayout;
        nvrhi::BindingLayoutHandle m_integrateLayout;
        nvrhi::ComputePipelineHandle m_lightPipeline;
        nvrhi::ComputePipelineHandle m_accumulatePipeline;
        nvrhi::ComputePipelineHandle m_integratePipeline;
        // The Fog's own Shader over the grid (decision 0025; fog/FogVolume.hlsl): its colour and thickness,
        // and its glow, a value a cell each. Made when a Fog first has one, let go when it hasn't.
        nvrhi::BindingLayoutHandle m_volumeLayout;
        ShaderPipelines m_offered;
        nvrhi::ComputePipelineHandle m_volumePipeline;
        nvrhi::BindingSetHandle m_volumeSet;
        nvrhi::TextureHandle m_volumeShape;
        nvrhi::TextureHandle m_volumeGlow;
        void MakeVolume(bool on);
        nvrhi::BindingLayoutHandle m_reduceLayout;
        nvrhi::ComputePipelineHandle m_reducePipeline;   // FOG_DEBUG_SPIKES only
        nvrhi::BindingSetHandle m_reduceSet;
        // Lit particles (P2a): the cells they're in, and the pass marking them.
        nvrhi::BindingLayoutHandle m_particleLayout;
        nvrhi::ComputePipelineHandle m_particlePipeline;
        nvrhi::BindingSetHandle m_particleSet;
        nvrhi::IBuffer* m_boundPool = nullptr;
        nvrhi::IBuffer* m_boundChunks = nullptr;
        nvrhi::TextureHandle m_particleCells;
        // Smoke (P3): its volume's sums (four words a cell) and the texture made of them
        // (fog/FogCommon.hlsli), made when first wanted.
        nvrhi::BindingLayoutHandle m_smokeLayout;
        nvrhi::ComputePipelineHandle m_smokePipeline;
        nvrhi::ComputePipelineHandle m_smokeResolvePipeline;
        nvrhi::TextureHandle m_smokeVolume;
        nvrhi::BindingSetHandle m_smokeSet;
        nvrhi::IBuffer* m_smokePool = nullptr;
        nvrhi::IBuffer* m_smokeChunks = nullptr;
        nvrhi::BufferHandle m_smoke;
        nvrhi::BufferHandle m_smokeMost;   // (SmokeMost)
        nvrhi::TextureHandle m_noSmoke;
        void MakeSmoke(uint32_t cells);
        uint32_t m_smokeCells = 0;   // the volume's cells a side (0: not made)
        uint32_t m_smokeIdle = 0;    // frames in a row without smoke
        uint32_t m_smokeFilledFrame = ~0u;   // the frame FillSmoke last ran (Render doesn't again)
        shader::CameraConstants m_gridCamera = Zeroed<shader::CameraConstants>();
        nvrhi::BindingLayoutHandle m_tileDepthLayout;
        nvrhi::ComputePipelineHandle m_tileDepthPipeline;   // F4e: the farthest surface per column
        nvrhi::BindingSetHandle m_tileDepthSet;
        nvrhi::TextureHandle m_tileDepth;
        nvrhi::ComputePipelineHandle m_tileWidenPipeline;   // (its second step: the columns beside each)
        nvrhi::BindingSetHandle m_tileWidenSet;
        nvrhi::TextureHandle m_tileOwn;                     // each column's own farthest (the first step's)
        nvrhi::ITexture* m_boundViewZ = nullptr;
        nvrhi::BufferHandle m_spikes;           // one per column (FOG_DEBUG_SPIKES)
        nvrhi::BufferHandle m_spikeResult;      // the grid's worst
        nvrhi::BufferHandle m_spikeReadback;
        nvrhi::EventQueryHandle m_spikeDone;
        bool m_spikeWaiting = false;
        bool m_spikeQueued = false;     // a copy recorded; the event is set once the command list is submitted
        shader::FogSpike m_spike = Zeroed<shader::FogSpike>();
        uint64_t m_spikeSerial = 0;
        uint32_t m_lastDebugMode = 0;
        nvrhi::BufferHandle m_constants;
        nvrhi::SamplerHandle m_sampler;
        nvrhi::TextureHandle m_spray;            // SprayPass's grid (SetSpray)
        nvrhi::TextureHandle m_noSpray;
        nvrhi::TextureHandle m_noSky;          // bound in its place
        // The light arriving at each cell is kept in two grids (FogInScattered in FogParameters.h):
        // S0, how much (rgb), and S1, from which way (xyz).
        nvrhi::TextureHandle m_raw;             // this frame's light, before softening and blending: S0
        nvrhi::TextureHandle m_raw1;            // ... S1
        nvrhi::TextureHandle m_scatter[2];      // this frame's and last frame's result, in turn: S0
        nvrhi::TextureHandle m_scatter1[2];     // ... S1
        nvrhi::TextureHandle m_integrated;
        nvrhi::BindingSetHandle m_lightSet;            // writes m_raw
        nvrhi::BindingSetHandle m_accumulateSets[2];   // reads m_raw and the other m_scatter, writes m_scatter[i]
        nvrhi::BindingSetHandle m_integrateSets[2];    // reads m_scatter[i], writes m_integrated
        nvrhi::rt::IAccelStruct* m_boundTlas = nullptr;
        nvrhi::IBuffer* m_boundInstances = nullptr;
        nvrhi::ITexture* m_boundSky = nullptr;
        nvrhi::ITexture* m_boundSkyAverage = nullptr;
        nvrhi::BindingLayoutHandle m_bindlessLayout;
        nvrhi::BufferHandle m_noVolumeBoxes;
        nvrhi::IBuffer* m_boundVolumeBoxes = nullptr;
        nvrhi::ITexture* m_boundVolumeShape = nullptr;
        nvrhi::IBuffer* m_boundLights = nullptr;
        nvrhi::IBuffer* m_boundLightPower = nullptr;
        void Regrid();
        uint32_t m_width = 0;
        uint32_t m_height = 0;
        uint32_t m_cellSize = 8;
        uint32_t m_sliceCount = 64;
        donut::math::uint3 m_grid = { 0, 0, 0 };
        uint32_t m_current = 0;
        bool m_historyValid = false;
        shader::FogConstants m_lastFog = Zeroed<shader::FogConstants>();
    };
}
