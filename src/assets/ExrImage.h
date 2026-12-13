// RayEngine - reading an EXR picture's first channel (heightmaps and weight maps, 2026-11-16; the author:
// "load exr files support"), through tinyexr (Donut's copy, external/donut/thirdparty/tinyexr, whose
// implementation Donut's texture cache compiles: textures from EXR files load there).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ray
{
    // An EXR file's bytes: its first channel (red, or its only one: grey), as stored (32-bit float;
    // half floats widened), row by row from the top. False, with the reason, if it can't be read
    // (not an EXR, or a compression tinyexr doesn't read: DWAA, DWAB, B44; uncompressed, ZIP, ZIPS,
    // PIZ, RLE and PXR24 are read).
    bool DecodeExrFirstChannel(const std::vector<uint8_t>& bytes, int& width, int& height, std::vector<float>& values, std::string& error);
}
