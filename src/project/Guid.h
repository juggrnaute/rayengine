// RayEngine - asset GUIDs: 128-bit random IDs, written as 32 lowercase hex characters
// (the same shape as Unity's). References between assets use GUIDs, so renaming or moving a
// file never breaks what points at it.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace ray
{
    struct Guid
    {
        uint64_t high = 0;
        uint64_t low = 0;

        // A new random GUID (never the null one).
        static Guid Generate();

        // Parses exactly 32 hex characters (either case). Anything else gives nullopt.
        static std::optional<Guid> Parse(std::string_view text);

        [[nodiscard]] std::string ToString() const;
        [[nodiscard]] bool IsNull() const { return high == 0 && low == 0; }

        friend bool operator==(const Guid&, const Guid&) = default;
        friend auto operator<=>(const Guid&, const Guid&) = default;
    };
}

template <>
struct std::hash<ray::Guid>
{
    size_t operator()(const ray::Guid& guid) const noexcept
    {
        return size_t(guid.high ^ (guid.low * 0x9E3779B97F4A7C15ull));
    }
};
