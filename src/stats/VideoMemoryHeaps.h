// RayEngine - the graphics card's memory from what Vulkan lists (GpuMemory): apart, so it can be tested without a GPU.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>
#include <vector>

namespace ray
{
    // One of the heaps a driver lists: on the graphics card or in the computer's memory, how much of it this program
    // uses, and how much the system lets it use.
    struct VideoMemoryHeap
    {
        bool onCard = false;
        uint64_t used = 0;
        uint64_t budget = 0;
    };

    // The heaps on the card added up: a card's memory can be listed in two parts (one of them what the CPU can write
    // straight into). False if the driver gives no figures.
    inline bool SumVideoMemory(const std::vector<VideoMemoryHeap>& heaps, uint64_t& used, uint64_t& budget)
    {
        used = budget = 0;
        for (const VideoMemoryHeap& heap : heaps)
            if (heap.onCard)
            {
                used += heap.used;
                budget += heap.budget;
            }
        return budget > 0;
    }
}
