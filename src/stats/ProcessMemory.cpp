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
#else
#include <cstdio>
#include <malloc.h>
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
#else
        return 0;
#endif
    }
}
