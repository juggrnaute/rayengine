// RayEngine - the GPU scene: the renderer's view of the ECS.
//
// Renderers read only this (the instance buffer and the TLAS), never the ECS itself, so the
// renderer can be swapped without touching scenes or the editor. It changes only when the scene
// does: a static scene is uploaded once; when instances only move (a gizmo drag), just those are
// updated, and each keeps last frame's transform for motion vectors; when instances are added,
// removed or given another mesh, the instance list is rebuilt.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "deform/PlaceParameters.h"
#include "render/GpuSceneBuilder.h"
#include "particles/Particles.h"
#include "stats/Profiler.h"

#include <nvrhi/nvrhi.h>
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ray
{
    class MeshLibrary;
    class LeanPass;
    class DeformPass;

    class GpuMemoryTally;
    class GpuScene
    {
    public:
        // Its images and buffers on the graphics card (the Stats panel's Memory: stats/GpuMemoryTally.h).
        void TallyMemory(GpuMemoryTally& tally) const;
        // `surfaceProperties`: the materials' property blocks (SceneUpload), made with the meshes
        // this scene's instances use.
        GpuScene(nvrhi::IDevice* device, nvrhi::IBuffer* surfaceProperties) : m_device(device), m_surfaceProperties(surfaceProperties) {}

        // Brings the GPU copy up to date with the world. Records uploads and the TLAS build, and
        // reports their times to the profiler, if given.
        void Update(nvrhi::ICommandList* commandList, SceneWorld& world, const MeshLibrary& meshes, Profiler* profiler = nullptr);

        // Leaning (Deform D1): `meshLeans[m]` is nonzero for a mesh (MeshTable index) with a
        // material whose shader has a Lean function. Every instance of such a mesh is leaned by
        // `lean` every frame, and the TLAS is then built every frame, from a GPU copy of its
        // instance list (`geometry`: Donut's geometry buffer, which the pass reads materials from).
        // Without leaning meshes nothing changes: the TLAS is built only when instances change.
        void SetLeaning(LeanPass* lean, std::vector<uint8_t> meshLeans, nvrhi::IBuffer* geometry);
        // How many instances lean (0 when the lean pass isn't loaded).
        [[nodiscard]] size_t LeaningCount() const { return m_lean ? m_leanList.size() : 0; }
        // Deforming meshes (Deform D2): `deform` moves their vertices and refits their BLASes each
        // frame, after the instances are brought up to date and before the TLAS, which is then built
        // every frame. Null (or a pass without jobs): nothing deforms.
        void SetDeformPass(DeformPass* deform);
        // Deform D3: `copies[m]` lists the meshes (MeshTable indices, copy 0 first, which is m itself)
        // an instance placing mesh m is given one of, by a hash of its entity (stable while it moves).
        // D5: for a mesh in `perInstance`, each instance gets a copy of its own instead, in turn.
        // Set before the first Update.
        void SetCopies(std::unordered_map<uint32_t, std::vector<uint32_t>> copies, std::unordered_set<uint32_t> perInstance = {})
        {
            m_copies = std::move(copies);
            m_perInstance = std::move(perInstance);
        }
        // Deform D5: more instances of a Per Instance mesh than it has copies (instances were
        // added), so the meshes should be uploaded again with more; until then the extra instances
        // share. False once the most copies (kMaxDeformPerInstance) are made.
        [[nodiscard]] bool NeedsMoreCopies() const { return m_needsMoreCopies; }

        // Solid particles (particles P4): each emitter's slots, instances of `mesh` (a MeshTable index),
        // at the end of the instance list, in order. Set every frame (empty: none); a change of the
        // emitters, their meshes or capacities rebuilds the instance list (as adding an object does).
        // `write` is called every frame there are any, after the instances and before the TLAS build,
        // with where each emitter's slots are (`first` its pool slot, as the particles have it): it
        // writes their transforms into the instance buffer and the TLAS's instance list (on the GPU).
        struct SolidGroup
        {
            uint64_t entity = 0;
            uint32_t mesh = 0;
            uint32_t capacity = 0;
            uint32_t first = 0;
        };
        using SolidWriter = std::function<void(nvrhi::ICommandList*, const std::vector<shader::SolidParticleEmitter>&,
            nvrhi::IBuffer* instances, nvrhi::IBuffer* tlasInstances)>;
        void SetSolidParticles(std::vector<SolidGroup> groups, SolidWriter write);
        // Solid particle slots in the instance list (0: none).
        [[nodiscard]] size_t SolidSlotCount() const { return m_data.instances.size() - m_solidStart; }

        // Meshes' BLASes were built again (terrain T2: a sculpted tile): the TLAS is built again at
        // the end of the next Update. Instances and their indices are unchanged.
        void MeshesChanged()
        {
            m_tlasDirty = true;
            m_tlasSceneChanged = true;
        }

        // Frames where only leaning instances sway or deforming meshes change shape (nothing placed,
        // added or moved): the TLAS refitted, not built again (2026-11-05: less GPU time, and a refit
        // asks for much less scratch memory). Off: built every frame, as before (a measurement switch:
        // View > Debug > Measurements > Rebuild the TLAS Every Frame).
        void SetTlasRefit(bool refit) { m_tlasRefit = refit; }
        // The TLAS built for speed of building rather than of tracing (PreferFastBuild), the default
        // since 2026-11-19: the author's TLAS build while flying 0.85 to 0.73 ms, Rendering unchanged at
        // 8.9 ms ("a predictable, solid gain"). Off: View > Debug > Measurements > TLAS Built for
        // Tracing. A change makes it again: the next Update rebuilds the list.
        void SetTlasFastBuild(bool fast)
        {
            if (fast == m_tlasFastBuild)
                return;
            m_tlasFastBuild = fast;
            m_tlas = nullptr;
            m_tlasBuilt = false;
        }
        // Where the camera is and the Wind's Sway Distance (0: everywhere), for this frame's lean.
        void SetLeanView(const donut::math::float3& camera, float swayDistance)
        {
            m_leanCamera = camera;
            m_swayDistance = swayDistance;
        }
        [[nodiscard]] bool TlasRefit() const { return m_tlasRefit; }

        // Whether instances or meshes move every frame (leaning or deforming): what depends on
        // positions (the light list's) follows each frame.
        // (Solid particles move every frame too, but have no lights: nothing to follow, P4.)
        [[nodiscard]] bool MovesEveryFrame() const { return LeaningCount() > 0 || m_deformRan; }

        [[nodiscard]] nvrhi::IBuffer* GetInstanceBuffer() const { return m_instanceBuffer; }
        [[nodiscard]] nvrhi::rt::IAccelStruct* GetTlas() const { return m_tlas; }
        // The materials' property blocks (shaders/surface/SurfaceProperties.hlsli, t17).
        [[nodiscard]] nvrhi::IBuffer* GetSurfaceProperties() const { return m_surfaceProperties; }
        [[nodiscard]] const GpuSceneData& Data() const { return m_data; }

        // Changes whenever the instance list is rebuilt (instances added, removed or given another
        // mesh): instance indices may then mean other entities, so per-instance data (the light
        // list, the selection mask, a pending pick) must be rebuilt.
        [[nodiscard]] uint64_t ContentVersion() const { return m_contentVersion; }
        // Changes whenever instances move without the list changing: indices stay valid, only
        // positions changed (light positions must follow; history can be kept).
        [[nodiscard]] uint64_t TransformVersion() const { return m_transformVersion; }
        // How many instances the last update touched (all of them after a rebuild).
        [[nodiscard]] size_t LastUpdatedCount() const { return m_lastUpdated; }
        // Terrain grass and trees: an engine-made instance placed straight into the list at the next
        // Update, as a jump, not through its entity's Transform (DirectPlacements).
        void PlaceDirect(flecs::entity_t entity, const donut::math::affine3& world) { m_direct.Place(entity, world); }
        // Its owner moved: false if it wasn't placed directly (move its Transform instead).
        bool ShiftDirect(flecs::entity_t entity, const donut::math::float3& delta) { return m_direct.Shift(entity, delta); }
        // The last second's TLAS updates: refits, and builds by why (Stats, under Scene).
        [[nodiscard]] const TlasSecond& TlasLastSecond() const { return m_tlasTally.LastSecond(); }

    private:
        void Rebuild(nvrhi::ICommandList* commandList, SceneWorld& world, const MeshLibrary& meshes, Profiler* profiler);
        void UpdateMoved(nvrhi::ICommandList* commandList, SceneWorld& world, Profiler* profiler);
        void UpdateDirect(nvrhi::ICommandList* commandList, Profiler* profiler);
        // Instances whose transforms changed: their TLAS entries, lean rest and GPU copies.
        void TakeChanged(nvrhi::ICommandList* commandList, std::vector<uint32_t>& changed, bool anyMoved);
        void UploadInstances(nvrhi::ICommandList* commandList, std::vector<uint32_t>& changed);
        void BuildTlas(nvrhi::ICommandList* commandList, Profiler* profiler);
        void FindLeaning();
        void LeanAndBuildTlas(nvrhi::ICommandList* commandList, Profiler* profiler);
        [[nodiscard]] bool Deforming() const;   // a deform pass with jobs, ready

        nvrhi::DeviceHandle m_device;
        GpuSceneData m_data;
        GpuSceneMoves m_moves;
        nvrhi::BufferHandle m_instanceBuffer;
        nvrhi::BufferHandle m_surfaceProperties;
        size_t m_instanceCapacity = 0;
        nvrhi::rt::AccelStructHandle m_tlas;
        size_t m_tlasCapacity = 0;
        bool m_tlasBuilt = false;
        std::vector<nvrhi::rt::InstanceDesc> m_tlasInstances;
        uint64_t m_builtVersion = 0;
        uint64_t m_builtStructure = 0;
        bool m_tlasFastBuild = true;
        // A build's or refit's flags (a refit must have the build's, PerformUpdate aside).
        [[nodiscard]] nvrhi::rt::AccelStructBuildFlags TlasFlags(bool refit) const
        {
            return (refit ? nvrhi::rt::AccelStructBuildFlags::PerformUpdate : nvrhi::rt::AccelStructBuildFlags::None)
                | (m_tlasFastBuild ? nvrhi::rt::AccelStructBuildFlags::PreferFastBuild : nvrhi::rt::AccelStructBuildFlags::None);
        }
        uint64_t m_contentVersion = 0;
        uint64_t m_transformVersion = 0;
        size_t m_lastUpdated = 0;
        bool m_tlasDirty = false;                       // instances changed: the TLAS is built at the end of Update
        bool m_tlasSceneChanged = false;                // (why: placed, added, removed, another mesh, sculpted)
        bool m_tlasMoved = false;                       // (why: instances moved)
        MoveTally m_frameMoves;                         // this frame's
        DirectPlacements m_direct;
        std::vector<shader::PlacedInstance> m_placeQueue;   // for the place pass this frame (UpdateDirect)
        std::vector<nvrhi::rt::IAccelStruct*> m_tlasBlas;   // each TLAS entry's BLAS, kept while it's inactive
        TlasTally m_tlasTally;
        DeformPass* m_deform = nullptr;                 // meshes deform: the TLAS is built every frame
        std::unordered_map<uint32_t, std::vector<uint32_t>> m_copies;   // a deforming mesh's copies (Deform D3)
        std::unordered_set<uint32_t> m_perInstance;     // meshes whose copies go one per instance (D5)
        std::vector<uint32_t> m_instanceOfMesh;         // D5: a Per Instance copy's instance, by mesh (UINT32_MAX: none)
        std::vector<float> m_phaseOfMesh;               // D5: its phase
        std::vector<uint8_t> m_meshUsed;                // by mesh: 1 if an instance draws it (unused copies aren't deformed)
        bool m_needsMoreCopies = false;
        bool m_deformRan = false;                       // the last update moved vertices (the TLAS follows)

        // Solid particles (P4).
        std::vector<SolidGroup> m_solidGroups;          // as last set
        std::vector<SolidGroup> m_solidBuilt;           // as the instance list holds them (`first` unused)
        std::vector<uint32_t> m_solidInstance;          // each built group's first instance
        size_t m_solidStart = 0;                        // the first slot's instance (the list's size: none)
        SolidWriter m_solidWrite;
        bool m_solidFresh = false;                      // the GPU copies of the slots are the CPU's (rebuilt)
        [[nodiscard]] bool SolidChanged() const;
        void AddSolidSlots(const MeshLibrary& meshes);

        // Leaning (Deform D1).
        LeanPass* m_lean = nullptr;
        donut::math::float3 m_leanCamera = donut::math::float3(0.f);
        float m_swayDistance = 0.f;
        std::vector<uint8_t> m_meshLeans;
        nvrhi::BufferHandle m_geometry;
        std::vector<uint32_t> m_leanList;               // leaning instances' indices
        std::vector<int32_t> m_leanSlot;                // per instance: its place in m_leanList, or -1
        std::vector<shader::GpuInstance> m_leanRest;    // leaning instances as placed (the pass leans these)
        bool m_leanRestDirty = false;
        bool m_tlasBufferDirty = false;                 // the GPU copy of the TLAS's instance list is behind
        bool m_tlasBufferWhole = true;                  // ... all of it (else only m_tlasChanged's entries)
        std::vector<uint32_t> m_tlasChanged;            // instances moved since the GPU copy was written
        bool m_tlasRefit = true;
        const nvrhi::rt::IAccelStruct* m_tlasFullFor = nullptr;   // the TLAS last built in full, and its instance count:
        size_t m_tlasFullCount = 0;                     // a refit needs the same TLAS and count
        // Whether this frame's TLAS can be refitted (nothing but sway and shape changes since a full build).
        [[nodiscard]] bool CanRefitTlas(size_t count) const;
        void TlasBuilt(bool refitted, size_t count);
        nvrhi::BufferHandle m_leanListBuffer;
        nvrhi::BufferHandle m_leanRestBuffer;
        nvrhi::BufferHandle m_tlasInstanceBuffer;
        size_t m_tlasBufferCapacity = 0;
    };
}
