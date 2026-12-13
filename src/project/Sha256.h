// RayEngine - SHA-256 of a file or of bytes, to check a download is the file expected (PluginInstall).
// Written from the standard itself (FIPS 180-4, "Secure Hash Standard", section 6.2). Tested against its examples.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

namespace ray
{
    // 64 lowercase hexadecimal digits.
    [[nodiscard]] std::string Sha256Hex(const uint8_t* data, size_t size);
    // Of a file's bytes, read in pieces. Empty: the file couldn't be read.
    [[nodiscard]] std::string Sha256HexOfFile(const std::filesystem::path& file);
}
