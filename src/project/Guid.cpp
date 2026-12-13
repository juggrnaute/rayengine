// RayEngine - asset GUIDs.
// Copyright (c) 2026 RayEngine contributors.

#include "project/Guid.h"

#include <mutex>
#include <random>

namespace ray
{
    Guid Guid::Generate()
    {
        // One generator seeded from the OS; GUIDs are made rarely, so a lock is fine.
        static std::mutex mutex;
        static std::mt19937_64 generator = [] {
            std::random_device device;
            std::seed_seq seed{ device(), device(), device(), device(), device(), device(), device(), device() };
            return std::mt19937_64(seed);
        }();

        std::lock_guard lock(mutex);
        Guid guid;
        do
        {
            guid.high = generator();
            guid.low = generator();
        } while (guid.IsNull());
        return guid;
    }

    static int HexValue(char c)
    {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    std::optional<Guid> Guid::Parse(std::string_view text)
    {
        if (text.size() != 32)
            return std::nullopt;
        Guid guid;
        for (size_t i = 0; i < 32; ++i)
        {
            const int value = HexValue(text[i]);
            if (value < 0)
                return std::nullopt;
            uint64_t& half = i < 16 ? guid.high : guid.low;
            half = (half << 4) | uint64_t(value);
        }
        return guid;
    }

    std::string Guid::ToString() const
    {
        static const char digits[] = "0123456789abcdef";
        std::string text(32, '0');
        for (int i = 0; i < 16; ++i)
        {
            text[15 - i] = digits[(high >> (4 * i)) & 0xF];
            text[31 - i] = digits[(low >> (4 * i)) & 0xF];
        }
        return text;
    }
}
