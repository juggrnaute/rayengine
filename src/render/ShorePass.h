// RayEngine - the shore map on the GPU (water realism R4a; shaders/water/Shore.hlsl, water/Shore.h):
// how deep the water round the camera is (rays down through the scene, again when the map moves or
// the scene changes) and how long a wave crest takes from each point to the shore (relaxed a few
// steps every frame), for the water shaders' waves near a shore (surface/Ocean.hlsli's OceanShore)
// and the foam where they break (water/Foam.hlsl).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "water/Shore.h"

#include <donut/core/math/math.h>
#include <nvrhi/nvrhi.h>
#include <array>
#include <memory>

namespace donut::engine { class ShaderFactory; }

namespace ray
{
    class Profiler;

    class GpuMemoryTally;
    class ShorePass
    {
    public:
        // Its images and buffers on the graphics card (the Stats panel's Memory: stats/GpuMemoryTally.h).
        void TallyMemory(GpuMemoryTally& tally) const;
        // Lets go of what it last bound of the scene (its binding sets hold the scene's TLAS, which holds
        // every BLAS): called when the scene is rebuilt, so a pass that doesn't run in the new one (no
        // water, no particles) doesn't keep the old one's on the graphics card (2026-11-05: 1 GB
        // "Not counted" after a big scene and back to an empty one).
        void ForgetScene();
        ShorePass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory);
        bool CreatePipelines();
        [[nodiscard]] bool Ready() const { return m_depth && m_relax && m_finish; }

        // The map's corner for a camera at `camera`: centred on it, moving in steps of 16 m (the
        // depths are traced again at each step).
        static donut::math::float2 OriginFor(const donut::math::float3& camera);

        // This frame's map, after the scene's acceleration structure `tlas` is built: depths traced
        // again when `origin` moved, `sceneVersion` changed, the water's level or the swell's turning
        // rate `omega` changed, or every few seconds (an edited rock); then travel times relaxed.
        void Update(nvrhi::ICommandList* commandList, nvrhi::rt::IAccelStruct* tlas, const donut::math::float2& origin,
            float waterLevel, float omega, uint64_t sceneVersion, double time, Profiler* profiler);
        // No shore map wanted (no simulated sea, or Shore Waves off): the next Update starts afresh.
        void Forget() { m_fresh = true; m_written = false; }
        // Whether a map for the shaders is ready (at least one Update since Forget).
        [[nodiscard]] bool Written() const { return m_written; }
        // The shaders' map ready to read this frame (0 or 1: the last Update's; the next writes the
        // other, so this frame's passes all read the same one), and where it lies (its corner).
        [[nodiscard]] int Readable() const { return m_readable; }
        [[nodiscard]] donut::math::float2 Origin() const { return m_readableOrigin; }

        [[nodiscard]] nvrhi::ITexture* ShaderMap(int which) const { return m_shaders[which]; }

    private:
        void MakeSets(nvrhi::rt::IAccelStruct* tlas);

        nvrhi::DeviceHandle m_device;
        std::shared_ptr<donut::engine::ShaderFactory> m_shaderFactory;
        nvrhi::BindingLayoutHandle m_layout;
        nvrhi::ComputePipelineHandle m_depth, m_relax, m_finish;
        std::array<nvrhi::TextureHandle, 2> m_maps;   // depth and travel time, written in turn
        std::array<nvrhi::TextureHandle, 2> m_shaders;   // what the water shaders read, written in turn
        // [a][t]: reads map a, writes map 1 - a, and (Finish) the shaders' map t.
        std::array<std::array<nvrhi::BindingSetHandle, 2>, 2> m_sets;
        nvrhi::rt::IAccelStruct* m_setsFor = nullptr;
        int m_current = 0;          // the map holding the latest travel times
        bool m_fresh = true;
        bool m_written = false;
        donut::math::float2 m_origin = { 0.f, 0.f };          // the travel-time maps'
        int m_readable = 0;
        donut::math::float2 m_readableOrigin = { 0.f, 0.f };
        float m_waterLevel = 0.f, m_omega = 0.f;
        uint64_t m_sceneVersion = 0;
        double m_tracedAt = -1.0e9;
};
}
