// RayEngine - DDS pictures read as plain colour (the format many game assets and research scenes ship
// their textures in: Amazon Lumberyard Bistro, say), so a DDS texture goes through the same pipeline as
// a PNG: decoded here, then compressed again to BC7 with its mips (assets/TextureCompress). The biggest
// picture only (its own mips are made again); a cube map's or an array's first face. No GPU, tested.
// Formats: BC1 (DXT1), BC2 (DXT3), BC3 (DXT5), BC4, BC5 (its blue made from red and green, as a normal
// map's z), BC7, and plain 8-bit RGBA, BGRA, BGRX and 24-bit RGB. Not read: BC6H (HDR) and the signed
// formats.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ray
{
    struct DdsPicture
    {
        int width = 0;
        int height = 0;
        int channels = 4;            // 1 (BC4), 3 (no alpha: BC1, BC5, BGRX, RGB) or 4
        std::vector<uint8_t> rgba;   // 8 bits a channel, rows from the top (filled by DecodeDds)
    };

    // Whether the bytes start as a DDS file does.
    [[nodiscard]] bool IsDds(const std::vector<uint8_t>& file);
    // The size and channels from its header, without decoding. False, with `error`, if it isn't a DDS
    // this reads.
    bool ReadDdsHeader(const std::vector<uint8_t>& file, DdsPicture& out, std::string& error);
    // The biggest picture, decoded. False, with `error`, if it isn't one this reads.
    bool DecodeDds(const std::vector<uint8_t>& file, DdsPicture& out, std::string& error);
}
