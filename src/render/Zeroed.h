// RayEngine - a value with every byte 0, for the structs shared with the shaders.
// `T value = {};` does not zero them: their float2/float3/float4 members (Donut's vectors) have a
// constructor that leaves them as they were, so `= {}` keeps whatever the stack held. A sun that was
// "off" arrived with a brightness of millions and turned the sky white on some editor starts and not
// others (2026-10-24). Use Zeroed<T>() instead.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstring>
#include <type_traits>

namespace ray
{
    template <typename T>
    T Zeroed()
    {
        static_assert(std::is_trivially_copyable_v<T>, "Zeroed: for plain structs only");
        T value;
        std::memset(static_cast<void*>(&value), 0, sizeof(T));
        return value;
    }
}
