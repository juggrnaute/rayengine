// RayEngine - a picture as JPEG.
// Copyright (c) 2026 RayEngine contributors.

#include "agents/ImageEncode.h"

#include <algorithm>

// Donut's copy of stb_image_write, its functions private to this file (as TerrainContent's).
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include <stb_image_write.h>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace ray
{
    bool EncodeJpeg(const uint8_t* rgba, int width, int height, size_t rowPitch, int maxWidth, int quality,
        std::vector<unsigned char>& jpeg, int& outWidth, int& outHeight)
    {
        jpeg.clear();
        if (!rgba || width <= 0 || height <= 0)
            return false;
        // Each output pixel the average of the box of input pixels it covers (RGB; alpha dropped).
        outWidth = std::min(width, std::max(maxWidth, 1));
        outHeight = std::max(1, int(int64_t(height) * outWidth / width));
        std::vector<uint8_t> rgb(size_t(outWidth) * size_t(outHeight) * 3);
        for (int y = 0; y < outHeight; ++y)
        {
            const int y0 = int(int64_t(y) * height / outHeight), y1 = std::max(y0 + 1, int(int64_t(y + 1) * height / outHeight));
            for (int x = 0; x < outWidth; ++x)
            {
                const int x0 = int(int64_t(x) * width / outWidth), x1 = std::max(x0 + 1, int(int64_t(x + 1) * width / outWidth));
                uint32_t sum[3] = {};
                for (int sy = y0; sy < y1; ++sy)
                {
                    const uint8_t* row = rgba + size_t(sy) * rowPitch;
                    for (int sx = x0; sx < x1; ++sx)
                        for (int c = 0; c < 3; ++c)
                            sum[c] += row[size_t(sx) * 4 + size_t(c)];
                }
                const uint32_t n = uint32_t((y1 - y0) * (x1 - x0));
                for (int c = 0; c < 3; ++c)
                    rgb[(size_t(y) * size_t(outWidth) + size_t(x)) * 3 + size_t(c)] = uint8_t((sum[c] + n / 2) / n);
            }
        }
        stbi_write_jpg_to_func(
            [](void* context, void* data, int size) {
                auto* out = static_cast<std::vector<unsigned char>*>(context);
                out->insert(out->end(), static_cast<unsigned char*>(data), static_cast<unsigned char*>(data) + size);
            },
            &jpeg, outWidth, outHeight, 3, rgb.data(), std::clamp(quality, 1, 100));
        return !jpeg.empty();
    }
}
