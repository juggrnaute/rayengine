// RayEngine - DDS pictures read as plain colour (DdsDecode.h). The block decoders are bc7enc_rdo's
// (rgbcx for BC1 to BC5, bc7decomp for BC7), already in the engine for compressing; BC2's alpha and the
// file layout from Microsoft's DDS documentation ("DDS file layout", "Texture Block Compression in
// Direct3D 11").
// Copyright (c) 2026 RayEngine contributors.

#include "assets/DdsDecode.h"

#include <bc7decomp.h>
#include <rgbcx.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>

namespace ray
{
    namespace
    {
        enum class Kind { None, Bc1, Bc2, Bc3, Bc4, Bc5, Bc7, Rgba8, Bgra8, Bgrx8, Rgb8, Masked };

        struct Layout
        {
            Kind kind = Kind::None;
            uint32_t width = 0, height = 0;
            size_t dataOffset = 128;
            uint32_t bitCount = 0;
            uint32_t masks[4] = { 0, 0, 0, 0 };   // red, green, blue, alpha (Kind::Masked)
        };

        uint32_t Get32(const std::vector<uint8_t>& f, size_t at)
        {
            return uint32_t(f[at]) | uint32_t(f[at + 1]) << 8 | uint32_t(f[at + 2]) << 16 | uint32_t(f[at + 3]) << 24;
        }

        bool FourCc(const std::vector<uint8_t>& f, const char* code) { return std::memcmp(&f[84], code, 4) == 0; }

        bool ReadLayout(const std::vector<uint8_t>& f, Layout& layout, std::string& error)
        {
            if (!IsDds(f) || f.size() < 128)
            {
                error = "not a DDS file";
                return false;
            }
            layout.height = Get32(f, 12);
            layout.width = Get32(f, 16);
            if (layout.width == 0 || layout.height == 0 || layout.width > 32768 || layout.height > 32768)
            {
                error = "a DDS file with no size";
                return false;
            }
            const uint32_t pixelFlags = Get32(f, 80);
            if (FourCc(f, "DX10"))
            {
                if (f.size() < 148)
                {
                    error = "a DDS file cut short";
                    return false;
                }
                layout.dataOffset = 148;
                // DXGI_FORMAT numbers (dxgiformat.h).
                switch (Get32(f, 128))
                {
                case 70: case 71: case 72: layout.kind = Kind::Bc1; break;
                case 73: case 74: case 75: layout.kind = Kind::Bc2; break;
                case 76: case 77: case 78: layout.kind = Kind::Bc3; break;
                case 79: case 80: layout.kind = Kind::Bc4; break;
                case 82: case 83: layout.kind = Kind::Bc5; break;
                case 97: case 98: case 99: layout.kind = Kind::Bc7; break;
                case 27: case 28: case 29: layout.kind = Kind::Rgba8; break;
                case 87: case 90: case 91: layout.kind = Kind::Bgra8; break;
                case 88: case 92: case 93: layout.kind = Kind::Bgrx8; break;
                default:
                    error = "a DDS file in a format not read here (DXGI format " + std::to_string(Get32(f, 128))
                        + "; HDR and signed formats aren't)";
                    return false;
                }
                return true;
            }
            if (pixelFlags & 0x4)   // a four-character code
            {
                if (FourCc(f, "DXT1")) layout.kind = Kind::Bc1;
                else if (FourCc(f, "DXT2") || FourCc(f, "DXT3")) layout.kind = Kind::Bc2;
                else if (FourCc(f, "DXT4") || FourCc(f, "DXT5")) layout.kind = Kind::Bc3;
                else if (FourCc(f, "ATI1") || FourCc(f, "BC4U")) layout.kind = Kind::Bc4;
                else if (FourCc(f, "ATI2") || FourCc(f, "BC5U")) layout.kind = Kind::Bc5;
                else
                {
                    error = "a DDS file in a format not read here (\"" + std::string(reinterpret_cast<const char*>(&f[84]), 4) + "\")";
                    return false;
                }
                return true;
            }
            // Plain pixels, described by their channels' bit masks.
            layout.bitCount = Get32(f, 88);
            for (int i = 0; i < 4; ++i)
                layout.masks[i] = Get32(f, 92 + 4 * size_t(i));
            if (!(pixelFlags & 0x1))
                layout.masks[3] = 0;   // (no alpha flag: its mask means nothing)
            if ((layout.bitCount == 32 || layout.bitCount == 24) && (layout.masks[0] || layout.masks[1] || layout.masks[2]))
            {
                layout.kind = Kind::Masked;
                return true;
            }
            error = "a DDS file in a format not read here (" + std::to_string(layout.bitCount) + "-bit plain pixels)";
            return false;
        }

        size_t BlockBytes(Kind kind) { return kind == Kind::Bc1 || kind == Kind::Bc4 ? 8 : 16; }
        bool Blocks(Kind kind) { return kind >= Kind::Bc1 && kind <= Kind::Bc7; }

        int ChannelsOf(Kind kind, const Layout& layout)
        {
            switch (kind)
            {
            case Kind::Bc4: return 1;
            case Kind::Bc1: case Kind::Bc5: case Kind::Bgrx8: return 3;
            case Kind::Masked: return layout.masks[3] ? 4 : 3;
            default: return 4;
            }
        }

        // One channel's value from a pixel's bits through its mask, scaled to 8 bits.
        uint8_t FromMask(uint32_t bits, uint32_t mask)
        {
            if (mask == 0)
                return 255;
            uint32_t shift = 0;
            while (!((mask >> shift) & 1u))
                ++shift;
            const uint32_t top = mask >> shift;
            return uint8_t(((bits & mask) >> shift) * 255u / top);
        }
    }

    bool IsDds(const std::vector<uint8_t>& file)
    {
        return file.size() >= 4 && std::memcmp(file.data(), "DDS ", 4) == 0;
    }

    bool ReadDdsHeader(const std::vector<uint8_t>& file, DdsPicture& out, std::string& error)
    {
        Layout layout;
        if (!ReadLayout(file, layout, error))
            return false;
        out.width = int(layout.width);
        out.height = int(layout.height);
        out.channels = ChannelsOf(layout.kind, layout);
        return true;
    }

    bool DecodeDds(const std::vector<uint8_t>& file, DdsPicture& out, std::string& error)
    {
        Layout layout;
        if (!ReadLayout(file, layout, error))
            return false;
        const uint32_t w = layout.width, h = layout.height;
        out.width = int(w);
        out.height = int(h);
        out.channels = ChannelsOf(layout.kind, layout);
        out.rgba.assign(size_t(w) * h * 4, 255);
        const uint8_t* data = file.data() + layout.dataOffset;
        const size_t available = file.size() - layout.dataOffset;

        if (Blocks(layout.kind))
        {
            static std::once_flag tables;
            std::call_once(tables, [] { rgbcx::init(); });
            const uint32_t bw = (w + 3) / 4, bh = (h + 3) / 4;
            const size_t bytes = BlockBytes(layout.kind);
            if (available < size_t(bw) * bh * bytes)
            {
                error = "a DDS file cut short";
                return false;
            }
            uint8_t pixels[16 * 4];
            for (uint32_t by = 0; by < bh; ++by)
                for (uint32_t bx = 0; bx < bw; ++bx)
                {
                    const uint8_t* block = data + (size_t(by) * bw + bx) * bytes;
                    std::fill(std::begin(pixels), std::end(pixels), uint8_t(255));
                    switch (layout.kind)
                    {
                    case Kind::Bc1:
                        rgbcx::unpack_bc1(block, pixels, true);
                        break;
                    case Kind::Bc2:
                    {
                        // Explicit alpha: 4 bits a pixel, then a colour block (always four colours).
                        rgbcx::unpack_bc1(block + 8, pixels, true);
                        for (int i = 0; i < 16; ++i)
                        {
                            const uint8_t nibble = (block[i / 2] >> ((i & 1) * 4)) & 0xF;
                            pixels[i * 4 + 3] = uint8_t(nibble * 17);
                        }
                        break;
                    }
                    case Kind::Bc3:
                        rgbcx::unpack_bc3(block, pixels);
                        break;
                    case Kind::Bc4:
                        rgbcx::unpack_bc4(block, pixels, 4);
                        for (int i = 0; i < 16; ++i)
                            pixels[i * 4 + 1] = pixels[i * 4 + 2] = pixels[i * 4];
                        break;
                    case Kind::Bc5:
                    {
                        rgbcx::unpack_bc5(block, pixels, 0, 1, 4);
                        // A normal map's x and y: its z made again (unit length, facing out), as blue.
                        for (int i = 0; i < 16; ++i)
                        {
                            const float x = pixels[i * 4] / 127.5f - 1.f, y = pixels[i * 4 + 1] / 127.5f - 1.f;
                            const float z = std::sqrt(std::max(0.f, 1.f - x * x - y * y));
                            pixels[i * 4 + 2] = uint8_t(std::lround((z * 0.5f + 0.5f) * 255.f));
                        }
                        break;
                    }
                    case Kind::Bc7:
                        bc7decomp::unpack_bc7(block, reinterpret_cast<bc7decomp::color_rgba*>(pixels));
                        break;
                    default:
                        break;
                    }
                    for (uint32_t y = 0; y < 4; ++y)
                        for (uint32_t x = 0; x < 4; ++x)
                        {
                            const uint32_t px = bx * 4 + x, py = by * 4 + y;
                            if (px < w && py < h)
                                std::memcpy(&out.rgba[(size_t(py) * w + px) * 4], &pixels[(y * 4 + x) * 4], 4);
                        }
                }
            if (out.channels == 3)
                for (size_t p = 0; p < size_t(w) * h; ++p)
                    out.rgba[p * 4 + 3] = 255;   // (BC1's cut-out alpha aside: an opaque texture)
            return true;
        }

        const uint32_t bytesPerPixel = layout.kind == Kind::Masked ? layout.bitCount / 8 : 4;
        if (available < size_t(w) * h * bytesPerPixel)
        {
            error = "a DDS file cut short";
            return false;
        }
        for (size_t p = 0; p < size_t(w) * h; ++p)
        {
            const uint8_t* s = data + p * bytesPerPixel;
            uint8_t* d = &out.rgba[p * 4];
            switch (layout.kind)
            {
            case Kind::Rgba8: std::memcpy(d, s, 4); break;
            case Kind::Bgra8: d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = s[3]; break;
            case Kind::Bgrx8: d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = 255; break;
            default:
            {
                uint32_t bits = 0;
                for (uint32_t b = 0; b < bytesPerPixel; ++b)
                    bits |= uint32_t(s[b]) << (8 * b);
                for (int c = 0; c < 4; ++c)
                    d[c] = FromMask(bits, layout.masks[c]);
                break;
            }
            }
        }
        return true;
    }
}
