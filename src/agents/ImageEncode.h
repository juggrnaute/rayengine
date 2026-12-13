// RayEngine - a picture as JPEG, for the MCP server's capture_scene_view (agents plan A2): scaled
// down to a width (an agent reads a smaller picture faster and cheaper) and encoded. No GPU, tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace ray
{
    // `rgba`: width x height pixels, 4 bytes each, `rowPitch` bytes a row. Scaled down (averaging)
    // to at most `maxWidth` wide, keeping its shape; never up. False if there's nothing to encode.
    bool EncodeJpeg(const uint8_t* rgba, int width, int height, size_t rowPitch, int maxWidth, int quality,
        std::vector<unsigned char>& jpeg, int& outWidth, int& outHeight);
}
