// RayEngine - GPU scene instance list.
// Copyright (c) 2026 RayEngine contributors.

#include "render/GpuSceneBuilder.h"

#include <cmath>
#include <iterator>
#include "render/Zeroed.h"

#include <algorithm>
#include <cstring>

using namespace donut::math;

namespace ray
{
    void BuildGpuSceneData(SceneWorld& world, const MeshTable& meshes, GpuSceneData& out)
    {
        out.instances.clear();
        out.entities.clear();
        out.meshes.clear();
        out.geometryInstanceCount = 0;

        world.World().each([&](flecs::entity entity, const WorldTransform& transform, const StaticMesh& mesh)
        {
            if (mesh.mesh >= meshes.size() || !meshes[mesh.mesh].rayTraced || !SceneWorld::ActiveInHierarchy(entity)
                || !world.InCurrentStage(entity))
                return;   // nothing to draw, switched off (itself, or something it hangs under), or not in
                          // the stage shown (prefab edit mode shows only its own entities)
            const MeshRecord& record = meshes[mesh.mesh];

            shader::GpuInstance instance = Zeroed<shader::GpuInstance>();
            affineToColumnMajor(transform.value, instance.transform);
            affineToColumnMajor(transform.value, instance.prevTransform);
            instance.firstGeometryIndex = record.firstGeometryIndex;
            instance.geometryCount = record.geometryCount;
            instance.firstGeometryInstance = out.geometryInstanceCount;
            instance.flags = entity.has<WaterTile>() ? GPU_INSTANCE_WATER : 0u;

            out.geometryInstanceCount += record.geometryCount;
            out.instances.push_back(instance);
            out.entities.push_back(entity.id());
            out.meshes.push_back(mesh.mesh);
        });
    }

    void GpuSceneMoves::Reset(const GpuSceneData& data)
    {
        index.clear();
        index.reserve(data.entities.size());
        for (uint32_t i = 0; i < data.entities.size(); ++i)
            index.emplace(data.entities[i], i);
        settling.clear();
    }

    std::vector<uint32_t> ApplyMoves(SceneWorld& world, const std::vector<flecs::entity_t>& moved, GpuSceneData& data,
        GpuSceneMoves& moves, bool& anyMoved, MoveTally* tally)
    {
        std::vector<uint32_t> changed = std::move(moves.settling);
        moves.settling.clear();
        for (uint32_t i : changed)
            std::memcpy(data.instances[i].prevTransform, data.instances[i].transform, sizeof(data.instances[i].transform));

        // An entity can be reported twice (transforms resolved twice in one frame): once is enough,
        // a second pass would overwrite its previous transform with the new one.
        std::vector<flecs::entity_t> unique = moved;
        std::sort(unique.begin(), unique.end());
        unique.erase(std::unique(unique.begin(), unique.end()), unique.end());

        anyMoved = false;
        for (flecs::entity_t id : unique)
        {
            const auto it = moves.index.find(id);
            if (it == moves.index.end())
                continue;   // draws nothing (or was added since the list was built: that rebuilds it)
            const flecs::entity entity(world.World(), id);
            const WorldTransform* transform = entity.is_alive() ? entity.try_get<WorldTransform>() : nullptr;
            if (!transform)
                continue;
            shader::GpuInstance& instance = data.instances[it->second];
            float now[12];
            affineToColumnMajor(transform->value, now);
            if (tally)
            {
                const float* was = instance.transform;   // (the position is its 4th, 8th and 12th values)
                const float dx = now[3] - was[3], dy = now[7] - was[7], dz = now[11] - was[11];
                tally->Add(std::sqrt(dx * dx + dy * dy + dz * dz), entity.has<Teleported>());
            }
            // prevTransform already holds what was drawn last frame (it was caught up above if
            // this instance was settling, and is the old transform otherwise).
            if (entity.has<Teleported>())
            {
                // A jump (water W3: an Ocean's tile stepping with the camera): no motion, so last
                // frame's transform is the new one, and nothing settles after it.
                std::memcpy(instance.transform, now, sizeof(now));
                std::memcpy(instance.prevTransform, now, sizeof(now));
                entity.remove<Teleported>();
                changed.push_back(it->second);
                anyMoved = true;
                continue;
            }
            std::memcpy(instance.prevTransform, instance.transform, sizeof(now));
            std::memcpy(instance.transform, now, sizeof(now));
            moves.settling.push_back(it->second);
            changed.push_back(it->second);
            anyMoved = true;
        }
        std::sort(changed.begin(), changed.end());
        changed.erase(std::unique(changed.begin(), changed.end()), changed.end());
        std::sort(moves.settling.begin(), moves.settling.end());
        moves.settling.erase(std::unique(moves.settling.begin(), moves.settling.end()), moves.settling.end());
        return changed;
    }

    void DirectPlacements::Place(flecs::entity_t entity, const affine3& world)
    {
        std::array<float, 12>& to = placed[entity];
        affineToColumnMajor(world, to.data());
        pending.push_back(entity);
    }

    bool ScaledToNothing(const float* t)
    {
        for (int row = 0; row < 3; ++row)
            for (int column = 0; column < 3; ++column)
                if (t[row * 4 + column] != 0.f)
                    return false;
        return true;
    }

    std::vector<UploadRun> UploadRuns(const std::vector<uint32_t>& changed, uint32_t maxGap)
    {
        std::vector<UploadRun> runs;
        for (uint32_t i : changed)
        {
            if (!runs.empty() && i >= runs.back().first + runs.back().count && i - (runs.back().first + runs.back().count) <= maxGap)
                runs.back().count = i - runs.back().first + 1;
            else if (runs.empty() || i >= runs.back().first + runs.back().count)
                runs.push_back({ i, 1 });
        }
        return runs;
    }

    bool DirectPlacements::Shift(flecs::entity_t entity, const float3& delta)
    {
        const auto it = placed.find(entity);
        if (it == placed.end())
            return false;
        it->second[3] += delta.x;
        it->second[7] += delta.y;
        it->second[11] += delta.z;
        pending.push_back(entity);
        return true;
    }

    void OverlayDirect(DirectPlacements& direct, GpuSceneData& data, const GpuSceneMoves& moves)
    {
        // Walks the list (an array) and looks each instance up, rather than walking the placements
        // and making a new table of those kept: that cost 7 to 11 ms on 100,000 (2026-11-19).
        size_t found = 0;
        for (size_t i = 0; i < data.entities.size(); ++i)
        {
            const auto it = direct.placed.find(data.entities[i]);
            if (it == direct.placed.end())
                continue;
            shader::GpuInstance& instance = data.instances[i];
            std::memcpy(instance.transform, it->second.data(), sizeof(instance.transform));
            std::memcpy(instance.prevTransform, it->second.data(), sizeof(instance.prevTransform));
            ++found;
        }
        // Some no longer in the list (removed): forgotten.
        if (found < direct.placed.size())
            for (auto it = direct.placed.begin(); it != direct.placed.end();)
                it = moves.index.count(it->first) ? std::next(it) : direct.placed.erase(it);
        direct.pending.clear();
    }

    std::vector<uint32_t> ApplyDirect(DirectPlacements& direct, GpuSceneData& data, const GpuSceneMoves& moves, MoveTally* tally)
    {
        std::vector<uint32_t> changed;
        changed.reserve(direct.pending.size());
        for (flecs::entity_t entity : direct.pending)
        {
            const auto it = moves.index.find(entity);
            const auto placed = direct.placed.find(entity);
            if (it == moves.index.end() || placed == direct.placed.end())
                continue;   // (not in the list yet: the next rebuild puts it back, OverlayDirect)
            shader::GpuInstance& instance = data.instances[it->second];
            const float* now = placed->second.data();
            if (tally)
            {
                const float dx = now[3] - instance.transform[3], dy = now[7] - instance.transform[7], dz = now[11] - instance.transform[11];
                tally->Add(std::sqrt(dx * dx + dy * dy + dz * dz), true);
            }
            std::memcpy(instance.transform, now, sizeof(instance.transform));
            std::memcpy(instance.prevTransform, now, sizeof(instance.prevTransform));
            changed.push_back(it->second);
        }
        direct.pending.clear();
        std::sort(changed.begin(), changed.end());
        changed.erase(std::unique(changed.begin(), changed.end()), changed.end());
        return changed;
    }

    uint64_t DeformCopyKey(SceneWorld& world, flecs::entity_t id)
    {
        const flecs::entity entity(world.World(), id);
        if (!entity.is_alive())
            return id;
        const flecs::entity owner = SceneWorld::OwnerEntity(entity);
        const InstanceInfo* info = owner.is_alive() ? owner.try_get<InstanceInfo>() : nullptr;
        if (!info || info->id.empty())
            return id;
        uint64_t hash = 1469598103934665603ull;   // (FNV-1a over the ID's characters)
        for (const char c : info->id)
            hash = (hash ^ uint8_t(c)) * 1099511628211ull;
        return hash;
    }

    uint32_t DeformCopyFor(uint64_t key, uint32_t count)
    {
        if (count < 2)
            return 0;
        // A 64-bit mix (splitmix64's finish): neighbouring keys land on unrelated copies.
        uint64_t x = key + 0x9e3779b97f4a7c15ull;
        x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
        x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
        x ^= x >> 31;
        return uint32_t(x % count);
    }

    DeformCopyAssignment AssignDeformCopies(GpuSceneData& data, const MeshTable& meshes,
        const std::unordered_map<uint32_t, std::vector<uint32_t>>& copies, const std::unordered_set<uint32_t>& perInstance,
        uint32_t maxCopies, const std::function<uint64_t(size_t instance)>& keyOf)
    {
        DeformCopyAssignment result;
        result.instanceOfMesh.assign(meshes.size(), UINT32_MAX);
        result.phaseOfMesh.assign(meshes.size(), 0.f);
        result.used.assign(meshes.size(), 0);
        // (Which meshes some instance draws, once each has its copy: a copy none draws isn't moved.)
        const auto markUsed = [&] {
            for (size_t i = 0; i < data.instances.size() && i < data.meshes.size(); ++i)
                if (data.meshes[i] < meshes.size())
                    result.used[data.meshes[i]] = 1;
        };
        if (copies.empty())
        {
            markUsed();
            return result;
        }
        std::unordered_map<uint32_t, uint32_t> next;   // (per Per Instance mesh: its next copy)
        for (size_t i = 0; i < data.instances.size() && i < data.meshes.size(); ++i)
        {
            const auto found = copies.find(data.meshes[i]);
            if (found == copies.end() || found->second.empty())
                continue;
            const uint32_t count = uint32_t(found->second.size());
            uint32_t copy = UINT32_MAX;
            if (perInstance.count(found->first))
            {
                uint32_t& n = next[found->first];
                if (n >= count && count < maxCopies)
                    result.needsMore = true;
                copy = found->second[n % count];
                const bool own = n < count;   // (a shared one stays placed where its first instance stands)
                ++n;
                if (own && copy < meshes.size())
                {
                    result.instanceOfMesh[copy] = uint32_t(i);
                    result.phaseOfMesh[copy] = float(DeformCopyFor(keyOf(i), 65536u)) / 65536.f;   // (mixed: raw IDs too)
                }
            }
            else if (count >= 2)
                copy = found->second[DeformCopyFor(keyOf(i), count)];
            if (copy >= meshes.size())
                continue;
            data.meshes[i] = copy;
            data.instances[i].firstGeometryIndex = meshes[copy].firstGeometryIndex;
        }
        markUsed();
        return result;
    }
}
