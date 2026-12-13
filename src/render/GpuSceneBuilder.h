// RayEngine - builds the GPU scene contract's instance list from the ECS, and updates it when
// instances only move. Plain CPU code with no graphics API, so it is covered by the tests.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "SceneTypes.h"
#include "render/TlasTally.h"
#include "scene/MeshTable.h"
#include "scene/SceneWorld.h"

#include <array>
#include <functional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ray
{
    struct GpuSceneData
    {
        std::vector<shader::GpuInstance> instances;     // index = TLAS instance ID
        std::vector<flecs::entity_t> entities;          // which entity each instance came from
        std::vector<uint32_t> meshes;                   // MeshTable index of each instance
        uint32_t geometryInstanceCount = 0;             // total over all instances
    };

    // One instance per entity with a WorldTransform and a ray-traced StaticMesh. Nothing moves:
    // every previous transform is the current one.
    void BuildGpuSceneData(SceneWorld& world, const MeshTable& meshes, GpuSceneData& out);

    // What updating moved instances needs between updates. Static instances cost nothing here
    // beyond their entry in `index`; only instances that moved last time are remembered.
    struct GpuSceneMoves
    {
        std::unordered_map<flecs::entity_t, uint32_t> index;   // entity -> instance
        std::vector<uint32_t> settling;     // moved in the last update: previous transform still differs

        void Reset(const GpuSceneData& data);
    };

    // Deform D3: which of a deforming mesh's `count` bent copies goes with `key` (0 to count - 1),
    // a well-mixed hash, so neighbours get unrelated copies.
    uint32_t DeformCopyFor(uint64_t key, uint32_t count);
    // The key an entity's copy is picked by: its instance's ID in the scene file (a part uses its
    // owner's), so every part of one placed plant gets the same copy (one moment of the sway), and
    // the same one each time the scene opens and while it moves; an entity of no instance, its ID.
    uint64_t DeformCopyKey(SceneWorld& world, flecs::entity_t entity);

    // Deform D3 and D5: gives each instance of a deforming mesh one of its copies (its mesh and
    // first geometry changed in `data`). `copies[m]` lists mesh m's copies (MeshTable indices, m
    // first). Shared copies are picked by `keyOf(instance)` (DeformCopyFor). For a mesh in
    // `perInstance` each instance takes the next unused copy: `instanceOfMesh[copy]` is then that
    // instance, and `phaseOfMesh[copy]` a number from its key, 0 to 1. More instances than copies
    // share them from the start again (each copy still deformed where its first instance stands),
    // and `needsMore` says so (unless `maxCopies` are made). `used[m]` is 1 when some instance draws
    // mesh m (after the copies are given out): the deform pass skips copies none draws (a loaded
    // plant with no instance in the scene costs nothing).
    struct DeformCopyAssignment
    {
        std::vector<uint32_t> instanceOfMesh;   // by MeshTable index; UINT32_MAX: no single owner
        std::vector<float> phaseOfMesh;
        std::vector<uint8_t> used;              // by MeshTable index: 1 if an instance draws it
        bool needsMore = false;
    };
    DeformCopyAssignment AssignDeformCopies(GpuSceneData& data, const MeshTable& meshes,
        const std::unordered_map<uint32_t, std::vector<uint32_t>>& copies, const std::unordered_set<uint32_t>& perInstance,
        uint32_t maxCopies, const std::function<uint64_t(size_t instance)>& keyOf);

    // Applies the world's moves (SceneWorld::TakeMoved) to the instance list without rebuilding
    // it. A moved instance gets its new transform and keeps the one it had as its previous
    // transform, so the renderer can tell how far each pixel moved; an instance that moved last
    // time but not now catches up (previous = current), or it would look as if still moving.
    // Returns the instances that changed, sorted; `anyMoved` is true if a transform changed (the
    // TLAS needs rebuilding; settling alone changes only previous transforms).

    // `tally`, if given, counts the instances that moved, the jumps among them and how far they went.
    std::vector<uint32_t> ApplyMoves(SceneWorld& world, const std::vector<flecs::entity_t>& moved, GpuSceneData& data,
        GpuSceneMoves& moves, bool& anyMoved, MoveTally* tally = nullptr);

    // Engine-made instances placed straight into the instance list, not through the ECS (terrain
    // grass and trees, 2026-11-19): going through it cost about 0.8 us a clump (its Transform and
    // Teleported tag, its world transform, then ApplyMoves), 12 ms when 15,000 came and went at
    // once. Each placement is a jump (no motion). The entity's own Transform is left as it was:
    // nothing else reads these entities' places (they're EngineMade, a click selects their owner).
    struct DirectPlacements
    {
        std::unordered_map<flecs::entity_t, std::array<float, 12>> placed;   // every one's latest (for a rebuilt list)
        std::vector<flecs::entity_t> pending;                                 // placed since the last ApplyDirect

        void Place(flecs::entity_t entity, const donut::math::affine3& world);
        // Moves a placed one by `delta` (its owner moved); false if it was never placed here (its
        // entity's Transform still says where it is).
        bool Shift(flecs::entity_t entity, const donut::math::float3& delta);
    };
    // An instance scaled to nothing (a hidden grass clump, or anything at scale 0): its TLAS entry gets
    // no BLAS, which makes it inactive: the build skips it, where a zero-sized one still costs as
    // much as any other (keeping spare grass clumps doubled the author's TLAS build, 2026-11-19).
    // `transform`: an instance's 12 values (GpuInstance::transform).
    bool ScaledToNothing(const float* transform);

    // Changed entries (sorted, no repeats) as runs to upload: [first, first + count). Runs closer than
    // `maxGap` entries merge, the unchanged ones between sent again: each upload costs about as much
    // as a few kilobytes of copying, and grass streaming changes thousands of scattered instances
    // (10 ms, an upload per run, in the author's grass field, 2026-11-19).
    struct UploadRun
    {
        uint32_t first = 0;
        uint32_t count = 0;
    };
    std::vector<UploadRun> UploadRuns(const std::vector<uint32_t>& changed, uint32_t maxGap);
    constexpr uint32_t kUploadGap = 32;   // entries (3.5 KB of instances, 2 KB of TLAS entries)

    // A rebuilt list (BuildGpuSceneData, which reads the ECS): every direct placement put back, and
    // those no longer in the list forgotten.
    void OverlayDirect(DirectPlacements& direct, GpuSceneData& data, const GpuSceneMoves& moves);
    // The pending placements written into the list, as jumps; returns the instances changed, sorted.
    std::vector<uint32_t> ApplyDirect(DirectPlacements& direct, GpuSceneData& data, const GpuSceneMoves& moves, MoveTally* tally = nullptr);
}
