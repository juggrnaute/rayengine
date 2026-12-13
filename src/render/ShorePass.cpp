// RayEngine - the shore map on the GPU.
// Copyright (c) 2026 RayEngine contributors.

#include "render/ShorePass.h"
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
            float waterLevel;
            float omega;
            uint32_t fresh;
            float pad;
        };
        static_assert(sizeof(PassConstants) == 32, "ShorePassConstants in water/Shore.hlsl");

        constexpr float kStep = 16.f;          // metres the map moves by
        constexpr double kRetrace = 2.0;       // seconds between tracing the depths again anyway
        constexpr int kStepsPerFrame = 8;      // travel-time steps a frame (each spreads them a texel)
        constexpr int kStepsFresh = 96;        // and on a fresh map
    }

    ShorePass::ShorePass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory)
        : m_device(device), m_shaderFactory(std::move(shaderFactory))
    {
        nvrhi::BindingLayoutDesc layout;
        layout.visibility = nvrhi::ShaderType::Compute;
        layout.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(PassConstants)),
            nvrhi::BindingLayoutItem::Texture_SRV(0),
            nvrhi::BindingLayoutItem::RayTracingAccelStruct(1),
            nvrhi::BindingLayoutItem::Texture_UAV(0),
            nvrhi::BindingLayoutItem::Texture_UAV(1),
        };
        m_layout = m_device->createBindingLayout(layout);

        nvrhi::TextureDesc desc;
        desc.width = SHORE_N;
        desc.height = SHORE_N;
        desc.isUAV = true;
        desc.initialState = nvrhi::ResourceStates::ShaderResource;
        desc.keepInitialState = true;
        desc.format = nvrhi::Format::RGBA32_FLOAT;
        desc.debugName = "ShoreMap";
        for (auto& map : m_maps)
            map = m_device->createTexture(desc);
        desc.format = nvrhi::Format::RGBA16_FLOAT;
        desc.debugName = "ShoreMapForShaders";
        for (auto& map : m_shaders)
            map = m_device->createTexture(desc);
    }

    bool ShorePass::CreatePipelines()
    {
        auto create = [&](const char* entry) -> nvrhi::ComputePipelineHandle {
            nvrhi::ShaderHandle shader = m_shaderFactory->CreateShader("rayengine/water/Shore.hlsl", entry, nullptr, nvrhi::ShaderType::Compute);
            if (!shader)
                return nullptr;
            nvrhi::ComputePipelineDesc desc;
            desc.CS = shader;
            desc.bindingLayouts = { m_layout };
            return m_device->createComputePipeline(desc);
        };
        m_depth = create("Depth");
        m_relax = create("Relax");
        m_finish = create("Finish");
        return Ready();
    }

    donut::math::float2 ShorePass::OriginFor(const donut::math::float3& camera)
    {
        return donut::math::float2(std::floor((camera.x - 0.5f * SHORE_AREA) / kStep) * kStep, std::floor((camera.z - 0.5f * SHORE_AREA) / kStep) * kStep);
    }

    void ShorePass::MakeSets(nvrhi::rt::IAccelStruct* tlas)
    {
        for (int a = 0; a < 2; ++a)
            for (int t = 0; t < 2; ++t)
            {
                nvrhi::BindingSetDesc set;
                set.bindings = {
                    nvrhi::BindingSetItem::PushConstants(0, sizeof(PassConstants)),
                    nvrhi::BindingSetItem::Texture_SRV(0, m_maps[a]),
                    nvrhi::BindingSetItem::RayTracingAccelStruct(1, tlas),
                    nvrhi::BindingSetItem::Texture_UAV(0, m_maps[1 - a]),
                    nvrhi::BindingSetItem::Texture_UAV(1, m_shaders[t]),
                };
                m_sets[a][t] = m_device->createBindingSet(set, m_layout);
            }
        m_setsFor = tlas;
    }

    void ShorePass::Update(nvrhi::ICommandList* commandList, nvrhi::rt::IAccelStruct* tlas, const donut::math::float2& origin,
        float waterLevel, float omega, uint64_t sceneVersion, double time, Profiler* profiler)
    {
        if (!Ready() || !tlas)
            return;
        if (tlas != m_setsFor)
            MakeSets(tlas);
        GpuScope timing(profiler, commandList, "Shore");
        // A new swell speed or water level makes the old travel times another sea's; a new scene, too.
        if (omega != m_omega || waterLevel != m_waterLevel || sceneVersion != m_sceneVersion)
            m_fresh = true;
        const bool moved = !(origin.x == m_origin.x && origin.y == m_origin.y);
        PassConstants constants = {};
        constants.origin = origin;
        constants.previousOrigin = m_origin;
        constants.waterLevel = waterLevel;
        constants.omega = omega;
        const int target = m_written ? 1 - m_readable : m_readable;   // (the shaders' map not being read this frame)
        auto run = [&](nvrhi::IComputePipeline* pipeline, int set) {
            nvrhi::ComputeState state;
            state.pipeline = pipeline;
            state.bindings = { m_sets[set][target] };
            commandList->setComputeState(state);
            commandList->setPushConstants(&constants, sizeof(constants));
            commandList->dispatch((SHORE_N + 7) / 8, (SHORE_N + 7) / 8);
        };
        const bool fresh = m_fresh;
        if (fresh || moved || time - m_tracedAt >= kRetrace || time < m_tracedAt)
        {
            constants.fresh = fresh ? 1u : 0u;
            run(m_depth, m_current);   // (reads the map before, writes the other)
            m_current = 1 - m_current;
            m_tracedAt = time;
        }
        constants.fresh = 0u;
        // (Consecutive steps alternate binding sets, so nvrhi places the barrier between them.)
        const int steps = fresh ? kStepsFresh : kStepsPerFrame;
        for (int i = 0; i < steps; ++i)
        {
            run(m_relax, m_current);
            m_current = 1 - m_current;
        }
        run(m_finish, m_current);
        // (Read through the bindless table by the passes after, which nvrhi doesn't track.)
        commandList->setTextureState(m_shaders[target], nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        commandList->commitBarriers();
        m_readable = target;
        m_readableOrigin = origin;
        m_origin = origin;
        m_waterLevel = waterLevel;
        m_omega = omega;
        m_sceneVersion = sceneVersion;
        m_fresh = false;
        m_written = true;
    }

    void ShorePass::TallyMemory(GpuMemoryTally& tally) const
    {
        tally.AddAll(memory::kWater, m_maps, m_shaders);
    }

    void ShorePass::ForgetScene()
    {
        for (auto& row : m_sets)
            row.fill(nullptr);
        m_setsFor = nullptr;
    }
}
