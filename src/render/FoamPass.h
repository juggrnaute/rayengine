// RayEngine - living foam on the GPU (water realism R3; shaders/water/Foam.hlsl, water/Foam.h):
// every frame there is a simulated sea, a texture of how much foam the water round the camera holds,
// last frame's carried on and faded, the waves' folds adding more. Two textures, written in turn:
// one read (last frame's), the other written (this frame's), which water shaders then read
// (surface/Ocean.hlsli, OceanFoam).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "water/Foam.h"

#include <donut/core/math/math.h>
#include <nvrhi/nvrhi.h>
#include <array>
#include <memory>

namespace donut::engine { class ShaderFactory; }

namespace ray
{
    class OceanPass;
    class Profiler;

    class GpuMemoryTally;
    class FoamPass
    {
    public:
        // Its images and buffers on the graphics card (the Stats panel's Memory: stats/GpuMemoryTally.h).
        void TallyMemory(GpuMemoryTally& tally) const;
        // `shoreMaps`: the shore's two maps (ShorePass::ShaderMap), for foam where the shore's waves break;
        // `swashMaps`: the swash's two (SwashPass::ShaderMap), whose flow carries foam and whose front makes it.
        FoamPass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory, const OceanPass& ocean,
            const std::array<nvrhi::ITexture*, 2>& shoreMaps, const std::array<nvrhi::ITexture*, 2>& swashMaps,
            const std::array<nvrhi::ITexture*, 2>& wakeMaps);

        // The shore's swell for the foam (R4a): as the engine's block has it; `on` false: no map.
        struct Shore
        {
            bool on = false;
            int map = 0;   // which of the two (ShorePass::Readable)
            donut::math::float2 origin = { 0.f, 0.f };
            float omega = 0.f;
            float amplitude = 0.f;
            donut::math::float2 swellWay = { 0.f, 0.f };
        };
        // The swash for the foam (R4b); `on` false: no map.
        struct Swash
        {
            bool on = false;
            int map = 0;   // which of the two (SwashPass::Readable)
            donut::math::float2 origin = { 0.f, 0.f };
            float breakingDepth = 0.f;   // ShoreBreakingDepth (0: the shore's breaking makes foam over the swash too, as before 2026-11-24)
        };
        // The wakes for the foam (water/Ripples.h: foam where a wake churns the water); `on` false: no map.
        struct Wake
        {
            bool on = false;
            int map = 0;   // which of the two (RipplePass::Readable)
            float foam = 0.5f;   // how much (the Water's Wake Foam: 0 none)
        };
        bool CreatePipeline();

        // The texture's corner for a camera at `camera`, the water having drifted `drift` metres
        // (x, z): in the drifted frame (the still water's position less the drift), centred on the
        // camera, in whole texels, so the foam doesn't shimmer as either moves.
        static donut::math::float2 OriginFor(const donut::math::float3& camera, const donut::math::float2& drift);

        // This frame's foam, from the ocean's set `oceanSet` (the one OceanPass::Update just wrote):
        // `dt` seconds on (0: time stands still), the water having drifted `drift` metres so far.
        // Returns the texture written (0 or 1).
        int Update(nvrhi::ICommandList* commandList, int oceanSet, const donut::math::float2& origin, float dt,
            const donut::math::float2& drift, float threshold, float lifetime, float time, const Shore& shore, const Swash& swash,
            const Wake& wake, Profiler* profiler);
        // No foam any more (no simulated sea): the next Update starts from none.
        void Forget() { m_fresh = true; }

        [[nodiscard]] nvrhi::ITexture* Texture(int which) const { return m_foam[which]; }
        // The texture the next Update writes (0 or 1): this frame's, for the engine's block.
        [[nodiscard]] int NextTexture() const { return m_next; }
        [[nodiscard]] bool Ready() const { return m_pipeline != nullptr; }

    private:
        nvrhi::DeviceHandle m_device;
        std::shared_ptr<donut::engine::ShaderFactory> m_shaderFactory;
        nvrhi::BindingLayoutHandle m_layout;
        nvrhi::ComputePipelineHandle m_pipeline;
        nvrhi::SamplerHandle m_wrap, m_clamp;
        std::array<nvrhi::TextureHandle, 2> m_foam;
        // Per texture written, the ocean's set read, the shore's map read, the swash's, and the wakes'.
        std::array<std::array<std::array<std::array<std::array<nvrhi::BindingSetHandle, 2>, 2>, 2>, 2>, 2> m_sets;
        int m_next = 0;
        bool m_fresh = true;
        donut::math::float2 m_previousOrigin = { 0.f, 0.f };
    };
}
