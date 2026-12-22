// RayEngine - process memory.
// Copyright (c) 2026 RayEngine contributors.

#include "stats/ProcessMemory.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#include <malloc/malloc.h>
#else
#include <cstdio>
#if defined(__GLIBC__)
#include <malloc.h>
#endif
#include <unistd.h>
#endif

namespace ray
{
    uint64_t ProcessMemoryBytes()
    {
#ifdef _WIN32
        PROCESS_MEMORY_COUNTERS_EX counters = {};
        if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters)))
            return counters.PrivateUsage;
        return 0;
#elif defined(__APPLE__)
        // What Activity Monitor calls Memory. (On a Mac the graphics card's share is in it: they share one memory.)
        task_vm_info_data_t info = {};
        mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
        if (task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS)
            return info.phys_footprint;
        return 0;
#else
        // /proc/self/statm: total and resident sizes, in pages.
        unsigned long long total = 0, resident = 0;
        FILE* file = std::fopen("/proc/self/statm", "r");
        if (!file)
            return 0;
        const int read = std::fscanf(file, "%llu %llu", &total, &resident);
        std::fclose(file);
        return read == 2 ? resident * uint64_t(sysconf(_SC_PAGESIZE)) : 0;
#endif
    }

    uint64_t HeapBytesInUse()
    {
#if defined(__GLIBC__)
        const struct mallinfo2 info = mallinfo2();
        return info.uordblks + info.hblkhd;   // small blocks plus large ones (mmapped)
#elif defined(__APPLE__)
        malloc_statistics_t info = {};
        malloc_zone_statistics(nullptr, &info);   // (every zone)
        return info.size_in_use;
#else
        return 0;
#endif
    }
}
