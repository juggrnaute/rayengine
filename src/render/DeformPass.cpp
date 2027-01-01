// RayEngine - the deform pass.
// Copyright (c) 2026 RayEngine contributors.

#include "render/DeformPass.h"
#include "render/Zeroed.h"
#include "stats/GpuMemoryTally.h"

#include <donut/engine/ShaderFactory.h>

#include <algorithm>
#include <cstring>

namespace ray
{
    DeformPass::DeformPass(nvrhi::IDevice* device, std::shared_ptr<donut::engine::ShaderFactory> shaderFactory, nvrhi::IBindingLayout* bindlessLayout)
        : m_device(device), m_shaderFactory(std::move(shaderFactory)), m_bindlessLayout(bindlessLayout)
    {
        nvrhi::SamplerDesc sampler;
        sampler.setAllAddressModes(nvrhi::SamplerAddressMode::Wrap);
        sampler.setAllFilters(true);
        m_sampler = m_device->createSampler(sampler);
        nvrhi::BindingLayoutDesc layout;
        layout.visibility = nvrhi::ShaderType::Compute;
        layout.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(shader::DeformConstants)),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(3),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(17),    // the materials' and engine's blocks
            nvrhi::BindingLayoutItem::RawBuffer_UAV(0),
            nvrhi::BindingLayoutItem::Sampler(0),
        };
        m_layout = m_device->createBindingLayout(layout);

        nvrhi::BindingLayoutDesc skin;
        skin.visibility = nvrhi::ShaderType::Compute;
        skin.bindings = {
            nvrhi::BindingLayoutItem::PushConstants(0, sizeof(shader::SkinConstants)),
            nvrhi::BindingLayoutItem::RawBuffer_SRV(3),
            nvrhi::BindingLayoutItem::StructuredBuffer_SRV(4),
            nvrhi::BindingLayoutItem::RawBuffer_UAV(0),
        };
        m_skinLayout = m_device->createBindingLayout(skin);
    }

    bool DeformPass::CreatePipeline()
    {
        // Animation A2: the skinning pass's (an engine shader: made once).
        if (!m_skinPipeline)
            if (nvrhi::ShaderHandle skin = m_shaderFactory->CreateShader("rayengine/deform/Skin.hlsl", "main", nullptr, nvrhi::ShaderType::Compute))
            {
                nvrhi::ComputePipelineDesc desc;
                desc.CS = skin;
                desc.bindingLayouts = { m_skinLayout };
                m_skinPipeline = m_device->createComputePipeline(desc);
            }
        m_pipeline = nullptr;
        m_sets.clear();
        m_active = 0;
        m_held = 0;
        m_activeVertices = 0;
        nvrhi::ShaderHandle shader = m_shaderFactory->CreateShader("rayengine/deform/Deform.hlsl", "main", nullptr, nvrhi::ShaderType::Compute);
        if (!shader)
            return false;
        nvrhi::ComputePipelineDesc desc;
        desc.CS = shader;
        desc.bindingLayouts = { m_layout, m_bindlessLayout };
        m_pipeline = m_device->createComputePipeline(desc);
        return m_pipeline != nullptr;
    }

    void DeformPass::SetJobs(std::vector<Job> jobs)
    {
        m_jobs = std::move(jobs);
        m_ranAt.assign(m_jobs.size(), 0);
        m_bentAt.assign(m_jobs.size(), 0);   // (none of them moved yet: their buffers hold the rest pose)
        m_sets.clear();
        m_skinState.assign(m_jobs.size(), SkinState());
        m_skinSets.clear();
        m_skinnedActive = 0;
        m_skinnedVertices = 0;
        m_active = 0;
        m_activeVertices = 0;
    }

    size_t DeformPass::VertexCount() const
    {
        size_t count = 0;
        for (const Job& job : m_jobs)
            count += job.constants.vertexCount;
        return count;
    }

    size_t DeformPass::SkinnedJobCount() const
    {
        size_t count = 0;
        for (const Job& job : m_jobs)
            count += job.skinned ? 1 : 0;
        return count;
    }

    void DeformPass::Run(nvrhi::ICommandList* commandList, nvrhi::IBuffer* surfaceProperties, const Owners& owners, Profiler* profiler)
    {
        m_active = 0;
        m_activeVertices = 0;
        m_skinnedActive = 0;
        m_skinnedVertices = 0;
        if (m_jobs.empty())
            return;
        ++m_runs;
        RunSkinning(commandList, owners, profiler);
        if (!m_pipeline || !surfaceProperties || !m_textures)
            return;
        // Per Instance copies (Deform D5) take their instance's transform as it is this frame (it may
        // have been dragged); a copy no instance draws (shared or not: a plant loaded but not in
        // the scene) isn't moved or refitted at all.
        m_run.clear();
        for (size_t i = 0; i < m_jobs.size(); ++i)
        {
            Job& job = m_jobs[i];
            if (job.skinned)
                continue;   // (RunSkinning's)
            if (owners.meshUsed && (job.mesh >= owners.meshUsed->size() || !(*owners.meshUsed)[job.mesh]))
                continue;
            if (job.perInstance)
            {
                const uint32_t instance = owners.instanceOfMesh && job.mesh < owners.instanceOfMesh->size()
                    ? (*owners.instanceOfMesh)[job.mesh] : UINT32_MAX;
                if (!owners.instances || instance >= owners.instances->size())
                    continue;
                const float* t = (*owners.instances)[instance].transform;
                job.constants.toWorld0 = donut::math::float4(t[0], t[1], t[2], t[3]);
                job.constants.toWorld1 = donut::math::float4(t[4], t[5], t[6], t[7]);
                job.constants.toWorld2 = donut::math::float4(t[8], t[9], t[10], t[11]);
                job.constants.phase = owners.phaseOfMesh && job.mesh < owners.phaseOfMesh->size() ? (*owners.phaseOfMesh)[job.mesh] : 0.f;
            }
            m_run.push_back(i);
            m_activeVertices += job.constants.vertexCount;
        }
        m_active = m_run.size();
        if (m_run.empty())
            return;
        if (m_sets.size() != m_jobs.size() || m_setsFor != surfaceProperties)
        {
            m_sets.clear();
            for (const Job& job : m_jobs)
            {
                nvrhi::BindingSetDesc set;
                set.bindings = {
                    nvrhi::BindingSetItem::PushConstants(0, sizeof(shader::DeformConstants)),
                    nvrhi::BindingSetItem::RawBuffer_SRV(3, job.rest),
                    nvrhi::BindingSetItem::RawBuffer_SRV(17, surfaceProperties),
                    nvrhi::BindingSetItem::RawBuffer_UAV(0, job.vertices),
                    nvrhi::BindingSetItem::Sampler(0, m_sampler),
                };
                m_sets.push_back(m_device->createBindingSet(set, m_layout));
            }
            m_setsFor = surfaceProperties;
        }

        {
            GpuScope timing(profiler, commandList, "Deform");
            // Every copy's vertices made writable in one step, then all the passes with no barriers
            // between them, as the refits are (each writes only its own buffer). Before, each copy's
            // own setComputeState committed its buffer's change on its own, so the GPU finished one
            // copy before starting the next: the Ocean's 52 tiles and the plants' copies one at a
            // time (2026-11-10: Deform the same at a third fewer vertices, about 0.55 ms).
            for (const size_t i : m_run)
                commandList->setBufferState(m_jobs[i].vertices, nvrhi::ResourceStates::UnorderedAccess);
            {
                // (The first copy's bindings also bring the shared textures and properties to where
                // the passes read them.)
                nvrhi::ComputeState state;
                state.pipeline = m_pipeline;
                state.bindings = { m_sets[m_run.front()], m_textures };
                commandList->setComputeState(state);
            }
            commandList->commitBarriers();
            commandList->setEnableAutomaticBarriers(false);
            m_refit.clear();
            for (const size_t i : m_run)
            {
                nvrhi::ComputeState state;
                state.pipeline = m_pipeline;
                state.bindings = { m_sets[i], m_textures };
                commandList->setComputeState(state);
                if (shader::DeformHoldsThisFrame(m_inTurn, m_jobs[i].perInstance, i, m_bentAt[i], m_runs))
                {
                    // (Held: one dispatch over every vertex, last frame's place set to where it is; no refit.)
                    shader::DeformConstants constants = m_jobs[i].constants;
                    constants.previousValid = DEFORM_HOLD;
                    constants.maskOffset = DEFORM_NO_OFFSET;
                    commandList->setPushConstants(&constants, sizeof(constants));
                    commandList->dispatch((constants.vertexCount + DEFORM_GROUP_SIZE - 1) / DEFORM_GROUP_SIZE);
                    m_ranAt[i] = m_runs;
                    ++m_held;
                    continue;
                }
                m_refit.push_back(i);
                m_bentAt[i] = m_runs;
                bool first = true;
                for (const Job::Pass& pass : m_jobs[i].passes)
                {
                    if (!first)
                    {
                        // (A copy's later pass reads what the one before it wrote.)
                        commandList->setBufferState(m_jobs[i].vertices, nvrhi::ResourceStates::UnorderedAccess);
                        commandList->commitBarriers();
                    }
                    first = false;
                    shader::DeformConstants constants = m_jobs[i].constants;
                    // (Moved last frame: its buffer holds last frame's place, no need to work it out again.)
                    constants.previousValid = shader::DeformPreviousValid(m_ranAt[i], m_runs) ? 1u : 0u;
                    float held = std::max(m_frozenTime, 1e-3f);   // (0 means not held)
                    std::memcpy(&constants.frozenTime, &held, sizeof(held));
                    if (m_frozenTime < 0.f)
                        constants.frozenTime = 0u;
                    constants.shader = pass.shader;
                    constants.materialBlock = pass.materialBlock;
                    constants.maskOffset = pass.maskOffset;
                    commandList->setPushConstants(&constants, sizeof(constants));
                    commandList->dispatch((constants.vertexCount + DEFORM_GROUP_SIZE - 1) / DEFORM_GROUP_SIZE);
                }
                m_ranAt[i] = m_runs;
            }
            commandList->setEnableAutomaticBarriers(true);
        }

        // The refits, batched (docs/research/deform.md): every BLAS made writable and every vertex
        // buffer readable as build input in one step, then all refitted with no barriers between
        // them (each touches only its own BLAS and vertices), then the BLASes made ready for the
        // TLAS build and the vertices readable by the passes (which read them through the bindless
        // table, so the automatic barriers don't know about it) in one step.
        if (m_refit.empty())
            return;
        GpuScope timing(profiler, commandList, "Deform refit");
        for (const size_t i : m_refit)
        {
            const Job& job = m_jobs[i];
            commandList->setBufferState(job.vertices, nvrhi::ResourceStates::AccelStructBuildInput);
            commandList->setAccelStructState(job.blas, nvrhi::ResourceStates::AccelStructWrite);
        }
        commandList->commitBarriers();
        commandList->setEnableAutomaticBarriers(false);
        for (const size_t i : m_refit)
        {
            const Job& job = m_jobs[i];
            nvrhi::rt::AccelStructDesc desc = job.blasDesc;
            desc.buildFlags = desc.buildFlags | nvrhi::rt::AccelStructBuildFlags::PerformUpdate;
            commandList->buildBottomLevelAccelStruct(job.blas, desc.bottomLevelGeometries.data(), desc.bottomLevelGeometries.size(), desc.buildFlags);
        }
        commandList->setEnableAutomaticBarriers(true);
        for (const size_t i : m_refit)
        {
            const Job& job = m_jobs[i];
            commandList->setAccelStructState(job.blas, nvrhi::ResourceStates::AccelStructBuildBlas);
            commandList->setBufferState(job.vertices, nvrhi::ResourceStates::ShaderResource);
        }
        commandList->commitBarriers();
    }

    void DeformPass::RunSkinning(nvrhi::ICommandList* commandList, const Owners& owners, Profiler* profiler)
    {
        if (!m_skinPipeline)
            return;
        if (m_skinState.size() != m_jobs.size())
            m_skinState.assign(m_jobs.size(), SkinState());
        // A copy's BLAS is built afresh the first time it's posed (it was built in the bind pose, often
        // arms out: refitted to arms down its boxes would stay wide and slow to trace), then every so
        // often; refitted between.
        constexpr uint32_t kRebuildEvery = 120;
        struct Run
        {
            size_t job = 0;
            uint32_t paletteOffset = 0;
            uint32_t shapeWeights = UINT32_MAX;   // (none: every shape at 0)
            bool rebuild = false;
        };
        std::vector<Run> runs;
        m_paletteRows.clear();
        for (size_t i = 0; i < m_jobs.size(); ++i)
        {
            const Job& job = m_jobs[i];
            if (!job.skinned || job.inverseBind.empty())
                continue;
            if (owners.meshUsed && (job.mesh >= owners.meshUsed->size() || !(*owners.meshUsed)[job.mesh]))
                continue;
            const uint32_t instance = owners.instanceOfMesh && job.mesh < owners.instanceOfMesh->size()
                ? (*owners.instanceOfMesh)[job.mesh] : UINT32_MAX;
            uint64_t version = 0;
            const std::vector<donut::math::affine3>* pose = instance != UINT32_MAX && owners.poseOf ? owners.poseOf(instance, version) : nullptr;
            if (!pose)
                version = 0;
            uint64_t shapesVersion = 0;
            const std::vector<float>* shapes = instance != UINT32_MAX && owners.shapesOf && job.shapeOffset != DEFORM_NO_OFFSET
                ? owners.shapesOf(instance, shapesVersion) : nullptr;
            if (!shapes)
                shapesVersion = 0;
            SkinState& state = m_skinState[i];
            const bool same = version == state.pose && shapesVersion == state.shapes;
            if (same && state.settled)
                continue;   // (holding still: nothing to do)
            state.settled = same;
            state.pose = version;
            state.shapes = shapesVersion;
            Run run;
            run.job = i;
            run.paletteOffset = uint32_t(m_paletteRows.size());
            run.rebuild = state.runs % kRebuildEvery == 0;
            ++state.runs;
            for (size_t b = 0; b < job.inverseBind.size(); ++b)
            {
                const donut::math::affine3 skin = pose && b < pose->size() ? job.inverseBind[b] * (*pose)[b] : donut::math::affine3::identity();
                float rows[12];
                donut::math::affineToColumnMajor(skin, rows);
                m_paletteRows.push_back(donut::math::float4(rows[0], rows[1], rows[2], rows[3]));
                m_paletteRows.push_back(donut::math::float4(rows[4], rows[5], rows[6], rows[7]));
                m_paletteRows.push_back(donut::math::float4(rows[8], rows[9], rows[10], rows[11]));
            }
            // Its blend shapes' weights after its bones, two to a row (each: its size times its weight, its weight).
            if (shapes && std::any_of(shapes->begin(), shapes->end(), [](float w) { return w != 0.f; }))
            {
                run.shapeWeights = uint32_t(m_paletteRows.size());
                for (size_t s = 0; s < job.shapeScales.size(); s += 2)
                {
                    auto weight = [&](size_t k) { return k < shapes->size() && k < job.shapeScales.size() && std::isfinite((*shapes)[k]) ? (*shapes)[k] : 0.f; };
                    auto scale = [&](size_t k) { return k < job.shapeScales.size() ? job.shapeScales[k] : 0.f; };
                    m_paletteRows.push_back(donut::math::float4(weight(s) * scale(s), weight(s), weight(s + 1) * scale(s + 1), weight(s + 1)));
                }
            }
            runs.push_back(run);
            m_skinnedVertices += job.constants.vertexCount;
        }
        m_skinnedActive = runs.size();
        if (runs.empty())
            return;

        // The palette: every posed copy's bones, uploaded once (it grows, never shrinks).
        const size_t bytes = m_paletteRows.size() * sizeof(donut::math::float4);
        if (!m_palette || m_palette->getDesc().byteSize < bytes)
        {
            nvrhi::BufferDesc desc;
            desc.byteSize = std::max<size_t>(bytes * 2, 4096);
            desc.structStride = sizeof(donut::math::float4);
            desc.debugName = "SkinPalette";
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            m_palette = m_device->createBuffer(desc);
            m_skinSets.clear();
        }
        commandList->writeBuffer(m_palette, m_paletteRows.data(), bytes);
        if (m_skinSets.size() != m_jobs.size())
        {
            m_skinSets.assign(m_jobs.size(), nullptr);
            for (size_t i = 0; i < m_jobs.size(); ++i)
            {
                if (!m_jobs[i].skinned)
                    continue;
                nvrhi::BindingSetDesc set;
                set.bindings = {
                    nvrhi::BindingSetItem::PushConstants(0, sizeof(shader::SkinConstants)),
                    nvrhi::BindingSetItem::RawBuffer_SRV(3, m_jobs[i].rest),
                    nvrhi::BindingSetItem::StructuredBuffer_SRV(4, m_palette),
                    nvrhi::BindingSetItem::RawBuffer_UAV(0, m_jobs[i].vertices),
                };
                m_skinSets[i] = m_device->createBindingSet(set, m_skinLayout);
            }
        }

        {
            GpuScope timing(profiler, commandList, "Skinning");
            // (As Deform's: every skinned copy's vertices writable in one step, then no barriers
            // between them; the palette brought to readable by the first one's bindings.)
            for (const Run& run : runs)
                commandList->setBufferState(m_jobs[run.job].vertices, nvrhi::ResourceStates::UnorderedAccess);
            {
                nvrhi::ComputeState state;
                state.pipeline = m_skinPipeline;
                state.bindings = { m_skinSets[runs.front().job] };
                commandList->setComputeState(state);
            }
            commandList->commitBarriers();
            commandList->setEnableAutomaticBarriers(false);
            for (const Run& run : runs)
            {
                const Job& job = m_jobs[run.job];
                nvrhi::ComputeState state;
                state.pipeline = m_skinPipeline;
                state.bindings = { m_skinSets[run.job] };
                commandList->setComputeState(state);
                shader::SkinConstants constants = Zeroed<shader::SkinConstants>();
                constants.vertexCount = job.constants.vertexCount;
                constants.positionOffset = job.constants.positionOffset;
                constants.prevPositionOffset = job.constants.prevPositionOffset;
                constants.normalOffset = job.constants.normalOffset;
                constants.tangentOffset = job.constants.tangentOffset;
                constants.skinOffset = job.skinOffset;
                constants.paletteOffset = run.paletteOffset;
                constants.boneCount = uint32_t(job.inverseBind.size());
                constants.shapeOffset = run.shapeWeights != UINT32_MAX ? job.shapeOffset : DEFORM_NO_OFFSET;
                constants.shapeWeights = run.shapeWeights;
                constants.shapeCount = uint32_t(job.shapeScales.size());
                constants.shapePoints = job.shapePoints;
                commandList->setPushConstants(&constants, sizeof(constants));
                commandList->dispatch((constants.vertexCount + SKIN_GROUP_SIZE - 1) / SKIN_GROUP_SIZE);
            }
            commandList->setEnableAutomaticBarriers(true);
        }

        // Their BLASes, in one batch as Run's refits (no barriers between them).
        GpuScope timing(profiler, commandList, "Skinning refit");
        for (const Run& run : runs)
        {
            commandList->setBufferState(m_jobs[run.job].vertices, nvrhi::ResourceStates::AccelStructBuildInput);
            commandList->setAccelStructState(m_jobs[run.job].blas, nvrhi::ResourceStates::AccelStructWrite);
        }
        commandList->commitBarriers();
        commandList->setEnableAutomaticBarriers(false);
        for (const Run& run : runs)
        {
            const Job& job = m_jobs[run.job];
            nvrhi::rt::AccelStructDesc desc = job.blasDesc;
            if (!run.rebuild)
                desc.buildFlags = desc.buildFlags | nvrhi::rt::AccelStructBuildFlags::PerformUpdate;
            commandList->buildBottomLevelAccelStruct(job.blas, desc.bottomLevelGeometries.data(), desc.bottomLevelGeometries.size(), desc.buildFlags);
        }
        commandList->setEnableAutomaticBarriers(true);
        for (const Run& run : runs)
        {
            commandList->setAccelStructState(m_jobs[run.job].blas, nvrhi::ResourceStates::AccelStructBuildBlas);
            commandList->setBufferState(m_jobs[run.job].vertices, nvrhi::ResourceStates::ShaderResource);
        }
        commandList->commitBarriers();
    }

    void DeformPass::TallyMemory(GpuMemoryTally& tally) const
    {
        using namespace memory;
        for (const Job& job : m_jobs)
        {
            const std::string kind = job.skinned ? "Skinned mesh copies" : "Deformed mesh copies";
            tally.Add(kMeshes, job.vertices.Get(), kind);
            tally.Add(kMeshes, job.rest.Get(), kind + " (rest)");
            tally.Add(kRayTracing, job.blas.Get(), kind + "' BLAS");
        }
        tally.Add(kMeshes, m_palette);
    }
}
