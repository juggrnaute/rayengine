// RayEngine - editor picking.
// Copyright (c) 2026 RayEngine contributors.

#include "render/PickPass.h"
#include "stats/GpuMemoryTally.h"
#include "render/Zeroed.h"

#include <donut/engine/ShaderFactory.h>
#include <algorithm>
#include <cstring>

namespace ray
{
    PickPass::PickPass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory, nvrhi::IBindingLayout* bindlessLayout)
        : m_device(device), m_shaderFactory(std::move(shaderFactory)), m_bindlessLayout(bindlessLayout)
    {
        nvrhi::BindingLayoutDesc layout;
        layout.visibility = nvrhi::ShaderType::Compute;
        layout.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(shader::PickConstants)),
            nvrhi::BindingLayoutItem::RayTracingAccelStruct(0),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(1),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(2),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(3),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(4),
            nvrhi::BindingLayoutItem::StructuredBuffer_UAV(0),
        };
        m_layout = m_device->createBindingLayout(layout);

        nvrhi::BufferDesc rays;
        rays.byteSize = PICK_MAX_RAYS * sizeof(shader::PickRay);
        rays.structStride = sizeof(shader::PickRay);
        rays.initialState = nvrhi::ResourceStates::ShaderResource;
        rays.keepInitialState = true;
        rays.debugName = "PickRays";
        m_rays = m_device->createBuffer(rays);

        nvrhi::BufferDesc desc;
        desc.byteSize = PICK_MAX_RAYS * sizeof(shader::PickResult);
        desc.structStride = sizeof(shader::PickResult);
        desc.canHaveUAVs = true;
        desc.initialState = nvrhi::ResourceStates::UnorderedAccess;
        desc.keepInitialState = true;
        desc.debugName = "PickResult";
        m_result = m_device->createBuffer(desc);

        nvrhi::BufferDesc readback;
        readback.byteSize = PICK_MAX_RAYS * sizeof(shader::PickResult);
        readback.cpuAccess = nvrhi::CpuAccessMode::Read;
        readback.initialState = nvrhi::ResourceStates::CopyDest;
        readback.keepInitialState = true;
        readback.debugName = "PickReadback";
        m_readback = m_device->createBuffer(readback);

        m_done = m_device->createEventQuery();
    }

    bool PickPass::CreatePipeline()
    {
        nvrhi::ShaderHandle shader = m_shaderFactory->CreateShader("rayengine/editor/Pick.hlsl", "main", nullptr, nvrhi::ShaderType::Compute);
        if (!shader)
            return false;
        nvrhi::ComputePipelineDesc desc;
        desc.CS = shader;
        desc.bindingLayouts = { m_layout, m_bindlessLayout };
        m_pipeline = m_device->createComputePipeline(desc);
        return m_pipeline != nullptr;
    }

    void PickPass::Record(nvrhi::ICommandList* commandList, const Scene& scene, const std::vector<shader::PickRay>& rays,
        const std::vector<uint32_t>& ignore)
    {
        if (!m_pipeline || !scene.tlas || !scene.instances || !scene.geometry || !scene.bindless || rays.empty())
            return;
        const uint32_t count = uint32_t(std::min<size_t>(rays.size(), PICK_MAX_RAYS));
        // The ignore list: at least one word, so there is always a buffer to bind.
        const size_t words = std::max<size_t>(ignore.size(), 1);
        if (!m_ignore || words > m_ignoreCapacity)
        {
            m_ignoreCapacity = std::max(words, m_ignoreCapacity * 2);
            nvrhi::BufferDesc desc;
            desc.byteSize = m_ignoreCapacity * sizeof(uint32_t);
            desc.structStride = sizeof(uint32_t);
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "PickIgnore";
            m_ignore = m_device->createBuffer(desc);
        }
        commandList->writeBuffer(m_rays, rays.data(), count * sizeof(shader::PickRay));
        if (!ignore.empty())
            commandList->writeBuffer(m_ignore, ignore.data(), ignore.size() * sizeof(uint32_t));

        nvrhi::BindingSetDesc setDesc;
        setDesc.bindings = {
            nvrhi::BindingSetItem::PushConstants(0, sizeof(shader::PickConstants)),
            nvrhi::BindingSetItem::RayTracingAccelStruct(0, scene.tlas),
            nvrhi::BindingSetItem::StructuredBuffer_SRV(1, scene.instances),
            nvrhi::BindingSetItem::RawBuffer_SRV(2, scene.geometry),
            nvrhi::BindingSetItem::StructuredBuffer_SRV(3, m_rays),
            nvrhi::BindingSetItem::StructuredBuffer_SRV(4, m_ignore),
            nvrhi::BindingSetItem::StructuredBuffer_UAV(0, m_result),
        };
        nvrhi::BindingSetHandle set = m_device->createBindingSet(setDesc, m_layout);

        shader::PickConstants constants = Zeroed<shader::PickConstants>();
        constants.rayCount = count;
        constants.ignoreWords = uint32_t(ignore.size());
        nvrhi::ComputeState state;
        state.pipeline = m_pipeline;
        state.bindings = { set, scene.bindless };
        commandList->setComputeState(state);
        commandList->setPushConstants(&constants, sizeof(constants));
        commandList->dispatch((count + PICK_GROUP_SIZE - 1) / PICK_GROUP_SIZE, 1, 1);
        commandList->copyBuffer(m_readback, 0, m_result, 0, count * sizeof(shader::PickResult));
        m_recorded = true;
        m_recordedRays = count;
    }

    void PickPass::Submitted()
    {
        if (!m_recorded)
            return;
        m_device->resetEventQuery(m_done);
        m_device->setEventQuery(m_done, nvrhi::CommandQueue::Graphics);
        m_recorded = false;
        m_waiting = true;
        m_waitingRays = m_recordedRays;
    }

    bool PickPass::Poll(std::vector<shader::PickResult>& results)
    {
        if (!m_waiting || !m_device->pollEventQuery(m_done))
            return false;
        m_waiting = false;
        const void* data = m_device->mapBuffer(m_readback, nvrhi::CpuAccessMode::Read);
        if (!data)
            return false;
        results.resize(m_waitingRays);
        std::memcpy(results.data(), data, m_waitingRays * sizeof(shader::PickResult));
        m_device->unmapBuffer(m_readback);
        return true;
    }

    void PickPass::TallyMemory(GpuMemoryTally& tally) const
    {
        tally.AddAll(memory::kEditor, m_rays, m_ignore, m_result);
    }
}
