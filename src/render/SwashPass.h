// RayEngine - the swash on the GPU (water realism R4b; shaders/water/Swash.hlsl, water/Swash.h): a
// small simulation of shallow water over the beach and the shallows round the camera (SWASH_AREA
// metres across, SWASH_CELL a cell), driven by the shore's waves (ShorePass) arriving from deeper
// water: each wave pushes a sheet of water up the sand, which slows, soaks in and drains back. The
// water shaders read its map (surface/Ocean.hlsli's OceanSwashAt) in place of the waves where the
// still water is under 2 m deep; the foam pass carries foam on its flow.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "water/Swash.h"

#include <donut/core/math/math.h>
#include <nvrhi/nvrhi.h>
#include <array>
#include <memory>

namespace donut::engine { class ShaderFactory; }

namespace ray
{
    class Profiler;

    class GpuMemoryTally;
    class SwashPass
    {
    public:
        // Its images and buffers on the graphics card (the Stats panel's Memory: stats/GpuMemoryTally.h).
        void TallyMemory(GpuMemoryTally& tally) const;
        // Lets go of what it last bound of the scene (its binding sets hold the scene's TLAS, which holds
        // every BLAS): called when the scene is rebuilt, so a pass that doesn't run in the new one (no
        // water, no particles) doesn't keep the old one's on the graphics card (2026-11-05: 1 GB
        // "Not counted" after a big scene and back to an empty one).
        void ForgetScene();
        SwashPass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory,
            const std::array<nvrhi::ITexture*, 2>& shoreMaps);
        bool CreatePipelines();
        [[nodiscard]] bool Ready() const { return m_bed && m_step && m_finish; }

        // The grid's corner for a camera at `camera`: centred on it, moving in steps of 8 m (whole
        // cells, so the water moves across with it).
        static donut::math::float2 OriginFor(const donut::math::float3& camera);

        // The shore's waves driving it (as the engine's block has them; ShorePass::Readable's map).
        struct Shore
        {
            bool on = false;
            int map = 0;
            donut::math::float2 origin = { 0.f, 0.f };
            float omega = 0.f;
            float amplitude = 0.f;
            donut::math::float2 swellWay = { 0.f, 0.f };
            float breakingDepth = 0.f;   // where the swell first breaks (ShoreBreakingDepth): where the swash takes over
        };

        // This frame's swash, after the scene's acceleration structure `tlas` is built and the shore
        // map made: the beds traced again when `origin` moved, `sceneVersion` or the water's level
        // changed, or every few seconds; then `dt` seconds of flow (in steps of at most SWASH_STEP,
        // no more than kMostSteps of them: a slow frame slows the water rather than shaking it), at
        // `time` (the shore waves' moment).
        void Update(nvrhi::ICommandList* commandList, nvrhi::rt::IAccelStruct* tlas, const donut::math::float2& origin,
            float waterLevel, float dt, float time, const Shore& shore, uint64_t sceneVersion, double clock, Profiler* profiler);
        // No swash wanted (Surf off, no shore map, no simulated sea): the next Update starts afresh.
        void Forget() { m_fresh = true; m_written = false; }
        [[nodiscard]] bool Written() const { return m_written; }
        // The shaders' map ready to read this frame (the last Update's) and where it lies.
        [[nodiscard]] int Readable() const { return m_readable; }
        [[nodiscard]] donut::math::float2 Origin() const { return m_readableOrigin; }
        [[nodiscard]] nvrhi::ITexture* ShaderMap(int which) const { return m_shaders[which]; }
        // How wet the sand is (decision 0015: surface/Ocean.hlsli's OceanWetness), on the same grid,
        // written with the shaders' map (Readable says which).
        [[nodiscard]] nvrhi::ITexture* WetMap(int which) const { return m_wet[which]; }

        static constexpr int kMostSteps = 6;

    private:
        void MakeSets(nvrhi::rt::IAccelStruct* tlas);

        nvrhi::DeviceHandle m_device;
        std::shared_ptr<donut::engine::ShaderFactory> m_shaderFactory;
        std::array<nvrhi::ITexture*, 2> m_shoreMaps;
        nvrhi::BindingLayoutHandle m_layout;
        nvrhi::SamplerHandle m_clamp;
        nvrhi::ComputePipelineHandle m_bed, m_step, m_finish;
        std::array<nvrhi::TextureHandle, 2> m_state;     // water, bed, still water's depth: written in turn
        std::array<nvrhi::TextureHandle, 2> m_momentum;  // the water's momentum (x, z): written in turn
        std::array<nvrhi::TextureHandle, 2> m_shaders;   // what the water shaders read, written in turn
        std::array<nvrhi::TextureHandle, 2> m_wet;       // how wet the sand is, written with them
        // [s][f][t][m]: reads state s and momentum f, writes state 1 - s, momentum 1 - f, the shaders' map t,
        // with the shore's map m.
        std::array<std::array<std::array<std::array<nvrhi::BindingSetHandle, 2>, 2>, 2>, 2> m_sets;
        nvrhi::rt::IAccelStruct* m_setsFor = nullptr;
        int m_latestState = 0, m_latestMomentum = 0;   // the latest state and momentum
        bool m_fresh = true;
        bool m_written = false;
        donut::math::float2 m_origin = { 0.f, 0.f };
        int m_readable = 0;
        donut::math::float2 m_readableOrigin = { 0.f, 0.f };
        float m_waterLevel = 0.f;
        uint64_t m_sceneVersion = 0;
        double m_tracedAt = -1.0e9;
    };
}
