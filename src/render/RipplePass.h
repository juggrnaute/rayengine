// RayEngine - wakes and rings on the GPU (docs/plans/water.md, "Wakes"; shaders/water/Ripples.hlsl,
// water/Ripples.h): a height kept over the water round the camera, pushed by the things moving through
// the water and stepped as waves. The water shaders read its map (surface/Ocean.hlsli's OceanWake).
// It runs only while something is in the water, and for a few seconds after (the waves dying away):
// otherwise there is no map and no cost.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "render/SceneOcean.h"
#include "water/Ripples.h"

#include <donut/core/math/math.h>
#include <nvrhi/nvrhi.h>
#include <array>
#include <memory>
#include <vector>

namespace donut::engine { class ShaderFactory; }

namespace ray
{
    class Profiler;
    class GpuMemoryTally;

    class RipplePass
    {
    public:
        RipplePass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory);
        bool CreatePipeline();
        [[nodiscard]] bool Ready() const { return m_pipeline != nullptr; }
        void TallyMemory(GpuMemoryTally& tally) const;

        // This frame's: `bodies` (RIPPLE_MAX_BODIES at most count) pushing, `dt` seconds on. Returns
        // which map to read (ShaderMap), or -1 when there is none: nothing in the water for kWakeSettle
        // seconds, or `dt` 0 with none kept.
        int Update(nvrhi::ICommandList* commandList, const donut::math::float2& origin, const std::vector<shader::RippleBody>& bodies, float dt,
            Profiler* profiler);
        // No wakes wanted (the Water's Wakes off, no simulated water): the next Update starts from flat water.
        void Forget() { m_fresh = true; m_quiet = kWakeSettle; m_readable = -1; }
        [[nodiscard]] int Readable() const { return m_readable; }
        [[nodiscard]] donut::math::float2 Origin() const { return m_origin; }
        [[nodiscard]] nvrhi::ITexture* ShaderMap(int which) const { return m_maps[size_t(which)]; }

    private:
        nvrhi::DeviceHandle m_device;
        std::shared_ptr<donut::engine::ShaderFactory> m_shaderFactory;
        nvrhi::BindingLayoutHandle m_layout;
        nvrhi::ComputePipelineHandle m_pipeline;
        std::array<nvrhi::TextureHandle, 2> m_maps;   // height (metres) and its rise (metres a second)
        nvrhi::BufferHandle m_bodies;
        std::array<nvrhi::BindingSetHandle, 2> m_sets;   // by the map written
        donut::math::float2 m_origin = { 0.f, 0.f };
        int m_next = 0;
        int m_readable = -1;
        bool m_fresh = true;
        float m_quiet = kWakeSettle;   // seconds since anything pushed
    };
}
