// RayEngine - what AMD's FidelityFX SDK (v1.1.4) needs to build on Linux, read before each of its files. AMD's files
// themselves are unchanged: it wrote them for Microsoft's compiler, with hooks for this one (FFX_GCC) but a few gaps.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <algorithm>
#include <cassert>
#include <cfloat>
#include <cmath>
#include <codecvt>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <locale>
#include <mutex>
#include <string>

#include <vulkan/vulkan.h>

// Microsoft's own helpers. (The names these copy are plain letters; a longer one is cut.)
#define _countof(array) (sizeof(array) / sizeof((array)[0]))
#define __declspec(x)
#define sprintf_s snprintf
#define swprintf_s swprintf

inline int wcscpy_s(wchar_t* to, size_t size, const wchar_t* from)
{
    std::wcsncpy(to, from, size - 1);
    to[size - 1] = 0;
    return 0;
}
template <size_t Size>
int wcscpy_s(wchar_t (&to)[Size], const wchar_t* from) { return wcscpy_s(to, Size, from); }
inline int strcpy_s(char* to, size_t size, const char* from)
{
    std::strncpy(to, from, size - 1);
    to[size - 1] = 0;
    return 0;
}
inline int wcstombs_s(size_t* count, char* to, size_t size, const wchar_t* from, size_t)
{
    size_t i = 0;
    for (; from && from[i] && i + 1 < size; ++i)
        to[i] = from[i] < 128 ? char(from[i]) : '?';
    to[i] = 0;
    if (count)
        *count = i + 1;
    return 0;
}
constexpr unsigned long long operator""ui64(unsigned long long value) { return value; }

// A wchar_t is 4 bytes here, 2 on Windows: the upscaler's context, full of names, needs twice the room AMD gives it.
#include <FidelityFX/host/ffx_types.h>
#undef FFX_SDK_DEFAULT_CONTEXT_SIZE
#define FFX_SDK_DEFAULT_CONTEXT_SIZE (1024 * 256)
#include <FidelityFX/host/ffx_util.h>

// ffx_vk.cpp declares one of its tables alignas(32) (EffectContext), then puts it wherever the table before it ended.
// This compiler relies on the declaration, and the first frame crashed; its natural alignment is kept by that layout.
// (After every header that uses the word.)
#define alignas(x)
