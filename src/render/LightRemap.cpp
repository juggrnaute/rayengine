// RayEngine - light number translation between light lists.
// Copyright (c) 2026 RayEngine contributors.

#include "render/LightRemap.h"

#include <unordered_map>

namespace ray
{
    std::vector<uint32_t> BuildLightRemap(const std::vector<LightRange>& previous, uint32_t previousCount,
        const std::vector<LightRange>& current, uint32_t currentCount)
    {
        std::vector<uint32_t> table(size_t(currentCount) + previousCount, kNoLight);
        auto key = [](const LightRange& range) { return range.entity * 0x9E3779B97F4A7C15ull ^ range.geometry; };
        std::unordered_multimap<uint64_t, const LightRange*> old;
        old.reserve(previous.size());
        for (const LightRange& range : previous)
            old.emplace(key(range), &range);
        for (const LightRange& range : current)
        {
            const auto [begin, end] = old.equal_range(key(range));
            for (auto it = begin; it != end; ++it)
            {
                const LightRange& before = *it->second;
                if (before.entity != range.entity || before.geometry != range.geometry || before.count != range.count)
                    continue;
                for (uint32_t t = 0; t < range.count; ++t)
                {
                    table[range.first + t] = before.first + t;                     // new -> old
                    table[size_t(currentCount) + before.first + t] = range.first + t;   // old -> new
                }
                break;
            }
        }
        return table;
    }
}
