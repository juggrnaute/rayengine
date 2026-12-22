// Force-included into Donut's libraries on a Mac (CMakeLists.txt), so external/donut stays unchanged. What it fills in:
// - core/vfs/VFS.cpp calls Linux's glob64; a Mac's glob is already the 64-bit one.
// - app/UserInterfaceUtils.cpp uses std::stringstream without including it.
// - engine/Scene.cpp passes a size_t where its AppendBufferRange takes a uint64_t&: different types on a Mac
//   (unsigned long and unsigned long long). The same function, for size_t.
#pragma once
#ifdef __cplusplus
#include <cstddef>
#include <glob.h>
#include <sstream>

#define glob64_t glob_t
#define glob64 glob
#define globfree64 globfree

template <class Range>
inline void AppendBufferRange(Range& range, size_t size, size_t& currentBufferSize)
{
    range.byteOffset = currentBufferSize;
    range.byteSize = (size + 15) / 16 * 16;
    currentBufferSize += range.byteSize;
}
#endif
