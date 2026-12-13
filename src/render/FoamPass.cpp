// RayEngine - living foam on the GPU.
// Copyright (c) 2026 RayEngine contributors.

#include "render/FoamPass.h"
#include "stats/GpuMemoryTally.h"

#include "render/OceanPass.h"
#include "stats/Profiler.h"

#include <donut/engine/ShaderFactory.h>

#include <cmath>

namespace ray
{
    namespace
    {
        struct PassConstants
        {
            donut::math::float2 origin;
            donut::math::float2 previousOrigin;
            donut::math::float2 drift;
            float dt;
            float threshold;
            float lifetime;
            uint32_t fresh;
            float time;
            uint32_t shoreOn;
            donut::math::float2 shoreOrigin;
            float shoreOmega;
            float shoreAmplitude;
            donut::math::float2 shoreSwellWay;
            donut::math::float2 swashOrigin;
            uint32_t swashOn;
            float breakingDepth;
            uint32_t wakeOn;
            float wakeFoam;
        };
        static_assert(sizeof(PassConstants) == 96, "FoamPassConstants in water/Foam.hlsl");
    }

    FoamPass::FoamPass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory, const OceanPass& ocean,
        const std::array<nvrhi::ITexture*, 2>& shoreMaps, const std::array<nvrhi::ITexture*, 2>& swashMaps,
        const std::array<nvrhi::ITexture*, 2>& wakeMaps)
        : m_device(device), m_shaderFactory(std::move(shaderFactory))
    {
        nvrhi::BindingLayoutDesc layout;
        layout.visibility = nvrhi::ShaderType::Compute;
        layout.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(PassConstants)),
            nvrhi::BindingLayoutItem::Texture_SRV(0),
            nvrhi::BindingLayoutItem::Texture_SRV(1),
            nvrhi::BindingLayoutItem::Texture_SRV(2),
            nvrhi::BindingLayoutItem::Texture_SRV(3),
            nvrhi::BindingLayoutItem::Texture_SRV(4),
            nvrhi::BindingLayoutItem::Texture_SRV(5),
            nvrhi::BindingLayoutItem::Texture_SRV(6),
            nvrhi::BindingLayoutItem::Texture_SRV(7),
            nvrhi::BindingLayoutItem::Texture_SRV(8),
            nvrhi::BindingLayoutItem::Texture_SRV(9),
            nvrhi::BindingLayoutItem::Sampler(0),
            nvrhi::BindingLayoutItem::Sampler(1),
            nvrhi::BindingLayoutItem::Texture_UAV(0),
        };
        m_layout = m_device->createBindingLayout(layout);

        nvrhi::SamplerDesc sampler;
        sampler.setAllFilters(true);
        sampler.setAllAddressModes(nvrhi::SamplerAddressMode::Wrap);
        m_wrap = m_device->createSampler(sampler);
        sampler.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
        m_clamp = m_device->createSampler(sampler);

        nvrhi::TextureDesc desc;
        desc.width = FOAM_N;
        desc.height = FOAM_N;
        desc.format = nvrhi::Format::R16_FLOAT;
        desc.isUAV = true;
        desc.initialState = nvrhi::ResourceStates::ShaderResource;
        desc.keepInitialState = true;
        desc.debugName = "Foam";
        for (auto& texture : m_foam)
            texture = m_device->createTexture(desc);

        for (int write = 0; write < 2; ++write)
            for (int set = 0; set < 2; ++set)
                for (int shore = 0; shore < 2; ++shore)
                    for (int swash = 0; swash < 2; ++swash)
                        for (int wake = 0; wake < 2; ++wake)
            {
                nvrhi::BindingSetDesc bindings;
                bindings.bindings = {
                    nvrhi::BindingSetItem::PushConstants(0, sizeof(PassConstants)),
                    nvrhi::BindingSetItem::Texture_SRV(0, m_foam[1 - write]),
                    nvrhi::BindingSetItem::Texture_SRV(1, ocean.Displacement(set, 0)),
                    nvrhi::BindingSetItem::Texture_SRV(2, ocean.Displacement(set, 1)),
                    nvrhi::BindingSetItem::Texture_SRV(3, ocean.Displacement(set, 2)),
                    nvrhi::BindingSetItem::Texture_SRV(4, ocean.Slopes(set, 0)),
                    nvrhi::BindingSetItem::Texture_SRV(5, ocean.Slopes(set, 1)),
                    nvrhi::BindingSetItem::Texture_SRV(6, ocean.Slopes(set, 2)),
                    nvrhi::BindingSetItem::Texture_SRV(7, shoreMaps[shore]),
                    nvrhi::BindingSetItem::Texture_SRV(8, swashMaps[swash]),
                    nvrhi::BindingSetItem::Texture_SRV(9, wakeMaps[wake]),
                    nvrhi::BindingSetItem::Sampler(0, m_wrap),
                    nvrhi::BindingSetItem::Sampler(1, m_clamp),
                    nvrhi::BindingSetItem::Texture_UAV(0, m_foam[write]),
                };
                m_sets[write][set][shore][swash][wake] = m_device->createBindingSet(bindings, m_layout);
            }
    }

    bool FoamPass::CreatePipeline()
    {
        nvrhi::ShaderHandle shader = m_shaderFactory->CreateShader("rayengine/water/Foam.hlsl", "main", nullptr, nvrhi::ShaderType::Compute);
        if (!shader)
            return false;
        nvrhi::ComputePipelineDesc desc;
        desc.CS = shader;
        desc.bindingLayouts = { m_layout };
        m_pipeline = m_device->createComputePipeline(desc);
        return m_pipeline != nullptr;
    }

    donut::math::float2 FoamPass::OriginFor(const donut::math::float3& camera, const donut::math::float2& drift)
    {
        const float cell = FOAM_AREA / float(FOAM_N);
        return donut::math::float2(std::floor((camera.x - drift.x - 0.5f * FOAM_AREA) / cell) * cell,
            std::floor((camera.z - drift.y - 0.5f * FOAM_AREA) / cell) * cell);
    }

    int FoamPass::Update(nvrhi::ICommandList* commandList, int oceanSet, const donut::math::float2& origin, float dt,
        const donut::math::float2& drift, float threshold, float lifetime, float time, const Shore& shore, const Swash& swash, const Wake& wake, Profiler* profiler)
    {
        if (!m_pipeline)
            return -1;
        GpuScope timing(profiler, commandList, "Foam");
        const int write = m_next;
        PassConstants constants = {};
        constants.origin = origin;
        constants.previousOrigin = m_previousOrigin;
        constants.drift = drift;
        constants.dt = dt;
        constants.threshold = threshold;
        constants.lifetime = lifetime;
        constants.fresh = m_fresh ? 1u : 0u;
        constants.time = time;
        constants.shoreOn = shore.on ? 1u : 0u;
        constants.shoreOrigin = shore.origin;
        constants.shoreOmega = shore.omega;
        constants.shoreAmplitude = shore.amplitude;
        constants.shoreSwellWay = shore.swellWay;
        constants.swashOn = swash.on ? 1u : 0u;
        constants.swashOrigin = swash.origin;
        constants.breakingDepth = swash.on ? swash.breakingDepth : 0.f;
        constants.wakeOn = wake.on ? 1u : 0u;
        constants.wakeFoam = wake.foam;
        nvrhi::ComputeState state;
        state.pipeline = m_pipeline;
        state.bindings = { m_sets[write][oceanSet & 1][shore.map & 1][swash.map & 1][wake.map & 1] };
        commandList->setComputeState(state);
        commandList->setPushConstants(&constants, sizeof(constants));
        commandList->dispatch((FOAM_N + 7) / 8, (FOAM_N + 7) / 8);
        // (Read through the bindless table by the passes after, which nvrhi doesn't track.)
        commandList->setTextureState(m_foam[write], nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        commandList->commitBarriers();
        m_previousOrigin = origin;
        m_fresh = false;
        m_next = 1 - write;
        return write;
    }

    void FoamPass::TallyMemory(GpuMemoryTally& tally) const
    {
        tally.AddAll(memory::kWater, m_foam);
    }
}
