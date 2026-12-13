// RayEngine - the editor's selection outline, drawn over the Scene panel's image like Unity's:
// one ray per pixel finds which instance each pixel shows (shaders/editor/InstanceIds.hlsl), then
// pixels next to a selected instance's pixels turn orange (SelectionOutline.hlsl). It follows the
// object's real silhouette at any rotation. Costs nothing while nothing is selected.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "EditorParameters.h"
#include "render/PathTracePass.h"   // CameraState

#include <nvrhi/nvrhi.h>
#include <memory>
#include <vector>

namespace donut::engine { class ShaderFactory; }

namespace ray
{
    class GpuMemoryTally;
    class SelectionOutlinePass
    {
    public:
        // Its images and buffers on the graphics card (the Stats panel's Memory: stats/GpuMemoryTally.h).
        void TallyMemory(GpuMemoryTally& tally) const;
        SelectionOutlinePass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory);
        bool CreatePipelines();

        // Which TLAS instances are selected (indices into the GPU scene's instance list), out of
        // `instanceCount`. Uploaded on the next Render.
        void SetSelection(const std::vector<uint32_t>& instances, uint32_t instanceCount);
        // And the dense mesh colliders to outline in green dashes (instances likewise; the author,
        // 2026-11-03: their bounds as a dashed box were confusing). Call after SetSelection.
        void SetColliders(const std::vector<uint32_t>& instances);
        // Which geometries are glass (global geometry indices, of `geometryCount`): the outline's rays
        // pass through them unless their instance is selected. Call after SetColliders.
        void SetSeeThrough(const std::vector<uint32_t>& geometries, uint32_t geometryCount);

        // Draws the outline over `source` (the rendered image) into `image` (the Scene panel's copy
        // of it; `width` x `height` used).
        void Render(nvrhi::ICommandList* commandList, nvrhi::rt::IAccelStruct* tlas, const CameraState& camera,
            float verticalFovDegrees, nvrhi::ITexture* source, nvrhi::ITexture* image, uint32_t width, uint32_t height,
            uint32_t thickness);

    private:
        nvrhi::DeviceHandle m_device;
        std::shared_ptr<donut::engine::ShaderFactory> m_shaderFactory;
        nvrhi::BindingLayoutHandle m_idsLayout;
        nvrhi::BindingLayoutHandle m_outlineLayout;
        nvrhi::ComputePipelineHandle m_idsPipeline;
        nvrhi::ComputePipelineHandle m_outlinePipeline;
        nvrhi::TextureHandle m_ids;
        nvrhi::BufferHandle m_mask;
        std::vector<uint32_t> m_bits;      // the selection, one bit per instance; then the colliders'
        bool m_anyColliders = false;
        uint32_t m_instanceCount = 0;
        uint32_t m_geometryCount = 0;
        bool m_maskDirty = false;
        bool m_any = false;
    };
}
