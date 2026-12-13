// RayEngine - the order of the light tree's leaves. See LightSlots.h.
// Copyright (c) 2026 RayEngine contributors.

#include "render/LightSlots.h"

#include <algorithm>
#include <cmath>
#include <numeric>

using namespace donut::math;

namespace ray
{
    namespace
    {
        // The low 10 bits of `v`, two zero bits put between each.
        uint32_t SpreadBits(uint32_t v)
        {
            v &= 0x3FFu;
            v = (v | (v << 16)) & 0x030000FFu;
            v = (v | (v << 8)) & 0x0300F00Fu;
            v = (v | (v << 4)) & 0x030C30C3u;
            v = (v | (v << 2)) & 0x09249249u;
            return v;
        }
    }

    uint32_t MortonCode(float3 unit)
    {
        const auto cell = [](float v) { return uint32_t(std::clamp(v, 0.f, 1.f) * 1023.f + 0.5f); };
        return SpreadBits(cell(unit.x)) | (SpreadBits(cell(unit.y)) << 1) | (SpreadBits(cell(unit.z)) << 2);
    }

    std::vector<uint32_t> BuildLightSlots(const std::vector<LightGroup>& groups, uint32_t lightCount)
    {
        std::vector<uint32_t> slots(size_t(std::max(lightCount, 1u)) * 2, 0u);
        if (lightCount == 0)
            return slots;

        // The groups' own box, to place each within it.
        float3 low(0.f), high(0.f);
        bool any = false;
        for (const LightGroup& group : groups)
        {
            if (group.count == 0 || !std::isfinite(group.position.x + group.position.y + group.position.z))
                continue;
            low = any ? float3(std::min(low.x, group.position.x), std::min(low.y, group.position.y), std::min(low.z, group.position.z)) : group.position;
            high = any ? float3(std::max(high.x, group.position.x), std::max(high.y, group.position.y), std::max(high.z, group.position.z)) : group.position;
            any = true;
        }
        // One scale for all three axes (the longest side), so that the curve follows real distances:
        // each axis stretched to fill its own range would make a corridor's few centimetres of
        // sideways scatter count as much as its hundred metres of length.
        const float size = std::max({ high.x - low.x, high.y - low.y, high.z - low.z, 1e-6f });

        std::vector<uint32_t> codes(groups.size(), 0u);
        for (size_t g = 0; g < groups.size(); ++g)
        {
            const float3 p = groups[g].position;
            if (std::isfinite(p.x + p.y + p.z))
                codes[g] = MortonCode(float3((p.x - low.x) / size, (p.y - low.y) / size, (p.z - low.z) / size));
        }
        std::vector<uint32_t> order(groups.size());
        std::iota(order.begin(), order.end(), 0u);
        std::stable_sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return codes[a] < codes[b]; });

        // Each light once: a light two groups name keeps its first place.
        const uint32_t unplaced = 0xFFFFFFFFu;
        std::vector<uint32_t> slotOf(lightCount, unplaced);
        uint32_t next = 0;
        for (uint32_t g : order)
            for (uint32_t k = 0; k < groups[g].count; ++k)
            {
                const uint64_t light = uint64_t(groups[g].firstLight) + k;
                if (light < lightCount && slotOf[light] == unplaced)
                    slotOf[light] = next++;
            }
        for (uint32_t light = 0; light < lightCount; ++light)
            if (slotOf[light] == unplaced)
                slotOf[light] = next++;

        for (uint32_t light = 0; light < lightCount; ++light)
        {
            slots[slotOf[light]] = light;
            slots[size_t(lightCount) + light] = slotOf[light];
        }
        return slots;
    }
}
