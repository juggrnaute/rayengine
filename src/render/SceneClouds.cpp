// RayEngine - the scene's clouds.
// Copyright (c) 2026 RayEngine contributors.

#include "render/SceneClouds.h"

#include "scene/Components.h"
#include "sky/CloudVolume.h"
#include "pathtrace/ReferenceSteps.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

namespace ray
{
    SceneCloudSettings SceneClouds(SceneWorld& world, size_t* count)
    {
        // The one with the lowest entity ID, so the choice doesn't change from frame to frame.
        flecs::entity_t chosen = 0;
        SceneCloudSettings result;
        size_t on = 0;
        world.World().each([&](flecs::entity entity, const Clouds& clouds) {
            if (!clouds.enabled || !clouds.present || !world.InCurrentStage(entity) || !SceneWorld::ActiveInHierarchy(entity))
                return;
            ++on;
            if (chosen != 0 && entity.id() > chosen)
                return;
            chosen = entity.id();
            result.enabled = true;
            result.shader = clouds.shader;
            result.settings = clouds.settings;
            result.altitude = std::clamp(clouds.altitude, 1.f, 100000.f);
            result.thickness = std::clamp(clouds.thickness, 10.f, 20000.f);
            result.shadows = std::clamp(clouds.shadows, 0.f, 1.f);
        });
        if (count)
            *count = on;
        return result;
    }

    void SetEngineClouds(shader::EngineBlock& block, const SceneCloudSettings& clouds, uint32_t shader, int clearSkyTexture,
        bool volumetric)
    {
        const bool on = clouds.enabled && shader != CLOUD_SHADER_NONE;
        block.cloudShader = on ? shader : CLOUD_SHADER_NONE;
        block.cloudAltitude = on ? clouds.altitude : 0.f;
        block.cloudThickness = on && volumetric ? clouds.thickness : 0.f;
        block.cloudShadows = on ? clouds.shadows : 0.f;
        block.clearSkyTexture = clearSkyTexture;
        block.cloudPanoramaTexture = -1;   // (the viewer gives it when the panorama is drawn: K4b-2)
    }

    void SetEngineCloudShadows(shader::EngineBlock& block, int texture, uint32_t texels, float size, const donut::math::float3& camera,
        const donut::math::float3& sunDir)
    {
        block.cloudShadowTexture = -1;
        block.cloudShadowSize = 0.f;
        block.cloudShadowCenter = donut::math::float2(0.f);
        if (texture < 0 || texels == 0 || !(size > 0.f) || block.cloudShader == CLOUD_SHADER_NONE || !(sunDir.y > 0.f))
            return;
        // Where the sun's ray from the camera crosses the layer (flat here: the map is only placed by it).
        const float up = std::max(block.cloudAltitude - camera.y, 0.f);
        const float t = up / std::max(sunDir.y, 0.02f);
        const float texel = size / float(texels);
        const float x = camera.x + sunDir.x * t;
        const float z = camera.z + sunDir.z * t;
        block.cloudShadowTexture = texture;
        block.cloudShadowSize = size;
        block.cloudShadowCenter = donut::math::float2(std::round(x / texel) * texel, std::round(z / texel) * texel);
    }

    SurfaceBlock MakeEngineBlock(const shader::EngineBlock& engine, const SurfaceBlock* clouds)
    {
        static_assert(CLOUD_BLOCK_OFFSET + kCloudBlockWords * 4 <= sizeof(SurfaceBlock), "the clouds' block fits in the engine's");
        SurfaceBlock block = {};
        std::memcpy(block.data(), &engine, sizeof(engine));
        if (clouds && engine.cloudShader != CLOUD_SHADER_NONE)
            std::memcpy(block.data() + CLOUD_BLOCK_OFFSET / 4, clouds->data(), kCloudBlockWords * 4);
        return block;
    }

    uint32_t CloudVersion(const SurfaceBlock& engineBlock)
    {
        // FNV-1a over the clouds' words of the engine's values (not the shadow map's, which follows the
        // camera) and their shader's block.
        uint32_t hash = 2166136261u;
        const auto* bytes = reinterpret_cast<const unsigned char*>(engineBlock.data());
        auto add = [&](size_t from, size_t to) {
            for (size_t i = from; i < to; ++i)
            {
                hash ^= bytes[i];
                hash *= 16777619u;
            }
        };
        add(offsetof(shader::EngineBlock, cloudShader), offsetof(shader::EngineBlock, cloudShadowTexture));
        add(offsetof(shader::EngineBlock, cloudThickness), sizeof(shader::EngineBlock));   // (the slab, the panorama: K4b-2)
        add(CLOUD_BLOCK_OFFSET, sizeof(SurfaceBlock));
        return hash;
    }

    void SetCloudNoise(SurfaceBlock& engineBlock, int shapeTexture, int detailTexture)
    {
        auto half = [](int index) { return index >= 0 && index < 0xFFFF ? uint32_t(index) : 0xFFFFu; };
        engineBlock[CLOUD_BLOCK_OFFSET / 4 + 1] = half(shapeTexture) | (half(detailTexture) << 16);
    }

    uint32_t PanoramaKey(const SurfaceBlock& engineBlock, const donut::math::float3& sunDir, const donut::math::float3& sunIrradiance)
    {
        uint32_t hash = CloudVersion(engineBlock) ^ 0x9e3779b9u;
        auto add = [&](const void* data, size_t size) {
            const auto* bytes = static_cast<const unsigned char*>(data);
            for (size_t i = 0; i < size; ++i)
            {
                hash ^= bytes[i];
                hash *= 16777619u;
            }
        };
        add(&sunDir, sizeof(sunDir));
        add(&sunIrradiance, sizeof(sunIrradiance));
        return hash == 0 ? 1u : hash;   // (0: never marched)
    }

    CloudCoverPlan PlanCloudCover(bool wanted, uint32_t key, const donut::math::float2& camera, float time, const CloudCoverCopy& ready,
        bool makingOne, const CloudCoverCopy& making)
    {
        CloudCoverPlan plan;
        if (!wanted)
        {
            plan.dropReady = ready.made;
            return plan;
        }
        // (Its settings changed: the copy read shows the old clouds; until the new one is made, the
        // shader works its cover out as it did without one.)
        plan.dropReady = ready.made && ready.key != key;
        const bool readyGood = ready.made && !plan.dropReady;
        const bool stale = !readyGood || length(camera - ready.centre) > 0.5f * CLOUD_COVER_MOVE
            || std::abs(time - ready.time) > kCloudCoverKeepSeconds;
        // (One already being made for these settings, near enough the camera, carries on.)
        const bool makingGood = makingOne && making.key == key && length(camera - making.centre) <= 0.5f * CLOUD_COVER_MOVE
            && std::abs(time - making.time) <= kCloudCoverKeepSeconds;
        plan.start = stale && !makingGood;
        return plan;
    }

    PanoramaPlan PlanCloudPanorama(uint32_t key, uint32_t lastKey, uint32_t framesMarched, bool moving, bool cameraMoved,
        uint32_t settledRounds, uint32_t framesPerTurn)
    {
        PanoramaPlan plan;
        plan.startOver = key != lastKey || cameraMoved;
        const uint32_t frame = plan.startOver ? 0u : framesMarched;
        const uint32_t round = CLOUD_PANORAMA_STEP * CLOUD_PANORAMA_STEP * std::max(framesPerTurn, 1u);
        plan.replace = frame < round;
        plan.march = moving || frame < round * settledRounds;
        return plan;
    }

    uint64_t PanoramaCellsMarched(uint32_t turn, uint32_t step)
    {
        step = std::clamp(step, 1u, uint32_t(CLOUD_PANORAMA_STEP));
        const donut::math::uint2 cell = shader::ReferenceStepCell(turn % (step * step), step);
        uint64_t cells = 0;
        for (uint32_t y = cell.y; y < CLOUD_PANORAMA_STEP; y += step)
            for (uint32_t x = cell.x; x < CLOUD_PANORAMA_STEP; x += step)
                cells |= uint64_t(1) << (y * CLOUD_PANORAMA_STEP + x);
        return cells;
    }

    void PanoramaFillTable(uint64_t fresh, uint32_t table[kPanoramaFillWords])
    {
        constexpr int n = int(CLOUD_PANORAMA_STEP);
        static_assert(CLOUD_PANORAMA_STEP == 8u, "the table packs offsets of -8 to 8 and 64 cells");
        std::fill(table, table + kPanoramaFillWords, 0u);
        if (fresh == 0)
            return;
        struct Near
        {
            int distance, dx, dy;
        };
        for (int cy = 0; cy < n; ++cy)
            for (int cx = 0; cx < n; ++cx)
            {
                const int at = cy * n + cx;
                if ((fresh >> at) & 1u)
                    continue;
                // Every fresh cell in this block and the eight round it; the four nearest (ties: the
                // first found, so the table is the same every time).
                Near nearest[4] = { { 1 << 30, 0, 0 }, { 1 << 30, 0, 0 }, { 1 << 30, 0, 0 }, { 1 << 30, 0, 0 } };
                for (int f = 0; f < n * n; ++f)
                {
                    if (!((fresh >> f) & 1u))
                        continue;
                    for (int oy = -n; oy <= n; oy += n)
                        for (int ox = -n; ox <= n; ox += n)
                        {
                            const int dx = f % n + ox - cx, dy = f / n + oy - cy;
                            if (dx < -n || dx > n || dy < -n || dy > n)
                                continue;
                            Near candidate = { dx * dx + dy * dy, dx, dy };
                            for (Near& slot : nearest)
                                if (candidate.distance < slot.distance)
                                    std::swap(candidate, slot);
                        }
                }
                for (int i = 0; i < 4; ++i)
                {
                    const uint32_t packed = uint32_t(nearest[i].dx + n) | (uint32_t(nearest[i].dy + n) << 8);
                    table[at * 2 + i / 2] |= packed << (16 * (i % 2));
                }
            }
    }

    bool PanoramaSunMovedFar(const donut::math::float3& now, const donut::math::float3& then)
    {
        return dot(now, then) < std::cos(kPanoramaQuickSunDegrees * 3.14159265f / 180.f);
    }

    bool PanoramaSunChanged(const donut::math::float3& nowDirection, const donut::math::float3& nowLight,
        const donut::math::float3& thenDirection, const donut::math::float3& thenLight, float degrees, float lightShare)
    {
        const bool nowOn = nowLight.x > 0.f || nowLight.y > 0.f || nowLight.z > 0.f;
        const bool thenOn = thenLight.x > 0.f || thenLight.y > 0.f || thenLight.z > 0.f;
        if (nowOn != thenOn)
            return true;
        if (!nowOn)
            return false;   // (no sun either way)
        if (dot(nowDirection, thenDirection) < std::cos(degrees * 3.14159265f / 180.f))
            return true;
        const float scale = std::max(std::max(thenLight.x, thenLight.y), std::max(thenLight.z, 1e-12f));
        const donut::math::float3 change = donut::math::abs(nowLight - thenLight);
        return std::max(std::max(change.x, change.y), change.z) > lightShare * scale;
    }
}
