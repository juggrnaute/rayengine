// RayEngine - the scene's Volumes as the renderer takes them (SceneVolumes.h).
// Copyright (c) 2026 RayEngine contributors.

#include "render/SceneVolumes.h"

#include "render/Zeroed.h"
#include "scene/Components.h"

#include <algorithm>
#include <cmath>

using namespace donut::math;

namespace ray
{
    uint3 VolumeCells(const float3& metres, uint32_t detail)
    {
        const float longest = std::max({ metres.x, metres.y, metres.z, 1e-6f });
        const auto along = [&](float length) {
            const uint32_t cells = uint32_t(std::ceil(length / longest * float(detail) - 1e-3f));
            return std::clamp((cells + VOLUME_GROUP - 1u) / VOLUME_GROUP * VOLUME_GROUP, uint32_t(VOLUME_GROUP), std::max(detail, uint32_t(VOLUME_GROUP)));
        };
        return uint3(along(metres.x), along(metres.y), along(metres.z));
    }

    std::vector<VolumeSeen> SceneVolumes(SceneWorld& world, const float3& eye, const float3& forward, float halfAngle, size_t most, size_t* outOf)
    {
        struct Found
        {
            VolumeSeen volume;
            bool inView = false;
        };
        std::vector<Found> found;
        world.World().each([&](flecs::entity entity, const Volume& settings) {
            if (!settings.present || !settings.enabled || !world.InCurrentStage(entity) || !SceneWorld::ActiveInHierarchy(entity))
                return;
            const WorldTransform* transform = entity.try_get<WorldTransform>();
            if (!transform)
                return;
            Found one;
            VolumeSeen& volume = one.volume;
            volume.entity = entity.id();
            volume.boxToWorld = translation(float3(-0.5f)) * transform->value;
            const float3x3& sides = volume.boxToWorld.m_linear;
            const float3 metres(length(sides.row0), length(sides.row1), length(sides.row2));
            // (Flat, or sheared flat: nothing in it, and no way back from the world to the box.)
            if (!(metres.x > 1e-3f && metres.y > 1e-3f && metres.z > 1e-3f)
                || !(std::abs(determinant(sides)) > 1e-6f * metres.x * metres.y * metres.z))
                return;
            const affine3 toBox = inverse(volume.boxToWorld);
            const float3 nearest = volume.boxToWorld.transformPoint(clamp(toBox.transformPoint(eye), float3(0.f), float3(1.f)));
            volume.distance = length(nearest - eye);
            const float reach = std::max(settings.maxDistance, 0.01f);
            if (volume.distance >= reach)
                return;
            volume.strength = std::clamp((reach - volume.distance) / (0.15f * reach), 0.f, 1.f);
            volume.cells = VolumeCells(metres, settings.detail);
            volume.footprint = std::max({ metres.x / float(volume.cells.x), metres.y / float(volume.cells.y), metres.z / float(volume.cells.z) });
            volume.color = clamp(settings.color, float3(0.f), float3(1.f));
            volume.density = std::max(settings.density, 0.f);
            const float edge = std::max(settings.edgeFade, 0.f);
            volume.edge = float3(std::min(edge / metres.x, 0.5f), std::min(edge / metres.y, 0.5f), std::min(edge / metres.z, 0.5f));
            volume.lights = settings.lightsScene;
            volume.shader = settings.shader;
            volume.settings = settings.settings;
            // In view: a ball round it against a cone round the view.
            const float3 toMiddle = volume.boxToWorld.transformPoint(float3(0.5f)) - eye;
            const float middle = length(toMiddle), radius = 0.5f * (metres.x + metres.y + metres.z);
            const float off = middle > 1e-4f ? std::acos(std::clamp(dot(toMiddle, forward) / middle, -1.f, 1.f)) : 0.f;
            one.inView = middle <= radius || off <= halfAngle + std::asin(std::min(radius / middle, 1.f));
            found.push_back(std::move(one));
        });
        if (outOf)
            *outOf = found.size();
        const auto byEntity = [](const Found& a, const Found& b) { return a.volume.entity < b.volume.entity; };
        if (found.size() > most)
        {
            std::sort(found.begin(), found.end(), [&](const Found& a, const Found& b) {
                if (a.inView != b.inView)
                    return a.inView;
                return a.volume.distance != b.volume.distance ? a.volume.distance < b.volume.distance : byEntity(a, b);
            });
            found.resize(most);
        }
        std::sort(found.begin(), found.end(), byEntity);
        std::vector<VolumeSeen> volumes;
        for (Found& one : found)
            volumes.push_back(std::move(one.volume));
        return volumes;
    }

    std::vector<uint3> VolumeAtlasPlaces(const std::vector<VolumeSeen>& volumes, uint3& size)
    {
        size = uint3(0u);
        std::vector<uint3> places;
        for (const VolumeSeen& volume : volumes)
        {
            places.push_back(uint3(0u, 0u, size.z));
            size = uint3(std::max(size.x, volume.cells.x), std::max(size.y, volume.cells.y), size.z + volume.cells.z);
        }
        return places;
    }

    namespace
    {
        // (Donut multiplies a row vector: each of the result's numbers is a column's.)
        void Rows(const affine3& m, float4& x, float4& y, float4& z)
        {
            x = float4(m.m_linear[0][0], m.m_linear[1][0], m.m_linear[2][0], m.m_translation.x);
            y = float4(m.m_linear[0][1], m.m_linear[1][1], m.m_linear[2][1], m.m_translation.y);
            z = float4(m.m_linear[0][2], m.m_linear[1][2], m.m_linear[2][2], m.m_translation.z);
        }
    }

    shader::VolumeBox VolumeBoxFrom(const VolumeSeen& volume, const uint3& place, const uint3& atlas)
    {
        shader::VolumeBox box = Zeroed<shader::VolumeBox>();
        Rows(inverse(volume.boxToWorld), box.toLocalX, box.toLocalY, box.toLocalZ);
        const float3 whole = max(float3(atlas), float3(1.f));
        box.atlasAt = float3(place) / whole;
        box.atlasSize = float3(volume.cells) / whole;
        box.halfCell = float3(0.5f) / whole;
        box.cells = float3(volume.cells);
        box.strength = volume.strength;
        return box;
    }

    shader::VolumeFillConstants VolumeFillFrom(const VolumeSeen& volume, const uint3& place, uint32_t slot, uint32_t block)
    {
        shader::VolumeFillConstants fill = Zeroed<shader::VolumeFillConstants>();
        Rows(volume.boxToWorld, fill.toWorldX, fill.toWorldY, fill.toWorldZ);
        fill.cells = volume.cells;
        fill.block = block;
        fill.atlasAt = place;
        fill.slot = slot;
        fill.color = volume.color;
        fill.density = volume.density;
        fill.edge = volume.edge;
        fill.footprint = volume.footprint;
        return fill;
    }

    uint3 VolumeLightChunks(const uint3& cells)
    {
        const uint32_t longest = std::max({ cells.x, cells.y, cells.z, 1u });
        const auto along = [&](uint32_t side) { return std::clamp((side * VOLUME_LIGHT_CHUNKS + longest / 2) / longest, 1u, VOLUME_LIGHT_CHUNKS); };
        return uint3(along(cells.x), along(cells.y), along(cells.z));
    }

    shader::VolumeLightConstants VolumeLightsFrom(const VolumeSeen& volume, const uint3& place, uint32_t first)
    {
        shader::VolumeLightConstants lights = Zeroed<shader::VolumeLightConstants>();
        Rows(volume.boxToWorld, lights.toWorldX, lights.toWorldY, lights.toWorldZ);
        lights.cells = volume.cells;
        lights.firstLight = first;
        lights.atlasAt = place;
        lights.cellVolume = std::abs(determinant(volume.boxToWorld.m_linear)) / (float(volume.cells.x) * float(volume.cells.y) * float(volume.cells.z))
            * volume.strength;
        lights.chunks = VolumeLightChunks(volume.cells);
        return lights;
    }

    float VolumesReach(const std::vector<VolumeSeen>& volumes, const float3& eye)
    {
        float reach = 0.f;
        for (const VolumeSeen& volume : volumes)
            for (int i = 0; i < 8; ++i)
                reach = std::max(reach, length(volume.boxToWorld.transformPoint(float3(float(i & 1), float((i >> 1) & 1), float(i >> 2))) - eye));
        return reach;
    }
}
