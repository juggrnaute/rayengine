// RayEngine - the selection outline.
// Copyright (c) 2026 RayEngine contributors.

#include "render/SelectionOutlinePass.h"
#include "stats/GpuMemoryTally.h"
#include "render/Zeroed.h"

#include <donut/engine/ShaderFactory.h>
#include <algorithm>
#include <cmath>

using namespace donut::math;

namespace ray
{
    SelectionOutlinePass::SelectionOutlinePass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory)
        : m_device(device), m_shaderFactory(std::move(shaderFactory))
    {
        nvrhi::BindingLayoutDesc ids;
        ids.visibility = nvrhi::ShaderType::Compute;
        ids.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(shader::OutlineConstants)),
            nvrhi::BindingLayoutItem::RayTracingAccelStruct(0),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(1),
            nvrhi::BindingLayoutItem::Texture_UAV(0),
        };
        m_idsLayout = m_device->createBindingLayout(ids);

        nvrhi::BindingLayoutDesc outline;
        outline.visibility = nvrhi::ShaderType::Compute;
        outline.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(shader::OutlineConstants)),
            nvrhi::BindingLayoutItem::Texture_SRV(0),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(1),
            nvrhi::BindingLayoutItem::Texture_SRV(2),
            nvrhi::BindingLayoutItem::Texture_UAV(0),
        };
        m_outlineLayout = m_device->createBindingLayout(outline);
    }

    bool SelectionOutlinePass::CreatePipelines()
    {
        auto create = [&](const char* path, nvrhi::IBindingLayout* layout) -> nvrhi::ComputePipelineHandle {
            nvrhi::ShaderHandle shader = m_shaderFactory->CreateShader(path, "main", nullptr, nvrhi::ShaderType::Compute);
            if (!shader)
                return nullptr;
            nvrhi::ComputePipelineDesc desc;
            desc.CS = shader;
            desc.bindingLayouts = { layout };
            return m_device->createComputePipeline(desc);
        };
        m_idsPipeline = create("rayengine/editor/InstanceIds.hlsl", m_idsLayout);
        m_outlinePipeline = create("rayengine/editor/SelectionOutline.hlsl", m_outlineLayout);
        return m_idsPipeline && m_outlinePipeline;
    }

    void SelectionOutlinePass::SetSelection(const std::vector<uint32_t>& instances, uint32_t instanceCount)
    {
        m_instanceCount = instanceCount;
        m_bits.assign(std::max<size_t>((instanceCount + 31) / 32, 1) * 2, 0u);   // (the colliders' mask after; glass's after that)
        m_geometryCount = 0;
        m_any = false;
        m_anyColliders = false;
        for (uint32_t index : instances)
            if (index < instanceCount)
            {
                m_bits[index >> 5] |= 1u << (index & 31);
                m_any = true;
            }
        m_maskDirty = true;
    }

    void SelectionOutlinePass::SetColliders(const std::vector<uint32_t>& instances)
    {
        const size_t words = std::max<size_t>((m_instanceCount + 31) / 32, 1);
        m_bits.resize(words * 2);
        m_geometryCount = 0;
        std::fill(m_bits.begin() + std::ptrdiff_t(words), m_bits.end(), 0u);
        m_anyColliders = false;
        for (uint32_t index : instances)
            if (index < m_instanceCount)
            {
                m_bits[words + (index >> 5)] |= 1u << (index & 31);
                m_anyColliders = true;
            }
        m_maskDirty = true;
    }

    void SelectionOutlinePass::SetSeeThrough(const std::vector<uint32_t>& geometries, uint32_t geometryCount)
    {
        const size_t words = std::max<size_t>((m_instanceCount + 31) / 32, 1);
        m_bits.resize(words * 2);
        m_bits.resize(words * 2 + std::max<size_t>((geometryCount + 31) / 32, 1), 0u);
        m_geometryCount = geometryCount;
        for (uint32_t index : geometries)
            if (index < geometryCount)
                m_bits[words * 2 + (index >> 5)] |= 1u << (index & 31);
        m_maskDirty = true;
    }

    void SelectionOutlinePass::Render(nvrhi::ICommandList* commandList, nvrhi::rt::IAccelStruct* tlas, const CameraState& camera,
        float verticalFovDegrees, nvrhi::ITexture* source, nvrhi::ITexture* image, uint32_t width, uint32_t height,
        uint32_t thickness)
    {
        if (!(m_any || m_anyColliders) || !tlas || !source || !image || !m_idsPipeline || !m_outlinePipeline || width == 0 || height == 0)
            return;

        if (!m_ids || m_ids->getDesc().width < width || m_ids->getDesc().height < height)
        {
            nvrhi::TextureDesc desc;
            desc.width = std::max(width, m_ids ? m_ids->getDesc().width : 0u);
            desc.height = std::max(height, m_ids ? m_ids->getDesc().height : 0u);
            desc.format = nvrhi::Format::R32_UINT;
            desc.isUAV = true;
            desc.initialState = nvrhi::ResourceStates::UnorderedAccess;
            desc.keepInitialState = true;
            desc.debugName = "SelectionInstanceIds";
            m_ids = m_device->createTexture(desc);
        }
        if (!m_mask || m_mask->getDesc().byteSize < m_bits.size() * sizeof(uint32_t))
        {
            nvrhi::BufferDesc desc;
            desc.byteSize = m_bits.size() * sizeof(uint32_t);
            desc.structStride = sizeof(uint32_t);
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "SelectionMask";
            m_mask = m_device->createBuffer(desc);
            m_maskDirty = true;
        }
        if (m_maskDirty)
        {
            commandList->writeBuffer(m_mask, m_bits.data(), m_bits.size() * sizeof(uint32_t));
            m_maskDirty = false;
        }

        // The renderers' camera (LightingPass::MakeCamera), with the image's aspect.
        shader::OutlineConstants constants = Zeroed<shader::OutlineConstants>();
        const float3 forward = normalize(camera.forward);
        const float3 right = normalize(cross(forward, camera.up));
        const float3 up = cross(right, forward);
        const float tanHalf = std::tan(radians(verticalFovDegrees) * 0.5f);
        constants.cameraPosition = camera.position;
        constants.cameraForward = forward;
        constants.cameraRight = right * tanHalf * (float(width) / float(height));
        constants.cameraUp = up * tanHalf;
        constants.width = width;
        constants.height = height;
        constants.thickness = std::max(thickness, 1u);
        constants.instanceCount = m_instanceCount;
        constants.geometryCount = m_geometryCount;
        constants.colour = float4(1.f, 0.55f, 0.13f, 1.f);   // Unity's selection orange
        constants.colliderColour = m_anyColliders ? float4(0.43f, 0.92f, 0.47f, 0.9f) : float4(0.f);   // (the colliders' green: EditorColliders)
        const uint32_t groupsX = (width + OUTLINE_GROUP_SIZE - 1) / OUTLINE_GROUP_SIZE;
        const uint32_t groupsY = (height + OUTLINE_GROUP_SIZE - 1) / OUTLINE_GROUP_SIZE;

        nvrhi::BindingSetDesc idsSet;
        idsSet.bindings = {
            nvrhi::BindingSetItem::PushConstants(0, sizeof(constants)),
            nvrhi::BindingSetItem::RayTracingAccelStruct(0, tlas),
            nvrhi::BindingSetItem::StructuredBuffer_SRV(1, m_mask),
            nvrhi::BindingSetItem::Texture_UAV(0, m_ids),
        };
        // The binding sets must outlive this function's use of them: the state holds plain pointers,
        // so a temporary handle would be freed before the command list reads it.
        const nvrhi::BindingSetHandle idsBindings = m_device->createBindingSet(idsSet, m_idsLayout);
        nvrhi::ComputeState state;
        state.pipeline = m_idsPipeline;
        state.bindings = { idsBindings };
        commandList->setComputeState(state);
        commandList->setPushConstants(&constants, sizeof(constants));
        commandList->dispatch(groupsX, groupsY);

        nvrhi::BindingSetDesc outlineSet;
        outlineSet.bindings = {
            nvrhi::BindingSetItem::PushConstants(0, sizeof(constants)),
            nvrhi::BindingSetItem::Texture_SRV(0, m_ids),
            nvrhi::BindingSetItem::StructuredBuffer_SRV(1, m_mask),
            nvrhi::BindingSetItem::Texture_SRV(2, source),
            nvrhi::BindingSetItem::Texture_UAV(0, image),
        };
        const nvrhi::BindingSetHandle outlineBindings = m_device->createBindingSet(outlineSet, m_outlineLayout);
        state.pipeline = m_outlinePipeline;
        state.bindings = { outlineBindings };
        commandList->setComputeState(state);
        commandList->setPushConstants(&constants, sizeof(constants));
        commandList->dispatch(groupsX, groupsY);
    }

    void SelectionOutlinePass::TallyMemory(GpuMemoryTally& tally) const
    {
        tally.AddAll(memory::kEditor, m_ids, m_mask);
    }
}
