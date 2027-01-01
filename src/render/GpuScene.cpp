// RayEngine - the GPU scene.
// Copyright (c) 2026 RayEngine contributors.

#include "render/GpuScene.h"
#include "stats/GpuMemoryTally.h"
#include "render/DeformPass.h"
#include "render/LeanPass.h"
#include "assets/MaterialAsset.h"
#include "render/MeshLibrary.h"
#include "scene/Components.h"
#include "render/Zeroed.h"

#include <algorithm>
#include <chrono>
#include <cstring>

namespace ray
{
    void GpuScene::Update(nvrhi::ICommandList* commandList, SceneWorld& world, const MeshLibrary& meshes, Profiler* profiler)
    {
        {
            CpuScope timing(profiler, "World transforms");
            world.UpdateTransforms();
        }
        m_frameMoves = {};
        if (!m_tlasBuilt || m_builtStructure != world.StructureVersion() || SolidChanged())
            Rebuild(commandList, world, meshes, profiler);
        else if (m_builtVersion != world.RenderVersion() || !m_moves.settling.empty())
            UpdateMoved(commandList, world, profiler);
        else
            m_lastUpdated = 0;   // nothing changed since the last upload
        m_builtVersion = world.RenderVersion();
        if (!m_direct.pending.empty())
            UpdateDirect(commandList, profiler);

        // Deforming meshes' vertices and BLASes (Deform D2), with the instances as they are now (D5:
        // a Per Instance copy deforms where its instance stands), then the TLAS over them.
        if (Deforming())
        {
            DeformPass::Owners owners;
            owners.instances = &m_data.instances;
            owners.instanceOfMesh = &m_instanceOfMesh;
            owners.phaseOfMesh = &m_phaseOfMesh;
            owners.meshUsed = &m_meshUsed;
            // Animation A2: a skinned copy's instance's pose (the Animator's SkinPose on its entity).
            owners.poseOf = [&](uint32_t instance, uint64_t& version) -> const std::vector<donut::math::affine3>* {
                if (instance >= m_data.entities.size())
                    return nullptr;
                const flecs::entity entity(world.World(), m_data.entities[instance]);
                const SkinPose* pose = entity.is_alive() ? entity.try_get<SkinPose>() : nullptr;
                if (!pose)
                    return nullptr;
                version = pose->version;
                return &pose->boneToMesh;
            };
            owners.shapesOf = [&](uint32_t instance, uint64_t& version) -> const std::vector<float>* {
                if (instance >= m_data.entities.size())
                    return nullptr;
                const flecs::entity entity(world.World(), m_data.entities[instance]);
                const ShapeWeights* shapes = entity.is_alive() ? entity.try_get<ShapeWeights>() : nullptr;
                if (!shapes)
                    return nullptr;
                version = shapes->version;
                return &shapes->weights;
            };
            m_deform->Run(commandList, m_surfaceProperties, owners, profiler);
        }
        // (Copies no instance draws are skipped: with nothing moved, nothing to follow.)
        m_deformRan = Deforming() && m_deform->ActiveJobCount() > 0;

        // With leaning instances or solid particles, every frame: lean them and place the particles,
        // then build the TLAS from the GPU copy of its instance list. Otherwise only when instances
        // changed, from the CPU's list.
        if ((LeaningCount() > 0 && m_lean->Ready()) || (SolidSlotCount() > 0 && m_solidWrite))
            LeanAndBuildTlas(commandList, profiler);
        else if (m_tlasDirty || m_deformRan)
            BuildTlas(commandList, profiler);
        m_tlasDirty = false;
    }

    void GpuScene::SetSolidParticles(std::vector<SolidGroup> groups, SolidWriter write)
    {
        m_solidGroups = std::move(groups);
        m_solidWrite = std::move(write);
    }

    bool GpuScene::SolidChanged() const
    {
        if (m_solidGroups.size() != m_solidBuilt.size())
            return true;
        for (size_t i = 0; i < m_solidGroups.size(); ++i)
            if (m_solidGroups[i].entity != m_solidBuilt[i].entity || m_solidGroups[i].mesh != m_solidBuilt[i].mesh
                || m_solidGroups[i].capacity != m_solidBuilt[i].capacity)
                return true;
        return false;
    }

    void GpuScene::AddSolidSlots(const MeshLibrary& meshes)
    {
        // Solid particles (P4): each emitter's slots after the scene's own instances, each an
        // instance of its mesh, folded to nothing until the particles' pass places them. No entity
        // (not picked, not moved by the scene).
        m_solidStart = m_data.instances.size();
        m_solidBuilt = m_solidGroups;
        m_solidInstance.assign(m_solidGroups.size(), UINT32_MAX);
        const MeshTable& table = meshes.Table();
        for (size_t g = 0; g < m_solidGroups.size(); ++g)
        {
            const SolidGroup& group = m_solidGroups[g];
            if (group.mesh >= table.size() || !table[group.mesh].rayTraced)
                continue;   // (a mesh that can't be traced: that emitter gives off nothing)
            const MeshRecord& record = table[group.mesh];
            m_solidInstance[g] = uint32_t(m_data.instances.size());
            for (uint32_t k = 0; k < group.capacity; ++k)
            {
                shader::GpuInstance instance = Zeroed<shader::GpuInstance>();
                instance.firstGeometryIndex = record.firstGeometryIndex;
                instance.geometryCount = record.geometryCount;
                instance.firstGeometryInstance = m_data.geometryInstanceCount;
                instance.flags = GPU_INSTANCE_SOLID_PARTICLE;
                m_data.geometryInstanceCount += record.geometryCount;
                m_data.instances.push_back(instance);
                m_data.entities.push_back(0);
                m_data.meshes.push_back(group.mesh);
            }
        }
    }

    void GpuScene::SetDeformPass(DeformPass* deform)
    {
        m_deform = deform;
    }

    bool GpuScene::Deforming() const
    {
        return m_deform && m_deform->Ready() && m_deform->JobCount() > 0;
    }

    void GpuScene::SetLeaning(LeanPass* lean, std::vector<uint8_t> meshLeans, nvrhi::IBuffer* geometry)
    {
        m_lean = lean;
        m_meshLeans = std::move(meshLeans);
        m_geometry = geometry;
        if (m_tlasBuilt)
            FindLeaning();
    }

    void GpuScene::FindLeaning()
    {
        m_leanList.clear();
        m_leanRest.clear();
        m_leanSlot.assign(m_data.instances.size(), -1);
        for (size_t i = 0; i < m_solidStart; ++i)   // (solid particles' slots: placed by their own pass)
        {
            const uint32_t mesh = m_data.meshes[i];
            if (mesh < m_meshLeans.size() && m_meshLeans[mesh])
            {
                m_leanSlot[i] = int32_t(m_leanList.size());
                m_leanList.push_back(uint32_t(i));
                m_leanRest.push_back(m_data.instances[i]);
            }
        }
        m_leanRestDirty = true;
        m_tlasBufferDirty = true;
        m_tlasBufferWhole = true;
        m_tlasChanged.clear();
    }

    void GpuScene::LeanAndBuildTlas(nvrhi::ICommandList* commandList, Profiler* profiler)
    {
        const size_t count = m_tlasInstances.size();
        {
            CpuScope timing(profiler, "GPU scene: lean upload");
            // The leaning instances' list and placed transforms (when instances change).
            if (m_leanRestDirty && !m_leanList.empty())   // (none: solid particles alone, P4)
            {
                const size_t leaning = std::max<size_t>(m_leanList.size(), 1);
                if (!m_leanListBuffer || m_leanListBuffer->getDesc().byteSize < leaning * sizeof(uint32_t))
                {
                    nvrhi::BufferDesc desc;   // (twice what's needed, so a few more leaning instances don't reallocate)
                    desc.byteSize = leaning * 2 * sizeof(uint32_t);
                    desc.structStride = sizeof(uint32_t);
                    desc.initialState = nvrhi::ResourceStates::ShaderResource;
                    desc.keepInitialState = true;
                    desc.debugName = "LeanList";
                    m_leanListBuffer = m_device->createBuffer(desc);
                    desc.byteSize = leaning * 2 * sizeof(shader::GpuInstance);
                    desc.structStride = sizeof(shader::GpuInstance);
                    desc.debugName = "LeanPlaced";
                    desc.canHaveUAVs = true;   // (the place pass writes it, LeanPass::Place)
                    m_leanRestBuffer = m_device->createBuffer(desc);
                }
                commandList->writeBuffer(m_leanListBuffer, m_leanList.data(), m_leanList.size() * sizeof(uint32_t));
                commandList->writeBuffer(m_leanRestBuffer, m_leanRest.data(), m_leanRest.size() * sizeof(shader::GpuInstance));
                m_leanRestDirty = false;
            }
            // The TLAS's instance list on the GPU (when instances change): as the CPU's, but naming
            // each BLAS by its address, as a build from a buffer reads it. The pass then writes the
            // leaning ones' transforms into it.
            if (m_tlasBufferDirty || !m_tlasInstanceBuffer)
            {
                // After a rebuild, all of it; otherwise the scene's own: solid particles' slots are
                // placed on the GPU and keep what they hold (last frame's transform among it, P4).
                bool all = m_solidFresh;
                if (!m_tlasInstanceBuffer || count > m_tlasBufferCapacity)
                {
                    m_tlasBufferCapacity = std::max(count, m_tlasBufferCapacity * 2);
                    nvrhi::BufferDesc desc;
                    desc.byteSize = m_tlasBufferCapacity * sizeof(nvrhi::rt::InstanceDesc);
                    desc.structStride = sizeof(nvrhi::rt::InstanceDesc);
                    desc.canHaveUAVs = true;
                    desc.isAccelStructBuildInput = true;
                    desc.initialState = nvrhi::ResourceStates::AccelStructBuildInput;
                    desc.keepInitialState = true;
                    desc.debugName = "TlasInstances";
                    m_tlasInstanceBuffer = m_device->createBuffer(desc);
                    all = true;
                }
                const size_t written = all ? count : std::min(count, m_solidStart);
                auto gpuEntry = [&](size_t i) {
                    nvrhi::rt::InstanceDesc desc = m_tlasInstances[i];
                    nvrhi::rt::IAccelStruct* blas = desc.bottomLevelAS;
                    desc.blasDeviceAddress = blas ? blas->getDeviceAddress() : 0;
                    return desc;
                };
                std::sort(m_tlasChanged.begin(), m_tlasChanged.end());
                m_tlasChanged.erase(std::unique(m_tlasChanged.begin(), m_tlasChanged.end()), m_tlasChanged.end());
                if (!all && !m_tlasBufferWhole && m_tlasChanged.size() < written / 4)
                {
                    // Only what moved, a run of neighbours at a time (a whole list of 151,000 is 9.7 MB a
                    // frame through the upload pool; 2026-11-05).
                    std::vector<nvrhi::rt::InstanceDesc> entries;
                    for (const UploadRun& run : UploadRuns(m_tlasChanged, kUploadGap))
                    {
                        if (run.first >= written)
                            break;
                        const size_t end = std::min<size_t>(size_t(run.first) + run.count, written);
                        entries.clear();
                        for (size_t i = run.first; i < end; ++i)
                            entries.push_back(gpuEntry(i));
                        commandList->writeBuffer(m_tlasInstanceBuffer, entries.data(), entries.size() * sizeof(nvrhi::rt::InstanceDesc),
                            uint64_t(run.first) * sizeof(nvrhi::rt::InstanceDesc));
                    }
                }
                else if (written > 0)
                {
                    std::vector<nvrhi::rt::InstanceDesc> gpu(written);
                    for (size_t i = 0; i < written; ++i)
                        gpu[i] = gpuEntry(i);
                    commandList->writeBuffer(m_tlasInstanceBuffer, gpu.data(), gpu.size() * sizeof(nvrhi::rt::InstanceDesc));
                }
                m_tlasBufferDirty = false;
                m_tlasBufferWhole = false;
                m_tlasChanged.clear();
                m_solidFresh = false;
            }
        }
        if (LeaningCount() > 0 && m_lean->Ready())
        {
            LeanPass::Inputs inputs;
            inputs.restInstances = m_leanRestBuffer;
            inputs.leanList = m_leanListBuffer;
            inputs.count = uint32_t(m_leanList.size());
            inputs.instances = m_instanceBuffer;
            inputs.tlasInstances = m_tlasInstanceBuffer;
            inputs.geometry = m_geometry;
            inputs.surfaceProperties = m_surfaceProperties;
            inputs.camera = m_leanCamera;
            inputs.swayDistance = m_swayDistance;
            m_lean->Run(commandList, inputs, profiler);
        }
        // Placed straight in (grass and trees streaming, UpdateDirect): after the uploads above, before
        // the lean pass reads the placed list.
        if (!m_placeQueue.empty())
        {
            m_lean->Place(commandList, m_placeQueue, m_instanceBuffer, m_tlasInstanceBuffer, m_leanRestBuffer, profiler);
            m_placeQueue.clear();
        }
        // Solid particles (P4): each emitter's slots placed where its particles are.
        if (SolidSlotCount() > 0 && m_solidWrite)
        {
            std::vector<shader::SolidParticleEmitter> placed;
            for (size_t g = 0; g < m_solidBuilt.size() && g < m_solidGroups.size(); ++g)
            {
                if (m_solidInstance[g] == UINT32_MAX)
                    continue;
                shader::SolidParticleEmitter e = Zeroed<shader::SolidParticleEmitter>();
                e.first = m_solidGroups[g].first;
                e.capacity = m_solidBuilt[g].capacity;
                e.instance = m_solidInstance[g];
                placed.push_back(e);
            }
            m_solidWrite(commandList, placed, m_instanceBuffer, m_tlasInstanceBuffer);
        }
        // (In a debug build NVRHI checks a refit against an instance list it doesn't keep for a build
        // from a buffer, and would stop: built in full there.)
#ifdef NDEBUG
        const bool refit = CanRefitTlas(count);
#else
        const bool refit = false;
#endif
        GpuScope gpuTiming(profiler, commandList, refit ? "TLAS refit" : "TLAS build");
        commandList->buildTopLevelAccelStructFromBuffer(m_tlas, m_tlasInstanceBuffer, 0, count, TlasFlags(refit));
        TlasBuilt(refit, count);
    }

    bool GpuScene::CanRefitTlas(size_t count) const
    {
        // Not after anything was placed, added, moved or given a new BLAS (m_tlasDirty: a refit keeps
        // the old tree's shape, slow to trace once things have moved far), nor with solid particles
        // (they fly about); only sway and shape changes, which stay near where the last build had them.
        return m_tlasRefit && !m_tlasDirty && m_tlas && m_tlas.Get() == m_tlasFullFor && count == m_tlasFullCount && SolidSlotCount() == 0;
    }

    void GpuScene::TlasBuilt(bool refitted, size_t count)
    {
        TlasWhy why = TlasWhy::Changed;   // (also: the TLAS made again, bigger)
        if (refitted)
            why = TlasWhy::Refit;
        else if (!m_tlasRefit)
            why = TlasWhy::Switch;
        else if (m_tlasSceneChanged)
            why = TlasWhy::Changed;
        else if (m_tlasMoved)
            why = TlasWhy::Moved;
        else if (SolidSlotCount() > 0)
            why = TlasWhy::Particles;
        m_tlasTally.Add(why, m_frameMoves, std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count());
        m_tlasSceneChanged = false;
        m_tlasMoved = false;
        if (!refitted)
        {
            m_tlasFullFor = m_tlas.Get();
            m_tlasFullCount = count;
        }
        m_tlasBuilt = true;
    }

    void GpuScene::Rebuild(nvrhi::ICommandList* commandList, SceneWorld& world, const MeshLibrary& meshes, Profiler* profiler)
    {
        // Instances added, removed or given another mesh: the whole list again (at 100,000
        // instances this measured about 16 ms of CPU, fine for an occasional edit).
        {
            CpuScope timing(profiler, "GPU scene: instance list and TLAS input");
            BuildGpuSceneData(world, meshes.Table(), m_data);
            // A deforming mesh's instances each get one of its copies (Deform D3), so neighbours bend
            // out of step: the copy's mesh, its geometries (and so its vertices) and its BLAS. Picked
            // by the instance's scene ID: every part of one placed plant gets the same copy. A Per
            // Instance mesh's instances (D5) each get a copy of their own, which the deform pass
            // moves where that instance stands.
            DeformCopyAssignment assigned = AssignDeformCopies(m_data, meshes.Table(), m_copies, m_perInstance,
                uint32_t(kMaxDeformPerInstance), [&](size_t i) { return DeformCopyKey(world, m_data.entities[i]); });
            m_instanceOfMesh = std::move(assigned.instanceOfMesh);
            m_phaseOfMesh = std::move(assigned.phaseOfMesh);
            m_meshUsed = std::move(assigned.used);
            m_needsMoreCopies = assigned.needsMore;
            world.TakeMoved();   // all included
            m_moves.Reset(m_data);
            OverlayDirect(m_direct, m_data, m_moves);   // (grass where it was placed, not where its entity says)
            m_placeQueue.clear();   // (all written whole below)
            AddSolidSlots(meshes);
            m_solidFresh = true;
            ++m_contentVersion;
            m_lastUpdated = m_data.instances.size();

            // Instance buffer (grows, never shrinks, so passes rebind rarely).
            const size_t count = std::max<size_t>(m_data.instances.size(), 1);
            if (!m_instanceBuffer || count > m_instanceCapacity)
            {
                m_instanceCapacity = std::max(count, m_instanceCapacity * 2);
                nvrhi::BufferDesc desc;
                desc.byteSize = m_instanceCapacity * sizeof(shader::GpuInstance);
                desc.structStride = sizeof(shader::GpuInstance);
                desc.canHaveUAVs = true;   // (the lean pass writes leaning instances' transforms)
                desc.initialState = nvrhi::ResourceStates::ShaderResource;
                desc.keepInitialState = true;
                desc.debugName = "GpuSceneInstances";
                m_instanceBuffer = m_device->createBuffer(desc);
            }
            if (!m_data.instances.empty())
                commandList->writeBuffer(m_instanceBuffer, m_data.instances.data(), m_data.instances.size() * sizeof(shader::GpuInstance));

            // TLAS: one entry per instance; its ID is the instance's index in the instance buffer.
            m_tlasInstances.resize(m_data.instances.size());
            m_tlasBlas.resize(m_data.instances.size());
            for (size_t i = 0; i < m_data.instances.size(); ++i)
            {
                nvrhi::rt::InstanceDesc& desc = m_tlasInstances[i];
                desc = {};
                m_tlasBlas[i] = meshes.Blas(m_data.meshes[i]);
                // (Scaled to nothing, a hidden grass clump: inactive, ScaledToNothing.)
                desc.bottomLevelAS = i < m_solidStart && ScaledToNothing(m_data.instances[i].transform) ? nullptr : m_tlasBlas[i];
                desc.instanceID = uint32_t(i);
                // Ray tracing pipelines: its geometries' hit groups start at its mesh's first geometry.
                desc.instanceContributionToHitGroupIndex = m_data.instances[i].firstGeometryIndex;
                // (A solid particle's slot: hidden until its pass places a particle there.)
                // (A Water's tile: its own bit alone, so rays can pass it: RAY_MASK_NOT_WATER.)
                desc.instanceMask = i >= m_solidStart ? 0x00 : (m_data.instances[i].flags & GPU_INSTANCE_WATER) != 0 ? RAY_MASK_WATER : 0xFF;
                desc.flags = nvrhi::rt::InstanceFlags::TriangleCullDisable;
                std::memcpy(desc.transform, m_data.instances[i].transform, sizeof(desc.transform));
            }

            // An empty scene (everything deleted or switched off): one entry with no geometry, which
            // rays never hit, so the TLAS is never built from zero entries.
            if (m_tlasInstances.empty())
            {
                nvrhi::rt::InstanceDesc& desc = m_tlasInstances.emplace_back();
                desc = {};
                desc.instanceMask = 0;
            }

            if (!m_tlas || m_tlasInstances.size() > m_tlasCapacity)
            {
                m_tlasCapacity = std::max<size_t>(m_tlasInstances.size(), std::max<size_t>(m_tlasCapacity * 2, 1));
                nvrhi::rt::AccelStructDesc desc;
                desc.isTopLevel = true;
                desc.topLevelMaxInstances = m_tlasCapacity;
                desc.buildFlags = nvrhi::rt::AccelStructBuildFlags::AllowUpdate | TlasFlags(false);   // (refits between builds)
                desc.debugName = "SceneTLAS";
                m_tlas = m_device->createAccelStruct(desc);
            }
        }
        m_tlasDirty = true;
        m_tlasSceneChanged = true;
        m_tlasBuilt = true;   // (built at the end of Update)
        m_builtStructure = world.StructureVersion();
        FindLeaning();
    }

    void GpuScene::UpdateMoved(nvrhi::ICommandList* commandList, SceneWorld& world, Profiler* profiler)
    {
        // Only moves: the list stays, so instance indices (and everything keyed by them: the light
        // list, ReSTIR's and the denoiser's history, the selection mask) stay valid.
        CpuScope timing(profiler, "GPU scene: moved instances");
        bool anyMoved = false;
        std::vector<uint32_t> changed = ApplyMoves(world, world.TakeMoved(), m_data, m_moves, anyMoved, &m_frameMoves);
        m_lastUpdated = changed.size();
        TakeChanged(commandList, changed, anyMoved);
    }

    void GpuScene::UpdateDirect(nvrhi::ICommandList* commandList, Profiler* profiler)
    {
        CpuScope timing(profiler, "GPU scene: grass placed");
        std::vector<uint32_t> changed = ApplyDirect(m_direct, m_data, m_moves, &m_frameMoves);
        m_lastUpdated += changed.size();
        // With the TLAS built from its GPU list this frame (leaning instances or solid particles), a
        // compact list placed by the place pass (LeanPass::Place) rather than uploads of the runs
        // that cover them, which climbed to 10 ms as streaming spread over the pool.
        const bool gpuList = (LeaningCount() > 0 && m_lean->Ready()) || (SolidSlotCount() > 0 && m_solidWrite);
        if (!gpuList || !m_lean || !m_lean->CanPlace() || changed.empty())
        {
            TakeChanged(commandList, changed, !changed.empty());
            return;
        }
        m_placeQueue.reserve(m_placeQueue.size() + changed.size());
        for (uint32_t i : changed)
        {
            const shader::GpuInstance& instance = m_data.instances[i];
            nvrhi::rt::InstanceDesc& desc = m_tlasInstances[i];
            std::memcpy(desc.transform, instance.transform, sizeof(desc.transform));
            if (i < m_solidStart && i < m_tlasBlas.size())
                desc.bottomLevelAS = ScaledToNothing(instance.transform) ? nullptr : m_tlasBlas[i];
            shader::PlacedInstance placed = Zeroed<shader::PlacedInstance>();
            placed.instance = i;
            placed.leanSlot = PLACE_NOT_LEANING;
            if (i < m_leanSlot.size() && m_leanSlot[i] >= 0)
            {
                placed.leanSlot = uint32_t(m_leanSlot[i]);
                m_leanRest[size_t(m_leanSlot[i])] = instance;   // (the CPU's copy, for a whole upload later)
            }
            const uint64_t address = desc.bottomLevelAS ? desc.bottomLevelAS->getDeviceAddress() : 0;
            placed.blasLow = uint32_t(address);
            placed.blasHigh = uint32_t(address >> 32);
            std::memcpy(&placed.row0, instance.transform, sizeof(instance.transform));
            m_placeQueue.push_back(placed);
        }
        ++m_transformVersion;
        m_tlasDirty = true;
        m_tlasMoved = true;
    }

    void GpuScene::TakeChanged(nvrhi::ICommandList* commandList, std::vector<uint32_t>& changed, bool anyMoved)
    {
        if (anyMoved)
            for (uint32_t i : changed)
            {
                std::memcpy(m_tlasInstances[i].transform, m_data.instances[i].transform, sizeof(m_tlasInstances[i].transform));
                if (i < m_solidStart && i < m_tlasBlas.size())   // (scaled to nothing: inactive, ScaledToNothing)
                    m_tlasInstances[i].bottomLevelAS = ScaledToNothing(m_data.instances[i].transform) ? nullptr : m_tlasBlas[i];
                m_tlasChanged.push_back(i);   // (its GPU copy's entry written again, not the whole list)
            }
        // Leaning instances that moved: the pass leans their new placement.
        for (uint32_t i : changed)
            if (i < m_leanSlot.size() && m_leanSlot[i] >= 0)
            {
                m_leanRest[size_t(m_leanSlot[i])] = m_data.instances[i];
                m_leanRestDirty = true;
            }
        UploadInstances(commandList, changed);
        if (!anyMoved)
            return;   // only previous transforms caught up: the TLAS is unchanged
        ++m_transformVersion;
        m_tlasBufferDirty = true;
        // Built again rather than refitted: a refit keeps the old tree's shape, which gets slow
        // to trace once things have moved far; a build of 100,000 instances measured 1.3 ms.
        m_tlasDirty = true;
        m_tlasMoved = true;
    }

    void GpuScene::UploadInstances(nvrhi::ICommandList* commandList, std::vector<uint32_t>& changed)
    {
        constexpr size_t stride = sizeof(shader::GpuInstance);
        if (changed.empty())
            return;
        // Many changes: one upload of everything is cheaper than many small ones.
        if (changed.size() > m_solidStart / 4)
        {
            // (The scene's own: solid particles' slots are written on the GPU, P4.)
            if (m_solidStart > 0)
                commandList->writeBuffer(m_instanceBuffer, m_data.instances.data(), m_solidStart * stride);
            return;
        }
        // Otherwise one upload per run of nearby instances (the unchanged between sent too: UploadRuns).
        std::sort(changed.begin(), changed.end());
        changed.erase(std::unique(changed.begin(), changed.end()), changed.end());
        for (const UploadRun& run : UploadRuns(changed, kUploadGap))
            commandList->writeBuffer(m_instanceBuffer, &m_data.instances[run.first], size_t(run.count) * stride, uint64_t(run.first) * stride);
    }

    void GpuScene::BuildTlas(nvrhi::ICommandList* commandList, Profiler* profiler)
    {
        const bool refit = CanRefitTlas(m_tlasInstances.size());   // (deforming meshes only: their BLASes changed shape)
        GpuScope gpuTiming(profiler, commandList, refit ? "TLAS refit" : "TLAS build");
        // (Some have no mesh: an empty scene's one entry, and anything scaled to nothing.)
        commandList->buildTopLevelAccelStruct(m_tlas, m_tlasInstances.data(), m_tlasInstances.size(),
            TlasFlags(refit) | nvrhi::rt::AccelStructBuildFlags::AllowEmptyInstances);
        TlasBuilt(refit, m_tlasInstances.size());
    }

    void GpuScene::TallyMemory(GpuMemoryTally& tally) const
    {
        using namespace memory;
        tally.AddAll(kScene, m_instanceBuffer, m_surfaceProperties, m_geometry, m_leanListBuffer, m_leanRestBuffer, m_tlasInstanceBuffer);
        tally.Add(kRayTracing, m_tlas.Get(), "The scene's TLAS");
    }
}
