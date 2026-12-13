// RayEngine - the swash on the GPU.
// Copyright (c) 2026 RayEngine contributors.

#include "render/SwashPass.h"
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
            donut::math::float2 origin;
            donut::math::float2 previousOrigin;
            donut::math::float2 shoreOrigin;
            donut::math::float2 shoreSwellWay;
            float waterLevel;
            float dt;
            float time;
            uint32_t fresh;
            float shoreOmega;
            float shoreAmplitude;
            uint32_t shoreOn;
            float breakingDepth;
        };
        static_assert(sizeof(PassConstants) == 64, "SwashPassConstants in water/Swash.hlsl");

        constexpr float kStep = 8.f;           // metres the grid moves by (whole cells)
        constexpr double kRetrace = 2.0;       // seconds between tracing the beds again anyway
    }

    SwashPass::SwashPass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory,
        const std::array<nvrhi::ITexture*, 2>& shoreMaps)
        : m_device(device), m_shaderFactory(std::move(shaderFactory)), m_shoreMaps(shoreMaps)
    {
        nvrhi::BindingLayoutDesc layout;
        layout.visibility = nvrhi::ShaderType::Compute;
        layout.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(PassConstants)),
            nvrhi::BindingLayoutItem::Texture_SRV(0),
            nvrhi::BindingLayoutItem::Texture_SRV(1),
            nvrhi::BindingLayoutItem::Texture_SRV(2),
            nvrhi::BindingLayoutItem::RayTracingAccelStruct(3),
            nvrhi::BindingLayoutItem::Sampler(0),
            nvrhi::BindingLayoutItem::Texture_UAV(0),
            nvrhi::BindingLayoutItem::Texture_UAV(1),
            nvrhi::BindingLayoutItem::Texture_UAV(2),
            nvrhi::BindingLayoutItem::Texture_UAV(3),
        };
        m_layout = m_device->createBindingLayout(layout);

        nvrhi::SamplerDesc sampler;
        sampler.setAllFilters(true);
        sampler.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
        m_clamp = m_device->createSampler(sampler);

        nvrhi::TextureDesc desc;
        desc.width = SWASH_N;
        desc.height = SWASH_N;
        desc.isUAV = true;
        desc.initialState = nvrhi::ResourceStates::ShaderResource;
        desc.keepInitialState = true;
        desc.format = nvrhi::Format::RGBA32_FLOAT;
        desc.debugName = "SwashState";
        for (auto& texture : m_state)
            texture = m_device->createTexture(desc);
        desc.debugName = "SwashMomentum";
        for (auto& texture : m_momentum)
            texture = m_device->createTexture(desc);
        desc.format = nvrhi::Format::RGBA16_FLOAT;
        desc.debugName = "SwashForShaders";
        for (auto& texture : m_shaders)
            texture = m_device->createTexture(desc);
        desc.format = nvrhi::Format::R16_FLOAT;
        desc.debugName = "SwashWet";
        for (auto& texture : m_wet)
            texture = m_device->createTexture(desc);
    }

    bool SwashPass::CreatePipelines()
    {
        auto create = [&](const char* entry) -> nvrhi::ComputePipelineHandle {
            nvrhi::ShaderHandle shader = m_shaderFactory->CreateShader("rayengine/water/Swash.hlsl", entry, nullptr, nvrhi::ShaderType::Compute);
            if (!shader)
                return nullptr;
            nvrhi::ComputePipelineDesc desc;
            desc.CS = shader;
            desc.bindingLayouts = { m_layout };
            return m_device->createComputePipeline(desc);
        };
        m_bed = create("Bed");
        m_step = create("Step");
        m_finish = create("Finish");
        return Ready();
    }

    donut::math::float2 SwashPass::OriginFor(const donut::math::float3& camera)
    {
        return donut::math::float2(std::floor((camera.x - 0.5f * SWASH_AREA) / kStep) * kStep, std::floor((camera.z - 0.5f * SWASH_AREA) / kStep) * kStep);
    }

    void SwashPass::MakeSets(nvrhi::rt::IAccelStruct* tlas)
    {
        for (int s = 0; s < 2; ++s)
            for (int f = 0; f < 2; ++f)
                for (int t = 0; t < 2; ++t)
                    for (int m = 0; m < 2; ++m)
                    {
                        nvrhi::BindingSetDesc set;
                        set.bindings = {
                            nvrhi::BindingSetItem::PushConstants(0, sizeof(PassConstants)),
                            nvrhi::BindingSetItem::Texture_SRV(0, m_state[s]),
                            nvrhi::BindingSetItem::Texture_SRV(1, m_momentum[f]),
                            nvrhi::BindingSetItem::Texture_SRV(2, m_shoreMaps[m]),
                            nvrhi::BindingSetItem::RayTracingAccelStruct(3, tlas),
                            nvrhi::BindingSetItem::Sampler(0, m_clamp),
                            nvrhi::BindingSetItem::Texture_UAV(0, m_state[1 - s]),
                            nvrhi::BindingSetItem::Texture_UAV(1, m_momentum[1 - f]),
                            nvrhi::BindingSetItem::Texture_UAV(2, m_shaders[t]),
                            nvrhi::BindingSetItem::Texture_UAV(3, m_wet[t]),
                        };
                        m_sets[s][f][t][m] = m_device->createBindingSet(set, m_layout);
                    }
        m_setsFor = tlas;
    }

    void SwashPass::Update(nvrhi::ICommandList* commandList, nvrhi::rt::IAccelStruct* tlas, const donut::math::float2& origin,
        float waterLevel, float dt, float time, const Shore& shore, uint64_t sceneVersion, double clock, Profiler* profiler)
    {
        if (!Ready() || !tlas)
            return;
        if (tlas != m_setsFor)
            MakeSets(tlas);
        GpuScope timing(profiler, commandList, "Swash");
        if (waterLevel != m_waterLevel)
            m_fresh = true;   // (another sea: the water standing before isn't this one's)
        const bool moved = !(origin.x == m_origin.x && origin.y == m_origin.y);
        PassConstants constants = {};
        constants.origin = origin;
        constants.previousOrigin = m_origin;
        constants.shoreOrigin = shore.origin;
        constants.shoreSwellWay = shore.swellWay;
        constants.waterLevel = waterLevel;
        constants.time = time;
        constants.shoreOmega = shore.omega;
        constants.shoreAmplitude = shore.amplitude;
        constants.shoreOn = shore.on ? 1u : 0u;
        constants.breakingDepth = shore.breakingDepth;
        const int target = m_written ? 1 - m_readable : m_readable;   // (the shaders' map not being read this frame)
        const int map = shore.map & 1;
        // (Consecutive dispatches use different binding sets, so nvrhi places the barriers between
        // them as each texture turns from written to read.)
        auto run = [&](nvrhi::IComputePipeline* pipeline, int s, int f) {
            nvrhi::ComputeState state;
            state.pipeline = pipeline;
            state.bindings = { m_sets[s][f][target][map] };
            commandList->setComputeState(state);
            commandList->setPushConstants(&constants, sizeof(constants));
            commandList->dispatch((SWASH_N + 7) / 8, (SWASH_N + 7) / 8);
        };
        if (m_fresh || moved || sceneVersion != m_sceneVersion || clock - m_tracedAt >= kRetrace || clock < m_tracedAt)
        {
            constants.fresh = m_fresh ? 1u : 0u;
            run(m_bed, m_latestState, m_latestMomentum);   // (writes the other state and momentum)
            m_latestState = 1 - m_latestState;
            m_latestMomentum = 1 - m_latestMomentum;
            m_tracedAt = clock;
        }
        constants.fresh = 0u;
        // The flow: steps of at most SWASH_STEP, no more than kMostSteps (a slow frame slows the water).
        const float seconds = std::clamp(dt, 0.f, SWASH_STEP * float(kMostSteps));
        const int steps = seconds > 0.f ? std::min(int(std::ceil(seconds / SWASH_STEP - 1e-3f)), kMostSteps) : 0;
        if (steps > 0)
            constants.dt = seconds / float(steps);
        for (int i = 0; i < steps; ++i)
        {
            // (The shore's waves at each step's own moment.)
            constants.time = time - seconds + constants.dt * float(i + 1);
            run(m_step, m_latestState, m_latestMomentum);   // writes state 1 - s and momentum 1 - f
            m_latestState = 1 - m_latestState;
            m_latestMomentum = 1 - m_latestMomentum;
        }
        constants.time = time;
        run(m_finish, m_latestState, m_latestMomentum);
        // (Read through the bindless table by the passes after, which nvrhi doesn't track.)
        commandList->setTextureState(m_shaders[target], nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        commandList->setTextureState(m_wet[target], nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        commandList->commitBarriers();
        m_readable = target;
        m_readableOrigin = origin;
        m_origin = origin;
        m_waterLevel = waterLevel;
        m_sceneVersion = sceneVersion;
        m_fresh = false;
        m_written = true;
    }

    void SwashPass::TallyMemory(GpuMemoryTally& tally) const
    {
        tally.AddAll(memory::kWater, m_state, m_momentum, m_shaders, m_wet);
    }

    void SwashPass::ForgetScene()
    {
        for (auto& a : m_sets)
            for (auto& b : a)
                for (auto& c : b)
                    c.fill(nullptr);
        m_setsFor = nullptr;
    }
}
