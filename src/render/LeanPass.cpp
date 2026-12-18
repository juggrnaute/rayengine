// RayEngine - the lean pass.
// Copyright (c) 2026 RayEngine contributors.

#include "render/LeanPass.h"
#include "render/Zeroed.h"
#include "deform/LeanParameters.h"

#include <donut/engine/ShaderFactory.h>

#include <algorithm>
#include <cstring>

namespace ray
{
    LeanPass::LeanPass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory)
        : m_device(device), m_shaderFactory(std::move(shaderFactory))
    {
        nvrhi::BindingLayoutDesc layout;
        layout.visibility = nvrhi::ShaderType::Compute;
        layout.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(shader::LeanConstants)),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(2),             // the geometry buffer (SceneAccess.hlsli)
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(3),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(4),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(17),            // the materials' and engine's blocks
            nvrhi::BindingLayoutItem::StructuredBuffer_UAV(0),
            nvrhi::BindingLayoutItem::StructuredBuffer_UAV(1),
        };
        m_layout = m_device->createBindingLayout(layout);

        nvrhi::BindingLayoutDesc place;
        place.visibility = nvrhi::ShaderType::Compute;
        place.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(shader::PlaceConstants)),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0),
            nvrhi::BindingLayoutItem::StructuredBuffer_UAV(0),
            nvrhi::BindingLayoutItem::StructuredBuffer_UAV(1),
            nvrhi::BindingLayoutItem::StructuredBuffer_UAV(2),
        };
        m_placeLayout = m_device->createBindingLayout(place);
    }

    bool LeanPass::CreatePipeline()
    {
        m_pipeline = nullptr;
        m_set = nullptr;
        m_placePipeline = nullptr;
        if (nvrhi::ShaderHandle place = m_shaderFactory->CreateShader("rayengine/deform/Place.hlsl", "main", nullptr, nvrhi::ShaderType::Compute))
        {
            nvrhi::ComputePipelineDesc desc;
            desc.CS = place;
            desc.bindingLayouts = { m_placeLayout };
            m_placePipeline = m_device->createComputePipeline(desc);   // (none: placed by uploads, GpuScene)
        }
        nvrhi::ShaderHandle shader = m_shaderFactory->CreateShader("rayengine/deform/Lean.hlsl", "main", nullptr, nvrhi::ShaderType::Compute);
        if (!shader)
            return false;
        nvrhi::ComputePipelineDesc desc;
        desc.CS = shader;
        desc.bindingLayouts = { m_layout };
        m_pipeline = m_device->createComputePipeline(desc);
        return m_pipeline != nullptr;
    }

    void LeanPass::Run(nvrhi::ICommandList* commandList, const Inputs& inputs, Profiler* profiler)
    {
        if (!m_pipeline || inputs.count == 0 || !inputs.restInstances || !inputs.leanList || !inputs.instances || !inputs.tlasInstances
            || !inputs.geometry || !inputs.surfaceProperties)
            return;
        GpuScope timing(profiler, commandList, "Lean");
        // The set again only when the buffers change (the scene or its leaning instances changed).
        const bool same = m_set && m_setFor.restInstances == inputs.restInstances && m_setFor.leanList == inputs.leanList
            && m_setFor.instances == inputs.instances && m_setFor.tlasInstances == inputs.tlasInstances
            && m_setFor.geometry == inputs.geometry && m_setFor.surfaceProperties == inputs.surfaceProperties;
        if (!same)
        {
            nvrhi::BindingSetDesc set;
            set.bindings = {
                nvrhi::BindingSetItem::PushConstants(0, sizeof(shader::LeanConstants)),
                nvrhi::BindingSetItem::RawBuffer_SRV(2, inputs.geometry),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(3, inputs.restInstances),
                nvrhi::BindingSetItem::StructuredBuffer_SRV(4, inputs.leanList),
                nvrhi::BindingSetItem::RawBuffer_SRV(17, inputs.surfaceProperties),
                nvrhi::BindingSetItem::StructuredBuffer_UAV(0, inputs.instances),
                nvrhi::BindingSetItem::StructuredBuffer_UAV(1, inputs.tlasInstances),
            };
            m_set = m_device->createBindingSet(set, m_layout);
            m_setFor = inputs;
        }
        nvrhi::ComputeState state;
        state.pipeline = m_pipeline;
        state.bindings = { m_set };
        commandList->setComputeState(state);
        shader::LeanConstants constants = Zeroed<shader::LeanConstants>();
        constants.count = inputs.count;
        if (m_frozenTime >= 0.f)
        {
            const float held = std::max(m_frozenTime, 1e-3f);   // (0 means not held)
            std::memcpy(&constants.frozenTime, &held, sizeof(held));
        }
        constants.view = donut::math::float4(inputs.camera, std::max(inputs.swayDistance, 0.f));
        constants.viewBefore = m_viewBefore;
        constants.viewEarlier = m_viewEarlier;
        m_viewEarlier = m_viewBefore;
        m_viewBefore = constants.view;
        commandList->setPushConstants(&constants, sizeof(constants));
        commandList->dispatch((inputs.count + LEAN_GROUP_SIZE - 1) / LEAN_GROUP_SIZE);
    }

    void LeanPass::Place(nvrhi::ICommandList* commandList, const std::vector<shader::PlacedInstance>& placed, nvrhi::IBuffer* instances,
        nvrhi::IBuffer* tlasInstances, nvrhi::IBuffer* leanPlaced, Profiler* profiler)
    {
        if (!m_placePipeline || placed.empty() || !instances || !tlasInstances)
            return;
        GpuScope timing(profiler, commandList, "Place");
        const size_t bytes = placed.size() * sizeof(shader::PlacedInstance);
        if (!m_placeList || m_placeList->getDesc().byteSize < bytes)
        {
            nvrhi::BufferDesc desc;
            desc.byteSize = std::max<size_t>(bytes * 2, 64 * 1024);
            desc.structStride = sizeof(shader::PlacedInstance);
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "PlacedInstances";
            m_placeList = m_device->createBuffer(desc);
        }
        commandList->writeBuffer(m_placeList, placed.data(), bytes);
        nvrhi::BindingSetDesc set;
        set.bindings = {
            nvrhi::BindingSetItem::PushConstants(0, sizeof(shader::PlaceConstants)),
            nvrhi::BindingSetItem::StructuredBuffer_SRV(0, m_placeList),
            nvrhi::BindingSetItem::StructuredBuffer_UAV(0, instances),
            nvrhi::BindingSetItem::StructuredBuffer_UAV(1, tlasInstances),
            // (Nothing leaning: never written, any buffer of instances will do.)
            nvrhi::BindingSetItem::StructuredBuffer_UAV(2, leanPlaced ? leanPlaced : instances),
        };
        nvrhi::BindingSetHandle bindings = m_device->createBindingSet(set, m_placeLayout);
        nvrhi::ComputeState state;
        state.pipeline = m_placePipeline;
        state.bindings = { bindings };
        commandList->setComputeState(state);
        shader::PlaceConstants constants = Zeroed<shader::PlaceConstants>();
        constants.count = uint32_t(placed.size());
        commandList->setPushConstants(&constants, sizeof(constants));
        commandList->dispatch((uint32_t(placed.size()) + PLACE_GROUP_SIZE - 1) / PLACE_GROUP_SIZE);
    }
}
