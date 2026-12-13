// RayEngine - spray and mist on the GPU.
// Copyright (c) 2026 RayEngine contributors.

#include "render/SprayPass.h"
#include "stats/GpuMemoryTally.h"

#include "stats/Profiler.h"

#include <donut/engine/ShaderFactory.h>

#include <cmath>

namespace ray
{
    namespace
    {
        using PassConstants = shader::SprayPassConstants;
        static_assert(sizeof(PassConstants) == 80, "SprayPassConstants (water/Spray.h) as a push constant");
    }

    SprayPass::SprayPass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory,
        const std::array<nvrhi::ITexture*, 2>& shoreMaps)
        : m_device(device), m_shaderFactory(std::move(shaderFactory))
    {
        nvrhi::BindingLayoutDesc layout;
        layout.visibility = nvrhi::ShaderType::Compute;
        layout.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(PassConstants)),
            nvrhi::BindingLayoutItem::Texture_SRV(0),
            nvrhi::BindingLayoutItem::Texture_SRV(1),
            nvrhi::BindingLayoutItem::Sampler(0),
            nvrhi::BindingLayoutItem::Texture_UAV(0),
        };
        m_layout = m_device->createBindingLayout(layout);

        nvrhi::SamplerDesc sampler;
        sampler.setAllFilters(true);
        sampler.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
        m_clamp = m_device->createSampler(sampler);

        nvrhi::TextureDesc desc;
        desc.dimension = nvrhi::TextureDimension::Texture3D;
        desc.width = SPRAY_NX;
        desc.height = SPRAY_NY;
        desc.depth = SPRAY_NZ;
        desc.format = nvrhi::Format::R16_FLOAT;
        desc.isUAV = true;
        desc.initialState = nvrhi::ResourceStates::ShaderResource;
        desc.keepInitialState = true;
        desc.debugName = "Spray";
        for (auto& texture : m_spray)
            texture = m_device->createTexture(desc);
        desc.isUAV = false;
        desc.debugName = "SprayForFog";
        m_result = m_device->createTexture(desc);

        for (int w = 0; w < 2; ++w)
            for (int m = 0; m < 2; ++m)
            {
                nvrhi::BindingSetDesc set;
                set.bindings = {
                    nvrhi::BindingSetItem::PushConstants(0, sizeof(PassConstants)),
                    nvrhi::BindingSetItem::Texture_SRV(0, m_spray[1 - w]),
                    nvrhi::BindingSetItem::Texture_SRV(1, shoreMaps[m]),
                    nvrhi::BindingSetItem::Sampler(0, m_clamp),
                    nvrhi::BindingSetItem::Texture_UAV(0, m_spray[w]),
                };
                m_sets[w][m] = m_device->createBindingSet(set, m_layout);
            }
    }

    bool SprayPass::CreatePipeline()
    {
        nvrhi::ShaderHandle shader = m_shaderFactory->CreateShader("rayengine/water/Spray.hlsl", "main", nullptr, nvrhi::ShaderType::Compute);
        if (!shader)
            return false;
        nvrhi::ComputePipelineDesc desc;
        desc.CS = shader;
        desc.bindingLayouts = { m_layout };
        m_pipeline = m_device->createComputePipeline(desc);
        return m_pipeline != nullptr;
    }

    donut::math::float3 SprayPass::OriginFor(const donut::math::float3& camera, float waterLevel)
    {
        return shader::SprayOrigin(camera.x, camera.z, waterLevel);
    }

    void SprayPass::Update(nvrhi::ICommandList* commandList, const donut::math::float3& origin, float waterLevel, float dt,
        const donut::math::float2& wind, float time, float amount, const Shore& shore, Profiler* profiler)
    {
        if (!m_pipeline)
            return;
        GpuScope timing(profiler, commandList, "Spray");
        // (A new water level: the old spray was over another sea.)
        if (std::abs(origin.y - m_origin.y) > 1e-4f)
            m_fresh = true;
        PassConstants constants = {};
        constants.origin = origin;
        constants.dt = dt;
        constants.previousOrigin = m_origin;
        constants.fresh = m_fresh ? 1u : 0u;
        constants.wind = wind;
        constants.waterLevel = waterLevel;
        constants.amount = amount;
        constants.shoreOrigin = shore.origin;
        constants.shoreSwellWay = shore.swellWay;
        constants.shoreOmega = shore.omega;
        constants.shoreAmplitude = shore.amplitude;
        constants.time = time;
        constants.curlFootprint = shore.curlFootprint;
        const int write = m_next;
        nvrhi::ComputeState state;
        state.pipeline = m_pipeline;
        state.bindings = { m_sets[write][shore.map & 1] };
        commandList->setComputeState(state);
        commandList->setPushConstants(&constants, sizeof(constants));
        commandList->dispatch((SPRAY_NX + 7) / 8, 1, (SPRAY_NZ + 7) / 8);   // (a thread a column)
        // (The fog's binding set keeps one texture: this frame's spray copied into it.)
        commandList->copyTexture(m_result, nvrhi::TextureSlice(), m_spray[write], nvrhi::TextureSlice());
        m_origin = origin;
        m_fresh = false;
        m_written = true;
        m_next = 1 - write;
    }

    void SprayPass::TallyMemory(GpuMemoryTally& tally) const
    {
        tally.AddAll(memory::kWater, m_spray, m_result);
    }
}
