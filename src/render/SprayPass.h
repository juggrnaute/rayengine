// RayEngine - spray and mist on the GPU (water realism R5; shaders/water/Spray.hlsl, water/Spray.h):
// a 3D grid of spray over the water round the camera, carried by the wind, fading, added where the
// shore's breaking waves curl and crash. The fog draws it (FogPass reads Result()), so it's lit by
// the sun and every light with shadows.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "water/Spray.h"

#include <donut/core/math/math.h>
#include <nvrhi/nvrhi.h>
#include <array>
#include <memory>

namespace donut::engine { class ShaderFactory; }

namespace ray
{
    class Profiler;

    class GpuMemoryTally;
    class SprayPass
    {
    public:
        // Its images and buffers on the graphics card (the Stats panel's Memory: stats/GpuMemoryTally.h).
        void TallyMemory(GpuMemoryTally& tally) const;
        // `shoreMaps`: the shore's two maps (ShorePass::ShaderMap), for where its waves break.
        SprayPass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory,
            const std::array<nvrhi::ITexture*, 2>& shoreMaps);
        bool CreatePipeline();
        [[nodiscard]] bool Ready() const { return m_pipeline != nullptr; }

        // The grid's corner for a camera at `camera` over water at `waterLevel`: centred on it across
        // (in steps of SPRAY_STEP), from SPRAY_BELOW under the water up.
        static donut::math::float3 OriginFor(const donut::math::float3& camera, float waterLevel);

        // The shore's waves making it (as the engine's block has them; ShorePass::Readable's map).
        struct Shore
        {
            int map = 0;
            donut::math::float2 origin = { 0.f, 0.f };
            float omega = 0.f;
            float amplitude = 0.f;
            donut::math::float2 swellWay = { 0.f, 0.f };
            float curlFootprint = 0.f;   // ShoreSurf's: the lips taken at this spacing (0: no curl)
        };

        // This frame's spray: `dt` seconds on (0: time stands still) with the wind `wind` (x, z, metres
        // a second), at `time` (the shore's waves' moment), Spray Amount `amount`.
        void Update(nvrhi::ICommandList* commandList, const donut::math::float3& origin, float waterLevel, float dt,
            const donut::math::float2& wind, float time, float amount, const Shore& shore, Profiler* profiler);
        // No spray wanted: the next Update starts from none.
        void Forget() { m_fresh = true; m_written = false; }
        [[nodiscard]] bool Written() const { return m_written; }

        // What the fog reads (this frame's, after Update), and where it lies (its corner).
        [[nodiscard]] nvrhi::ITexture* Result() const { return m_result; }
        [[nodiscard]] donut::math::float3 Origin() const { return m_origin; }

    private:
        nvrhi::DeviceHandle m_device;
        std::shared_ptr<donut::engine::ShaderFactory> m_shaderFactory;
        nvrhi::BindingLayoutHandle m_layout;
        nvrhi::ComputePipelineHandle m_pipeline;
        nvrhi::SamplerHandle m_clamp;
        std::array<nvrhi::TextureHandle, 2> m_spray;   // written in turn
        nvrhi::TextureHandle m_result;                 // a copy of the latest, for the fog
        // [w][m]: writes spray w (reading the other), the shore's map m.
        std::array<std::array<nvrhi::BindingSetHandle, 2>, 2> m_sets;
        int m_next = 0;
        bool m_fresh = true;
        bool m_written = false;
        donut::math::float3 m_origin = { 0.f, 0.f, 0.f };
    };
}
