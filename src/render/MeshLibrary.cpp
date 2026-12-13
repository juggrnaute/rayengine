// RayEngine - mesh library: Donut meshes, their BLASes and the plain mesh table.
// Copyright (c) 2026 RayEngine contributors.

#include "render/MeshLibrary.h"
#include "stats/GpuMemoryTally.h"
#include "render/SceneUpload.h"

#include <donut/engine/SceneGraph.h>
#include <donut/engine/SceneTypes.h>
#include <donut/core/log.h>
#include <donut/core/math/math.h>
#include <nvrhi/utils.h>
#include <algorithm>
#include <map>

using namespace donut;

namespace ray
{
    void MeshLibrary::Build(nvrhi::IDevice* device, const engine::SceneGraph& sceneGraph,
        const std::unordered_set<const engine::MeshInfo*>& deforming,
        const std::unordered_set<const engine::MeshInfo*>& rebuildable, const std::vector<MicromapUpload>* micromaps)
    {
        m_infos.clear();
        m_indices.clear();
        m_table.clear();
        m_updatable.clear();
        m_micromaps.clear();
        m_solidTriangles = nullptr;
        m_askTriangles = nullptr;

        nvrhi::CommandListParameters clParams;
        clParams.scratchChunkSize = clParams.scratchMaxMemory;
        nvrhi::CommandListHandle commandList = device->createCommandList(clParams);

        // P4: the micromaps first, built and finished before any BLAS that uses them.
        std::map<std::pair<const engine::Material*, uint32_t>, Micromaps*> partMicromaps;
        if (micromaps && !micromaps->empty() && device->queryFeatureSupport(nvrhi::Feature::RayTracingOpacityMicromap))
        {
            commandList->open();
            for (const MicromapUpload& upload : *micromaps)
            {
                if (!upload.bake || upload.bake->Empty())
                    continue;
                std::unique_ptr<Micromaps>& gpu = m_micromaps[upload.bake.get()];
                if (!gpu)
                {
                    gpu = std::make_unique<Micromaps>();
                    gpu->bake = upload.bake;
                    const MicromapBake& bake = *upload.bake;
                    // The array: every map, and one more that nothing uses when there are none (a
                    // part wholly solid and empty triangles still links an array).
                    std::vector<uint8_t> data = bake.data;
                    std::vector<MicromapBake::Map> maps = bake.maps;
                    std::vector<uint32_t> perLevel = bake.mapsPerLevel;
                    if (maps.empty())
                    {
                        maps.push_back({ uint32_t(data.size()), 0, 2 });
                        data.push_back(uint8_t(MicroState::Opaque));
                        perLevel.assign(1, 1u);
                    }
                    static_assert(sizeof(MicromapBake::Map) == 8, "laid out as the APIs' per-map description");
                    auto makeInput = [&](const void* bytes, size_t size, const char* name) {
                        nvrhi::BufferDesc desc;
                        desc.byteSize = std::max<size_t>(size, 4);
                        desc.debugName = name;
                        desc.isAccelStructBuildInput = true;
                        desc.initialState = nvrhi::ResourceStates::OpacityMicromapBuildInput;
                        desc.keepInitialState = true;
                        nvrhi::BufferHandle buffer = device->createBuffer(desc);
                        commandList->writeBuffer(buffer, bytes, size);
                        return buffer;
                    };
                    nvrhi::BufferHandle input = makeInput(data.data(), data.size(), "MicromapData");
                    nvrhi::BufferHandle descs = makeInput(maps.data(), maps.size() * sizeof(MicromapBake::Map), "MicromapDescs");
                    gpu->indices = makeInput(bake.indices.data(), bake.indices.size() * sizeof(int32_t), "MicromapIndices");   // (a BLAS build input too: the same state)

                    nvrhi::rt::OpacityMicromapDesc desc;
                    desc.debugName = "OpacityMicromaps";
                    desc.flags = nvrhi::rt::OpacityMicromapBuildFlags::FastTrace;
                    for (uint32_t level = 0; level < perLevel.size(); ++level)
                        if (perLevel[level])
                            desc.counts.push_back({ perLevel[level], level, nvrhi::rt::OpacityMicromapFormat::OC1_4_State });
                    desc.inputBuffer = input;
                    desc.perOmmDescs = descs;
                    gpu->array = device->createOpacityMicromap(desc);
                    if (!gpu->array)
                    {
                        m_micromaps.erase(upload.bake.get());
                        continue;
                    }
                    commandList->buildOpacityMicromap(gpu->array, desc);
                    for (uint32_t level = 0; level < bake.usesPerLevel.size(); ++level)
                        if (bake.usesPerLevel[level])
                            gpu->uses.push_back({ bake.usesPerLevel[level], level, nvrhi::rt::OpacityMicromapFormat::OC1_4_State });
                }
                partMicromaps[{ upload.material, upload.firstIndex }] = gpu.get();
            }
            // The whole-triangle states for the other parts of those meshes, as many as the largest has.
            uint32_t most = 0;
            for (const auto& mesh : sceneGraph.GetMeshes())
            {
                bool any = false;
                for (const auto& geometry : mesh->geometries)
                    any = any || partMicromaps.count({ geometry->material.get(), geometry->indexOffsetInMesh }) != 0;
                if (any)
                    for (const auto& geometry : mesh->geometries)
                        most = std::max(most, geometry->numIndices / 3);
            }
            if (most > 0)
            {
                auto fill = [&](int32_t state, const char* name) {
                    const std::vector<int32_t> states(most, state);
                    nvrhi::BufferDesc desc;
                    desc.byteSize = states.size() * sizeof(int32_t);
                    desc.debugName = name;
                    desc.isAccelStructBuildInput = true;
                    desc.initialState = nvrhi::ResourceStates::AccelStructBuildInput;
                    desc.keepInitialState = true;
                    nvrhi::BufferHandle buffer = device->createBuffer(desc);
                    commandList->writeBuffer(buffer, states.data(), desc.byteSize);
                    return buffer;
                };
                m_solidTriangles = fill(kMicromapFullyOpaque, "MicromapSolidTriangles");
                m_askTriangles = fill(kMicromapFullyUnknownOpaque, "MicromapAskTriangles");
            }
            commandList->close();
            device->executeCommandList(commandList);
            device->waitForIdle();
        }

        commandList->open();

        uint32_t built = 0;
        for (const auto& mesh : sceneGraph.GetMeshes())
        {
            MeshRecord record;
            record.geometryCount = uint32_t(mesh->geometries.size());
            record.firstGeometryIndex = mesh->geometries.empty() ? 0 : uint32_t(mesh->geometries[0]->globalGeometryIndex);

            // Skinned and curve meshes are out of scope for v1.
            const bool supported = !mesh->buffers->hasAttribute(engine::VertexAttribute::JointWeights) && !mesh->IsCurve()
                && !mesh->geometries.empty();
            if (supported)
            {
                nvrhi::rt::AccelStructDesc desc;
                desc.isTopLevel = false;
                desc.debugName = mesh->name;
                desc.buildFlags = nvrhi::rt::AccelStructBuildFlags::PreferFastTrace;
                const bool deforms = deforming.count(mesh.get()) != 0;
                if (deforms)   // (refitted every frame: docs/research/deform.md)
                    desc.buildFlags = desc.buildFlags | nvrhi::rt::AccelStructBuildFlags::AllowUpdate;

                const auto& positions = mesh->buffers->getVertexBufferRange(engine::VertexAttribute::Position);
                for (const auto& geometry : mesh->geometries)
                {
                    nvrhi::rt::GeometryDesc geometryDesc;
                    auto& triangles = geometryDesc.geometryData.triangles;
                    triangles.indexBuffer = mesh->buffers->indexBuffer;
                    triangles.indexOffset = uint64_t(mesh->indexOffset + geometry->indexOffsetInMesh) * sizeof(uint32_t);
                    triangles.indexFormat = nvrhi::Format::R32_UINT;
                    triangles.indexCount = geometry->numIndices;
                    triangles.vertexBuffer = mesh->buffers->vertexBuffer;
                    triangles.vertexOffset = positions.byteOffset
                        + uint64_t(mesh->vertexOffset + geometry->vertexOffsetInMesh) * sizeof(math::float3);
                    triangles.vertexFormat = nvrhi::Format::RGB32_FLOAT;
                    triangles.vertexStride = sizeof(math::float3);
                    triangles.vertexCount = geometry->numVertices;
                    geometryDesc.geometryType = nvrhi::rt::GeometryType::Triangles;
                    // Cutout and Transparent materials aren't opaque: rays ask about each hit on
                    // them. Once per ray each, so glass a ray passes tints it once.
                    geometryDesc.flags = (geometry->material && geometry->material->domain == engine::MaterialDomain::Opaque)
                        ? nvrhi::rt::GeometryFlags::Opaque
                        : nvrhi::rt::GeometryFlags::NoDuplicateAnyHitInvocation;
                    desc.bottomLevelGeometries.push_back(geometryDesc);
                }
                // P4: the parts' micromaps; in a mesh with any, the other parts' whole-triangle states.
                Micromaps* meshMicromaps = nullptr;
                for (size_t g = 0; g < mesh->geometries.size() && !meshMicromaps; ++g)
                    if (auto found = partMicromaps.find({ mesh->geometries[g]->material.get(), mesh->geometries[g]->indexOffsetInMesh });
                        found != partMicromaps.end())
                        meshMicromaps = found->second;
                if (meshMicromaps)
                    for (size_t g = 0; g < mesh->geometries.size(); ++g)
                    {
                        auto& triangles = desc.bottomLevelGeometries[g].geometryData.triangles;
                        triangles.ommIndexFormat = nvrhi::Format::R32_UINT;
                        auto found = partMicromaps.find({ mesh->geometries[g]->material.get(), mesh->geometries[g]->indexOffsetInMesh });
                        if (found != partMicromaps.end())
                        {
                            triangles.opacityMicromap = found->second->array;
                            triangles.ommIndexBuffer = found->second->indices;
                            triangles.pOmmUsageCounts = found->second->uses.data();
                            triangles.numOmmUsageCounts = uint32_t(found->second->uses.size());
                        }
                        else
                        {
                            triangles.opacityMicromap = meshMicromaps->array;   // (linked, none of it used)
                            const bool opaque = (desc.bottomLevelGeometries[g].flags & nvrhi::rt::GeometryFlags::Opaque) != 0;
                            triangles.ommIndexBuffer = opaque ? m_solidTriangles : m_askTriangles;
                        }
                    }

                mesh->accelStruct = device->createAccelStruct(desc);
                nvrhi::utils::BuildBottomLevelAccelStruct(commandList, mesh->accelStruct, desc);
                record.rayTraced = true;
                record.blas = mesh->accelStruct.Get();
                if (deforms || rebuildable.count(mesh.get()) != 0)
                    m_updatable[uint32_t(m_infos.size())] = desc;
                ++built;
            }

            m_indices[mesh.get()] = uint32_t(m_infos.size());
            m_infos.push_back(mesh);
            m_table.push_back(record);
        }

        commandList->close();
        device->executeCommandList(commandList);
        device->waitForIdle();
        device->runGarbageCollection();
        log::debug("Built %u bottom-level acceleration structures", built);
    }

    nvrhi::rt::IAccelStruct* MeshLibrary::Blas(uint32_t index) const
    {
        return index < m_table.size() ? static_cast<nvrhi::rt::IAccelStruct*>(m_table[index].blas) : nullptr;
    }

    const nvrhi::rt::AccelStructDesc* MeshLibrary::UpdatableDesc(uint32_t index) const
    {
        auto it = m_updatable.find(index);
        return it != m_updatable.end() ? &it->second : nullptr;
    }

    bool MeshLibrary::RebuildBlas(nvrhi::ICommandList* commandList, uint32_t index) const
    {
        const nvrhi::rt::AccelStructDesc* desc = UpdatableDesc(index);
        nvrhi::rt::IAccelStruct* blas = Blas(index);
        if (!desc || !blas)
            return false;
        commandList->buildBottomLevelAccelStruct(blas, desc->bottomLevelGeometries.data(), desc->bottomLevelGeometries.size(), desc->buildFlags);
        return true;
    }

    uint32_t MeshLibrary::IndexOf(const engine::MeshInfo* mesh) const
    {
        auto it = m_indices.find(mesh);
        return it != m_indices.end() ? it->second : UINT32_MAX;
    }

    void MeshLibrary::TallyMemory(GpuMemoryTally& tally) const
    {
        using namespace memory;
        for (const auto& [bake, maps] : m_micromaps)
            if (maps)
            {
                tally.Add(kRayTracing, maps->indices.Get(), "Opacity micromaps' triangle states");
                // The arrays themselves: the driver's size isn't asked for in NVRHI, so their states (two bits
                // a micro-triangle) and an 8-byte entry per map, about what the driver keeps.
                if (maps->array && maps->bake)
                    tally.AddBytes(kRayTracing, "Opacity micromaps (estimated)", maps->bake->data.size() + 8 * maps->bake->maps.size());
            }
        tally.AddAll(kRayTracing, m_solidTriangles, m_askTriangles);
    }

    std::vector<uint32_t> MeshLibrary::SeeThroughGeometries(uint32_t& geometryCount) const
    {
        std::vector<uint32_t> found;
        geometryCount = 0;
        for (const std::shared_ptr<donut::engine::MeshInfo>& mesh : m_infos)
            if (mesh)
                for (const std::shared_ptr<donut::engine::MeshGeometry>& geometry : mesh->geometries)
                {
                    const uint32_t index = uint32_t(geometry->globalGeometryIndex);
                    geometryCount = std::max(geometryCount, index + 1);
                    if (geometry->material && geometry->material->domain == donut::engine::MaterialDomain::Transmissive)
                        found.push_back(index);
                }
        return found;
    }
}
