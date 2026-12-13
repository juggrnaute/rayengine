// RayEngine - the asset preview stage.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/PreviewStage.h"

#include <algorithm>

using namespace donut::math;

namespace ray
{
    // A flat quad at height y spanning [min, max] in x and z, facing up or down.
    static MeshData Quad(float2 min, float2 max, float y, bool facingUp, const SlotMaterial& material)
    {
        MeshData mesh;
        mesh.positions = { float3(min.x, y, min.y), float3(max.x, y, min.y), float3(max.x, y, max.y), float3(min.x, y, max.y) };
        const float3 normal(0.f, facingUp ? 1.f : -1.f, 0.f);
        mesh.normals.assign(4, normal);
        mesh.uvs = { float2(0.f, 0.f), float2(1.f, 0.f), float2(1.f, 1.f), float2(0.f, 1.f) };
        // Counter-clockwise seen from the side the normal points to.
        mesh.indices = facingUp ? std::vector<uint32_t>{ 0, 2, 1, 0, 3, 2 } : std::vector<uint32_t>{ 0, 1, 2, 0, 2, 3 };
        mesh.parts = { { 0, 6, 0 } };
        mesh.slots = { material };
        ComputeBounds(mesh);
        return mesh;
    }

    PreviewStage BuildPreviewStage(const std::vector<box3>& bounds, float gap)
    {
        PreviewStage stage;

        float totalWidth = 0.f;
        for (const box3& b : bounds)
            totalWidth += b.isempty() ? 0.f : b.diagonal().x;
        totalWidth += gap * float(bounds.size() > 1 ? bounds.size() - 1 : 0);

        float cursor = -totalWidth * 0.5f;
        for (const box3& b : bounds)
        {
            if (b.isempty())
            {
                stage.positions.push_back(float3(cursor, 0.f, 0.f));
                continue;
            }
            // Left edge at the cursor, standing on the floor, centred in depth.
            const float3 position(cursor - b.m_mins.x, -b.m_mins.y, -b.center().z);
            stage.positions.push_back(position);
            stage.contents = stage.contents | box3(b.m_mins + position, b.m_maxs + position);
            cursor += b.diagonal().x + gap;
        }

        BuildStageAround(stage.contents, stage);
        return stage;
    }

    void BuildStageAround(const box3& contents, PreviewStage& stage)
    {
        // Floor and light extend past the meshes; a fixed minimum keeps an empty stage sensible.
        const box3 area = contents.isempty() ? box3(float3(-1.f, 0.f, -1.f), float3(1.f, 1.f, 1.f)) : contents;
        const float height = std::max(area.diagonal().y, 1.f);
        const float margin = std::max(std::max(area.diagonal().x, area.diagonal().z) * 0.5f, 2.f);
        const float2 floorMin(area.m_mins.x - margin, area.m_mins.z - margin);
        const float2 floorMax(area.m_maxs.x + margin, area.m_maxs.z + margin);

        SlotMaterial grey{ "Preview Floor" };
        grey.baseColor = float3(0.5f);
        grey.roughness = 0.8f;
        stage.floor = Quad(floorMin, floorMax, std::min(area.m_mins.y, 0.f), true, grey);

        // A soft overhead light, as wide as the meshes plus some, about two heights above them.
        SlotMaterial panel{ "Preview Light" };
        panel.baseColor = float3(0.f);
        panel.emissive = float3(1.f, 0.96f, 0.9f) * 4.f;
        const float2 lightMin(area.m_mins.x - height * 0.5f, area.m_mins.z - height * 0.5f);
        const float2 lightMax(area.m_maxs.x + height * 0.5f, area.m_maxs.z + height * 0.5f);
        stage.light = Quad(lightMin, lightMax, area.m_maxs.y + height * 2.f, false, panel);
    }
}
