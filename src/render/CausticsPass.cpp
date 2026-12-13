// RayEngine - caustics on the GPU.
// Copyright (c) 2026 RayEngine contributors.

#include "render/CausticsPass.h"
#include "stats/GpuMemoryTally.h"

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
            donut::math::float2 jitter;
            uint32_t fresh;
            float spacing;
            donut::math::float2 start;
            donut::math::uint2 count;
            donut::math::float3 sun;
            float pad1;
        };
        static_assert(sizeof(PassConstants) == 64, "CausticsPassConstants in water/Caustics.hlsl");

        float Halton(uint32_t i, uint32_t base)
        {
            float f = 1.f, r = 0.f;
            for (; i > 0; i /= base)
            {
                f /= float(base);
                r += f * float(i % base);
            }
            return r;
        }
    }

    CausticsPass::CausticsPass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory, nvrhi::IBindingLayout* bindlessLayout)
        : m_device(device), m_shaderFactory(std::move(shaderFactory)), m_bindlessLayout(bindlessLayout)
    {
        nvrhi::BindingLayoutDesc layout;
        layout.visibility = nvrhi::ShaderType::Compute;
        layout.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(PassConstants)),
            nvrhi::BindingLayoutItem::Texture_SRV(1),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(17),
            nvrhi::BindingLayoutItem::Sampler(0),
            nvrhi::BindingLayoutItem::Texture_UAV(0),
            nvrhi::BindingLayoutItem::Texture_UAV(1),
        };
        m_layout = m_device->createBindingLayout(layout);

        nvrhi::SamplerDesc sampler;
        sampler.setAllFilters(true);
        sampler.setAllAddressModes(nvrhi::SamplerAddressMode::Wrap);   // (the sea's waves repeat; the map's reads clamp themselves)
        m_sampler = m_device->createSampler(sampler);

        nvrhi::TextureDesc desc;
        desc.width = CAUSTIC_N;
        desc.height = CAUSTIC_N;
        desc.isUAV = true;
        desc.initialState = nvrhi::ResourceStates::UnorderedAccess;
        desc.keepInitialState = true;
        desc.format = nvrhi::Format::R32_UINT;
        desc.debugName = "CausticLight";
        m_light = m_device->createTexture(desc);
        desc.initialState = nvrhi::ResourceStates::ShaderResource;
        desc.format = nvrhi::Format::RG16_FLOAT;
        desc.debugName = "Caustics";
        for (auto& map : m_maps)
            map = m_device->createTexture(desc);
    }

    bool CausticsPass::CreatePipelines()
    {
        auto create = [&](const char* entry) -> nvrhi::ComputePipelineHandle {
            nvrhi::ShaderHandle shader = m_shaderFactory->CreateShader("rayengine/water/Caustics.hlsl", entry, nullptr, nvrhi::ShaderType::Compute);
            if (!shader)
                return nullptr;
            nvrhi::ComputePipelineDesc desc;
            desc.CS = shader;
            desc.bindingLayouts = { m_layout, m_bindlessLayout };
            return m_device->createComputePipeline(desc);
        };
        m_photons = create("Photons");
        m_resolve = create("Resolve");
        return Ready();
    }

    donut::math::float2 CausticsPass::OriginFor(const donut::math::float3& camera)
    {
        const float texel = CAUSTIC_AREA / float(CAUSTIC_N);
        return donut::math::float2(std::floor((camera.x - 0.5f * CAUSTIC_AREA) / texel) * texel, std::floor((camera.z - 0.5f * CAUSTIC_AREA) / texel) * texel);
    }

    void CausticsPass::Update(nvrhi::ICommandList* commandList, nvrhi::IBuffer* surfaceProperties, nvrhi::IDescriptorTable* bindless,
        const donut::math::float2& origin, const donut::math::float3& sun, uint32_t frame, Profiler* profiler)
    {
        if (!Ready() || !surfaceProperties || !bindless)
            return;
        if (surfaceProperties != m_setsFor)
        {
            for (int t = 0; t < 2; ++t)
            {
                nvrhi::BindingSetDesc set;
                set.bindings = {
                    nvrhi::BindingSetItem::PushConstants(0, sizeof(PassConstants)),
                    nvrhi::BindingSetItem::Texture_SRV(1, m_maps[1 - t]),
                    nvrhi::BindingSetItem::RawBuffer_SRV(17, surfaceProperties),
                    nvrhi::BindingSetItem::Sampler(0, m_sampler),
                    nvrhi::BindingSetItem::Texture_UAV(0, m_light),
                    nvrhi::BindingSetItem::Texture_UAV(1, m_maps[t]),
                };
                m_sets[t] = m_device->createBindingSet(set, m_layout);
            }
            m_setsFor = surfaceProperties;
        }
        GpuScope timing(profiler, commandList, "Caustics");
        if (m_fresh)
            commandList->clearTextureUInt(m_light, nvrhi::AllSubresources, 0u);   // (Resolve clears it after)
        const int target = m_written ? 1 - m_readable : m_readable;   // (the map not being read this frame)
        PassConstants constants = {};
        constants.origin = origin;
        constants.previousOrigin = m_origin;
        constants.jitter = donut::math::float2(Halton(frame % 64 + 1, 2), Halton(frame % 64 + 1, 3));
        constants.fresh = m_fresh ? 1u : 0u;
        constants.spacing = m_halfRays ? CAUSTIC_SPACING_HALF : CAUSTIC_SPACING;
        constants.sun = sun;
        // (From further out on the sun's side: its light comes in at a slant.)
        donut::math::uint2 count;
        shader::CausticLaunch(origin, shader::CausticSpread(-sun, donut::math::float3(0.f, 1.f, 0.f)), constants.spacing, constants.start, count);
        constants.count = count;
        nvrhi::ComputeState state;
        state.bindings = { m_sets[target], bindless };
        state.pipeline = m_photons;
        commandList->setComputeState(state);
        commandList->setPushConstants(&constants, sizeof(constants));
        commandList->dispatch((count.x + 7) / 8, (count.y + 7) / 8);
        // (Same bindings: the rays' adding up must land before Resolve reads it.)
        commandList->setTextureState(m_light, nvrhi::AllSubresources, nvrhi::ResourceStates::UnorderedAccess);
        commandList->commitBarriers();
        state.pipeline = m_resolve;
        commandList->setComputeState(state);
        commandList->setPushConstants(&constants, sizeof(constants));
        commandList->dispatch((CAUSTIC_N + 7) / 8, (CAUSTIC_N + 7) / 8);
        // (Read through the bindless table by the passes after, which nvrhi doesn't track.)
        commandList->setTextureState(m_maps[target], nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        commandList->commitBarriers();
        m_readable = target;
        m_readableOrigin = origin;
        m_origin = origin;
        m_fresh = false;
        m_written = true;
    }

    void CausticsPass::TallyMemory(GpuMemoryTally& tally) const
    {
        tally.AddAll(memory::kWater, m_light, m_maps);
    }
}
