// RayEngine - wakes and rings on the GPU (RipplePass.h).
// Copyright (c) 2026 RayEngine contributors.

#include "render/RipplePass.h"

#include "stats/GpuMemoryTally.h"
#include "stats/Profiler.h"

#include <donut/engine/ShaderFactory.h>

#include <algorithm>
#include <cmath>

namespace ray
{
    namespace
    {
        struct PassConstants
        {
            donut::math::int2 moved;
            float dt;
            uint32_t bodies;
            uint32_t fresh;
            uint32_t pad;
            donut::math::float2 origin;
        };
        static_assert(sizeof(PassConstants) == 32, "RipplePassConstants in water/Ripples.hlsl");
        static_assert(sizeof(shader::RippleBody) == 32, "RippleBody in water/Ripples.h");
    }

    RipplePass::RipplePass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory)
        : m_device(device), m_shaderFactory(std::move(shaderFactory))
    {
        nvrhi::BindingLayoutDesc layout;
        layout.visibility = nvrhi::ShaderType::Compute;
        layout.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(PassConstants)),
            nvrhi::BindingLayoutItem::Texture_SRV(0),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(1),
            nvrhi::BindingLayoutItem::Texture_UAV(0),
        };
        m_layout = m_device->createBindingLayout(layout);

        nvrhi::TextureDesc desc;
        desc.width = RIPPLE_N;
        desc.height = RIPPLE_N;
        desc.format = nvrhi::Format::RG16_FLOAT;
        desc.isUAV = true;
        desc.initialState = nvrhi::ResourceStates::ShaderResource;
        desc.keepInitialState = true;
        desc.debugName = "Wakes";
        for (auto& map : m_maps)
            map = m_device->createTexture(desc);

        nvrhi::BufferDesc bodies;
        bodies.byteSize = sizeof(shader::RippleBody) * RIPPLE_MAX_BODIES;
        bodies.structStride = sizeof(shader::RippleBody);
        bodies.initialState = nvrhi::ResourceStates::ShaderResource;
        bodies.keepInitialState = true;
        bodies.debugName = "WakeBodies";
        m_bodies = m_device->createBuffer(bodies);

        for (int write = 0; write < 2; ++write)
        {
            nvrhi::BindingSetDesc bindings;
            bindings.bindings = {
                nvrhi::BindingSetItem::PushConstants(0, sizeof(PassConstants)),
                nvrhi::BindingSetItem::Texture_SRV(0, m_maps[size_t(1 - write)]),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(1, m_bodies),
                nvrhi::BindingSetItem::Texture_UAV(0, m_maps[size_t(write)]),
            };
            m_sets[size_t(write)] = m_device->createBindingSet(bindings, m_layout);
        }
    }

    bool RipplePass::CreatePipeline()
    {
        nvrhi::ShaderHandle shader = m_shaderFactory->CreateShader("rayengine/water/Ripples.hlsl", "main", nullptr, nvrhi::ShaderType::Compute);
        if (!shader)
            return false;
        nvrhi::ComputePipelineDesc desc;
        desc.CS = shader;
        desc.bindingLayouts = { m_layout };
        m_pipeline = m_device->createComputePipeline(desc);
        return m_pipeline != nullptr;
    }

    int RipplePass::Update(nvrhi::ICommandList* commandList, const donut::math::float2& origin, const std::vector<shader::RippleBody>& bodies, float dt,
        Profiler* profiler)
    {
        if (!m_pipeline)
            return -1;
        const uint32_t count = uint32_t(std::min(bodies.size(), size_t(RIPPLE_MAX_BODIES)));
        m_quiet = count > 0 ? 0.f : m_quiet + std::max(dt, 0.f);
        if (m_quiet >= kWakeSettle)
        {
            // Flat again: no map, nothing run, and the next thing in the water starts afresh.
            m_fresh = true;
            m_readable = -1;
            return -1;
        }
        float each = 0.f;
        const int steps = WakeStepsFor(dt, each);
        if (steps == 0)
            return m_readable;   // (time stands still: what there is, as it is)
        GpuScope timing(profiler, commandList, "Wakes");
        if (count > 0)
            commandList->writeBuffer(m_bodies, bodies.data(), sizeof(shader::RippleBody) * count);
        const float step = RIPPLE_CELL;
        donut::math::int2 moved(int(std::lround((origin.x - m_origin.x) / step)), int(std::lround((origin.y - m_origin.y) / step)));
        for (int i = 0; i < steps; ++i)
        {
            const int write = m_next;
            PassConstants constants = {};
            constants.moved = i == 0 ? moved : donut::math::int2(0, 0);
            constants.dt = each;
            constants.bodies = count;
            constants.fresh = m_fresh ? 1u : 0u;
            constants.origin = origin;
            nvrhi::ComputeState state;
            state.pipeline = m_pipeline;
            state.bindings = { m_sets[size_t(write)] };
            commandList->setComputeState(state);
            commandList->setPushConstants(&constants, sizeof(constants));
            commandList->dispatch((RIPPLE_N + 7) / 8, (RIPPLE_N + 7) / 8);
            // (Read by the next step, and through the bindless table by the passes after, which nvrhi doesn't track.)
            commandList->setTextureState(m_maps[size_t(write)], nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
            commandList->commitBarriers();
            m_fresh = false;
            m_next = 1 - write;
            m_readable = write;
        }
        m_origin = origin;
        return m_readable;
    }

    void RipplePass::TallyMemory(GpuMemoryTally& tally) const
    {
        tally.AddAll(memory::kWater, m_maps);
    }
}
