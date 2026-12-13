// RayEngine - caustics on the GPU (water realism R6; shaders/water/Caustics.hlsl, water/Caustics.h):
// each frame, the sun's light followed down through the simulated sea's moving surface round the
// camera onto the bottom, a map of how the waves gather and spread it there (softened over a few
// frames). Two maps written in turn: every pass reads last frame's (the engine's block says which,
// as the shore's map), the sun's light under the sea taking its gain (surface/Ocean.hlsli's
// OceanCaustics).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "water/Caustics.h"

#include <donut/core/math/math.h>
#include <nvrhi/nvrhi.h>
#include <array>
#include <memory>

namespace donut::engine { class ShaderFactory; }

namespace ray
{
    class Profiler;

    class GpuMemoryTally;
    class CausticsPass
    {
    public:
        // Its images and buffers on the graphics card (the Stats panel's Memory: stats/GpuMemoryTally.h).
        void TallyMemory(GpuMemoryTally& tally) const;
        // `bindlessLayout`: the bindless textures' (the sea's waves and the shore map are read through
        // them, as the water shaders read them).
        CausticsPass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory, nvrhi::IBindingLayout* bindlessLayout);
        bool CreatePipelines();
        [[nodiscard]] bool Ready() const { return m_photons && m_resolve; }

        // The map's corner for a camera at `camera`: centred on it, in whole texels.
        static donut::math::float2 OriginFor(const donut::math::float3& camera);

        // This frame's map, from the sea as the engine's block in `surfaceProperties` has it this frame
        // (its waves, the shore map, the water's level), through `bindless`, for the sun the way
        // `sun` (unit length, up). `frame`: for the rays' jitter.
        void Update(nvrhi::ICommandList* commandList, nvrhi::IBuffer* surfaceProperties, nvrhi::IDescriptorTable* bindless,
            const donut::math::float2& origin, const donut::math::float3& sun, uint32_t frame, Profiler* profiler);
        // Half the rays, each carrying twice the light; grainier frame by frame, smoothed over frames as
        // the map is. On by default (2026-11-10, "I cant see a difference"); off: every ray, as
        // before (View > Debug > Measurements > Caustics With Every Ray).
        void SetHalfRays(bool on) { m_halfRays = on; }
        [[nodiscard]] bool HalfRays() const { return m_halfRays; }
        // No caustics wanted: the next Update starts afresh.
        void Forget() { m_fresh = true; m_written = false; }
        [[nodiscard]] bool Written() const { return m_written; }
        // The map ready to read this frame (the last Update's) and where it lies.
        [[nodiscard]] int Readable() const { return m_readable; }
        [[nodiscard]] donut::math::float2 Origin() const { return m_readableOrigin; }
        [[nodiscard]] nvrhi::ITexture* Map(int which) const { return m_maps[which]; }

    private:
        nvrhi::DeviceHandle m_device;
        std::shared_ptr<donut::engine::ShaderFactory> m_shaderFactory;
        nvrhi::BindingLayoutHandle m_layout;
        nvrhi::IBindingLayout* m_bindlessLayout = nullptr;
        nvrhi::ComputePipelineHandle m_photons, m_resolve;
        nvrhi::SamplerHandle m_sampler;
        nvrhi::TextureHandle m_light;                  // the rays' light, added up
        std::array<nvrhi::TextureHandle, 2> m_maps;    // gain and the bottom's depth, written in turn
        // [t]: writes map t (reading the other).
        std::array<nvrhi::BindingSetHandle, 2> m_sets;
        nvrhi::IBuffer* m_setsFor = nullptr;
        bool m_fresh = true;
        bool m_halfRays = true;   // (by default since 2026-11-10: the author couldn't see a difference)
        bool m_written = false;
        int m_readable = 0;
        donut::math::float2 m_origin = { 0.f, 0.f };
        donut::math::float2 m_readableOrigin = { 0.f, 0.f };
    };
}
