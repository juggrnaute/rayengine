// RayEngine - the meshes the renderer can draw: Donut's loaded meshes, one BLAS each, and the
// plain MeshTable the GPU scene builder reads. (Donut loads mesh files until the asset system
// replaces it.)
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "scene/MeshTable.h"

#include <nvrhi/nvrhi.h>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace donut::engine { class SceneGraph; struct MeshInfo; }

namespace ray { struct MicromapUpload; struct MicromapBake; }

namespace ray
{
    class GpuMemoryTally;
    class MeshLibrary
    {
    public:
        // Its images and buffers on the graphics card (the Stats panel's Memory: stats/GpuMemoryTally.h).
        void TallyMemory(GpuMemoryTally& tally) const;
        // Takes every mesh in the scene graph and builds a BLAS for each static triangle mesh.
        // Blocks until the BLASes are built.
        // `deforming` (Deform D2): meshes whose vertices move every frame; their BLASes are built so
        // they can be refitted, and their build descriptions kept (UpdatableDesc).
        // `rebuildable` (terrain T2): meshes whose vertices are written again now and then (a
        // terrain tile as it's sculpted); their build descriptions are kept too, for RebuildBlas.
        // `micromaps` (performance P4): the mesh parts with opacity micromaps (SceneUpload), linked into
        // their BLASes; a mesh's other parts get a whole-triangle state each (the APIs want every part
        // of a BLAS with micromaps to have them).
        void Build(nvrhi::IDevice* device, const donut::engine::SceneGraph& sceneGraph,
            const std::unordered_set<const donut::engine::MeshInfo*>& deforming = {},
            const std::unordered_set<const donut::engine::MeshInfo*>& rebuildable = {},
            const std::vector<MicromapUpload>* micromaps = nullptr);

        [[nodiscard]] const MeshTable& Table() const { return m_table; }
        [[nodiscard]] const donut::engine::MeshInfo& Info(uint32_t index) const { return *m_infos[index]; }
        [[nodiscard]] nvrhi::rt::IAccelStruct* Blas(uint32_t index) const;
        // A deforming mesh's BLAS description (to refit it with), or null.
        [[nodiscard]] const nvrhi::rt::AccelStructDesc* UpdatableDesc(uint32_t index) const;

        // Builds a rebuildable mesh's BLAS again from its vertices as they are now (a full build,
        // not a refit: sculpting moves vertices far, and a refit keeps the old tree's shape). The
        // TLAS must be built again after (GpuScene::MeshesChanged). False for another mesh.
        bool RebuildBlas(nvrhi::ICommandList* commandList, uint32_t index) const;

        // MeshTable index of a Donut mesh, or UINT32_MAX.
        [[nodiscard]] uint32_t IndexOf(const donut::engine::MeshInfo* mesh) const;
        // Glass: the global geometry indices of every geometry whose material is see-through (the
        // Transparent model: Donut's Transmissive domain), and how many geometries there are in all.
        [[nodiscard]] std::vector<uint32_t> SeeThroughGeometries(uint32_t& geometryCount) const;

    private:
        std::vector<std::shared_ptr<donut::engine::MeshInfo>> m_infos;
        std::unordered_map<const donut::engine::MeshInfo*, uint32_t> m_indices;
        MeshTable m_table;
        std::unordered_map<uint32_t, nvrhi::rt::AccelStructDesc> m_updatable;
        // P4: each bake's micromaps on the GPU (shared by a mesh's deforming copies), and the
        // whole-triangle states for the other parts of meshes that have some.
        struct Micromaps
        {
            std::shared_ptr<const MicromapBake> bake;
            nvrhi::rt::OpacityMicromapHandle array;
            nvrhi::BufferHandle indices;                // a state or map number per triangle (int32)
            std::vector<nvrhi::rt::OpacityMicromapUsageCount> uses;
        };
        std::unordered_map<const MicromapBake*, std::unique_ptr<Micromaps>> m_micromaps;
        nvrhi::BufferHandle m_solidTriangles;           // kMicromapFullyOpaque, for opaque parts
        nvrhi::BufferHandle m_askTriangles;             // kMicromapFullyUnknownOpaque, for parts that ask (glass)
    };
}
