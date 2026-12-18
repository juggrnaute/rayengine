// RayEngine - the lean pass (Deform D1, docs/plans/deform.md): runs shaders' `Lean` functions on the
// GPU for every leaning instance, every frame, writing their transforms into the instance buffer
// and the TLAS's instance list (shaders/deform/Lean.hlsl). GpuScene runs it, between its uploads
// and the TLAS build.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "stats/Profiler.h"

#include <donut/core/math/math.h>
#include <nvrhi/nvrhi.h>

#include "deform/PlaceParameters.h"

#include <vector>
#include <memory>

namespace donut::engine { class ShaderFactory; }

namespace ray
{
    class LeanPass
    {
    public:
        LeanPass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory);

        // Loads the shader (again, after a project's shaders are compiled). False if it can't.
        bool CreatePipeline();
        [[nodiscard]] bool Ready() const { return m_pipeline != nullptr; }

        struct Inputs
        {
            nvrhi::IBuffer* restInstances = nullptr;    // the leaning instances as placed, in list order
            nvrhi::IBuffer* leanList = nullptr;         // their indices in the instance buffer
            uint32_t count = 0;
            nvrhi::IBuffer* instances = nullptr;        // the GPU scene's instance buffer (written)
            nvrhi::IBuffer* tlasInstances = nullptr;    // the TLAS's instance list (written)
            nvrhi::IBuffer* geometry = nullptr;         // Donut's geometry buffer (each geometry's material)
            nvrhi::IBuffer* surfaceProperties = nullptr;   // the materials' blocks, and the engine's (time, wind)
            donut::math::float3 camera = donut::math::float3(0.f);
            float swayDistance = 0.f;                   // the Wind's Sway Distance (0: everywhere)
        };
        void Run(nvrhi::ICommandList* commandList, const Inputs& inputs, Profiler* profiler);
        // Freeze Wind: the surface time the lean is held at (below 0: not held), as DeformPass's.
        void SetFrozenTime(float seconds) { m_frozenTime = seconds; }

        // The place pass (deform/Place.hlsl), loaded with the lean pass: instances placed straight
        // into the lists on the GPU from a compact list (PlacedInstance). Before Run.
        [[nodiscard]] bool CanPlace() const { return m_placePipeline != nullptr; }
        void Place(nvrhi::ICommandList* commandList, const std::vector<shader::PlacedInstance>& placed, nvrhi::IBuffer* instances,
            nvrhi::IBuffer* tlasInstances, nvrhi::IBuffer* leanPlaced, Profiler* profiler);

    private:
        nvrhi::DeviceHandle m_device;
        std::shared_ptr<donut::engine::ShaderFactory> m_shaderFactory;
        nvrhi::BindingLayoutHandle m_layout;
        // The last two dispatches' views (camera, Sway Distance), for LeanConstants; none yet: everywhere.
        donut::math::float4 m_viewBefore = donut::math::float4(0.f);
        donut::math::float4 m_viewEarlier = donut::math::float4(0.f);
        float m_frozenTime = -1.f;
        nvrhi::ComputePipelineHandle m_pipeline;
        nvrhi::BindingSetHandle m_set;
        Inputs m_setFor;   // what m_set was made for
        nvrhi::BindingLayoutHandle m_placeLayout;
        nvrhi::ComputePipelineHandle m_placePipeline;
        nvrhi::BufferHandle m_placeList;   // the list (grows, never shrinks)
    };
}
