// RayEngine - editor picking on the GPU: traces rays (the cursor's, or up to PICK_MAX_RAYS brush
// samples) through the scene's TLAS and reads back what each hit, with the surface's normal. The
// answer arrives a frame or two later, without making the CPU wait for the GPU. Instances can be
// passed through (the prefab being dragged in, the selection being snapped onto a surface).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "EditorParameters.h"

#include <nvrhi/nvrhi.h>
#include <memory>
#include <vector>

namespace donut::engine { class ShaderFactory; }

namespace ray
{
    class GpuMemoryTally;
    class PickPass
    {
    public:
        // Its images and buffers on the graphics card (the Stats panel's Memory: stats/GpuMemoryTally.h).
        void TallyMemory(GpuMemoryTally& tally) const;
        // `bindlessLayout`: the scene's bindless buffers (the normal reads the hit triangle).
        PickPass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory, nvrhi::IBindingLayout* bindlessLayout);
        bool CreatePipeline();

        struct Scene
        {
            nvrhi::rt::IAccelStruct* tlas = nullptr;
            nvrhi::IBuffer* instances = nullptr;        // the GPU scene's instance list
            nvrhi::IBuffer* geometry = nullptr;         // Donut's geometry table
            nvrhi::IDescriptorTable* bindless = nullptr;
        };
        // Records the rays (at most PICK_MAX_RAYS) into the frame's command list. `ignore`: one bit
        // per instance index (may be empty). A newer request replaces an unanswered one.
        void Record(nvrhi::ICommandList* commandList, const Scene& scene, const std::vector<shader::PickRay>& rays,
            const std::vector<uint32_t>& ignore);
        // Call after the command list holding the request has been submitted.
        void Submitted();
        // The answer, once the GPU has finished: true (once) with one result per ray.
        bool Poll(std::vector<shader::PickResult>& results);
        // A request is recorded and not answered yet. Record nothing new meanwhile: a request every
        // frame would re-arm the GPU's "done" signal before it ever fires, and no answer would come
        // (2026-10-12: the drag preview froze, snapping and the brush did nothing).
        [[nodiscard]] bool Busy() const { return m_recorded || m_waiting; }

    private:
        nvrhi::DeviceHandle m_device;
        std::shared_ptr<donut::engine::ShaderFactory> m_shaderFactory;
        nvrhi::BindingLayoutHandle m_layout;
        nvrhi::BindingLayoutHandle m_bindlessLayout;
        nvrhi::ComputePipelineHandle m_pipeline;
        nvrhi::BufferHandle m_rays;
        nvrhi::BufferHandle m_ignore;
        size_t m_ignoreCapacity = 0;       // in words
        nvrhi::BufferHandle m_result;      // written by the shader
        nvrhi::BufferHandle m_readback;    // copied to, read by the CPU
        nvrhi::EventQueryHandle m_done;
        uint32_t m_recordedRays = 0;
        uint32_t m_waitingRays = 0;
        bool m_recorded = false;
        bool m_waiting = false;
    };
}
