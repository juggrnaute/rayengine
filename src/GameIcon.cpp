// RayEngine - a built game's icon.
// Copyright (c) 2026 RayEngine contributors.

#include "GameIcon.h"

#include "project/AssetMeta.h"

#include <algorithm>
#include <cmath>
#include <fstream>

// Donut's copies of stb_image and stb_image_write, private to this file (as TerrainContent's).
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_TGA
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include <stb_image.h>
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace ray
{
    namespace
    {
        void Put16(std::vector<uint8_t>& out, uint32_t value)
        {
            out.push_back(uint8_t(value));
            out.push_back(uint8_t(value >> 8));
        }

        void Put32(std::vector<uint8_t>& out, uint32_t value)
        {
            Put16(out, value & 0xffff);
            Put16(out, value >> 16);
        }

        // `rgba` fitted into a `size` x `size` square: each new pixel the average of the old ones it
        // covers (by how much of each it covers), colours weighted by alpha so transparent pixels'
        // colours don't bleed into the edges.
        std::vector<uint8_t> FitSquare(const uint8_t* rgba, int width, int height, int size)
        {
            std::vector<uint8_t> out(size_t(size) * size * 4, 0);
            const double scale = double(size) / double(std::max(width, height));
            const int fitW = std::max(1, int(std::lround(width * scale)));
            const int fitH = std::max(1, int(std::lround(height * scale)));
            const int left = (size - fitW) / 2, top = (size - fitH) / 2;
            const double stepX = double(width) / fitW, stepY = double(height) / fitH;
            for (int ty = 0; ty < fitH; ++ty)
            {
                const double y0 = ty * stepY, y1 = (ty + 1) * stepY;
                for (int tx = 0; tx < fitW; ++tx)
                {
                    const double x0 = tx * stepX, x1 = (tx + 1) * stepX;
                    double sum[4] = {}, area = 0.0;
                    for (int sy = int(y0); sy < std::min(height, int(std::ceil(y1))); ++sy)
                    {
                        const double wy = std::min(y1, sy + 1.0) - std::max(y0, double(sy));
                        if (wy <= 0.0)
                            continue;
                        for (int sx = int(x0); sx < std::min(width, int(std::ceil(x1))); ++sx)
                        {
                            const double wx = std::min(x1, sx + 1.0) - std::max(x0, double(sx));
                            if (wx <= 0.0)
                                continue;
                            const uint8_t* p = rgba + (size_t(sy) * width + sx) * 4;
                            const double w = wx * wy, a = p[3] / 255.0;
                            sum[0] += p[0] * a * w;
                            sum[1] += p[1] * a * w;
                            sum[2] += p[2] * a * w;
                            sum[3] += a * w;
                            area += w;
                        }
                    }
                    uint8_t* q = out.data() + (size_t(top + ty) * size + left + tx) * 4;
                    if (area <= 0.0 || sum[3] <= 0.0)
                        continue;
                    for (int c = 0; c < 3; ++c)
                        q[c] = uint8_t(std::clamp(sum[c] / sum[3] + 0.5, 0.0, 255.0));
                    q[3] = uint8_t(std::clamp(sum[3] / area * 255.0 + 0.5, 0.0, 255.0));
                }
            }
            return out;
        }

        std::vector<uint8_t> EncodePng(const std::vector<uint8_t>& rgba, int size)
        {
            std::vector<uint8_t> png;
            stbi_write_png_to_func([](void* context, void* data, int bytes) {
                auto* out = static_cast<std::vector<uint8_t>*>(context);
                out->insert(out->end(), static_cast<uint8_t*>(data), static_cast<uint8_t*>(data) + bytes);
            }, &png, size, size, 4, rgba.data(), size * 4);
            return png;
        }

        // An icon's bitmap: its header (twice the height: the colours, then the mask), BGRA rows from
        // the bottom up, then the transparency mask (a bit a pixel, 1 where it's clear).
        std::vector<uint8_t> EncodeBitmap(const std::vector<uint8_t>& rgba, int size)
        {
            const uint32_t maskRow = uint32_t((size + 31) / 32 * 4);
            std::vector<uint8_t> out;
            Put32(out, 40);
            Put32(out, uint32_t(size));
            Put32(out, uint32_t(size * 2));
            Put16(out, 1);
            Put16(out, 32);
            Put32(out, 0);   // (no compression)
            Put32(out, uint32_t(size * size * 4) + maskRow * uint32_t(size));
            for (int i = 0; i < 4; ++i)
                Put32(out, 0);
            for (int y = size - 1; y >= 0; --y)
                for (int x = 0; x < size; ++x)
                {
                    const uint8_t* p = rgba.data() + (size_t(y) * size + x) * 4;
                    out.insert(out.end(), { p[2], p[1], p[0], p[3] });
                }
            for (int y = size - 1; y >= 0; --y)
            {
                std::vector<uint8_t> row(maskRow, 0);
                for (int x = 0; x < size; ++x)
                    if (rgba[(size_t(y) * size + x) * 4 + 3] == 0)
                        row[size_t(x / 8)] |= uint8_t(0x80 >> (x % 8));
                out.insert(out.end(), row.begin(), row.end());
            }
            return out;
        }

        // The first 12 bytes of an icon's entry, the same in an .ico file and in a program's icon group.
        void PutEntryStart(std::vector<uint8_t>& out, const IconImage& image)
        {
            out.push_back(uint8_t(image.size >= 256 ? 0 : image.size));   // (0 means 256)
            out.push_back(uint8_t(image.size >= 256 ? 0 : image.size));
            out.push_back(0);   // (not a palette)
            out.push_back(0);
            Put16(out, 1);      // planes
            Put16(out, 32);     // bits a pixel
            Put32(out, uint32_t(image.bytes.size()));
        }
    }

    std::vector<IconImage> MakeIconImages(const uint8_t* rgba, int width, int height)
    {
        std::vector<IconImage> images;
        if (!rgba || width <= 0 || height <= 0)
            return images;
        for (const int size : kIconSizes)
        {
            const std::vector<uint8_t> square = FitSquare(rgba, width, height, size);
            images.push_back({ size, size >= 256 ? EncodePng(square, size) : EncodeBitmap(square, size) });
        }
        return images;
    }

    std::vector<uint8_t> MacIconBytes(const uint8_t* rgba, int width, int height)
    {
        if (!rgba || width <= 0 || height <= 0)
            return {};
        // Each size's name in the file (those that take PNGs), and the file's: its own size included, highest byte first.
        static constexpr struct { char name[5]; int size; } kSizes[] = { { "icp4", 16 }, { "icp5", 32 }, { "icp6", 64 }, { "ic07", 128 },
            { "ic08", 256 }, { "ic09", 512 }, { "ic10", 1024 } };
        const auto put = [](std::vector<uint8_t>& out, uint32_t value) {
            for (int shift = 24; shift >= 0; shift -= 8)
                out.push_back(uint8_t(value >> shift));
        };
        std::vector<uint8_t> images;
        for (const auto& [name, size] : kSizes)
        {
            if (size > 256 && size > std::max(width, height))
                break;
            const std::vector<uint8_t> png = EncodePng(FitSquare(rgba, width, height, size), size);
            images.insert(images.end(), name, name + 4);
            put(images, uint32_t(png.size() + 8));
            images.insert(images.end(), png.begin(), png.end());
        }
        std::vector<uint8_t> out = { 'i', 'c', 'n', 's' };
        put(out, uint32_t(images.size() + 8));
        out.insert(out.end(), images.begin(), images.end());
        return out;
    }

    // The picture's pixels handed to `make`; false, with `error` saying why, if it can't be read.
    template <typename Make>
    static bool WithPicture(const std::filesystem::path& picture, std::string& error, Make make)
    {
        std::ifstream file(picture, std::ios::binary);
        const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), {});
        if (bytes.empty())
        {
            error = "couldn't read " + ToUtf8(picture);
            return false;
        }
        int width = 0, height = 0, channels = 0;
        stbi_uc* pixels = stbi_load_from_memory(bytes.data(), int(bytes.size()), &width, &height, &channels, 4);
        if (!pixels)
        {
            error = ToUtf8(picture.filename()) + " isn't a picture an icon can be made from (PNG, JPG, TGA or BMP)";
            return false;
        }
        make(pixels, width, height);
        stbi_image_free(pixels);
        return true;
    }

    std::vector<IconImage> LoadIconImages(const std::filesystem::path& picture, std::string& error)
    {
        std::vector<IconImage> images;
        WithPicture(picture, error, [&](const uint8_t* rgba, int width, int height) { images = MakeIconImages(rgba, width, height); });
        return images;
    }

    std::vector<uint8_t> LoadMacIcon(const std::filesystem::path& picture, std::string& error)
    {
        std::vector<uint8_t> icon;
        WithPicture(picture, error, [&](const uint8_t* rgba, int width, int height) { icon = MacIconBytes(rgba, width, height); });
        return icon;
    }

    std::vector<uint8_t> IconFileBytes(const std::vector<IconImage>& images)
    {
        std::vector<uint8_t> out;
        Put16(out, 0);
        Put16(out, 1);   // (an icon, not a cursor)
        Put16(out, uint32_t(images.size()));
        uint32_t offset = 6 + 16 * uint32_t(images.size());
        for (const IconImage& image : images)
        {
            PutEntryStart(out, image);
            Put32(out, offset);
            offset += uint32_t(image.bytes.size());
        }
        for (const IconImage& image : images)
            out.insert(out.end(), image.bytes.begin(), image.bytes.end());
        return out;
    }

    bool SetProgramIcon(const std::filesystem::path& exe, const std::vector<IconImage>& images, std::string& error)
    {
        if (images.empty())
        {
            error = "no icon images";
            return false;
        }
#ifdef _WIN32
        // The program's icon is the group GLFW_ICON (src/RayEngine.rc): its language and the numbers
        // of its images, so the new ones replace them in place.
        // (The resource types as numbers, so this compiles the same with or without UNICODE.)
        const LPCWSTR iconType = MAKEINTRESOURCEW(3), groupType = MAKEINTRESOURCEW(14);
        WORD language = MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL);
        std::vector<WORD> oldIds;
        if (HMODULE module = LoadLibraryExW(exe.wstring().c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE))
        {
            EnumResourceLanguagesW(module, groupType, L"GLFW_ICON",
                [](HMODULE, LPCWSTR, LPCWSTR, WORD found, LONG_PTR context) -> BOOL {
                    *reinterpret_cast<WORD*>(context) = found;
                    return FALSE;   // (the first is enough)
                }, reinterpret_cast<LONG_PTR>(&language));
            if (HRSRC found = FindResourceExW(module, groupType, L"GLFW_ICON", language))
                if (HGLOBAL loaded = LoadResource(module, found))
                {
                    const auto* group = static_cast<const uint8_t*>(LockResource(loaded));
                    const DWORD size = SizeofResource(module, found);
                    if (group && size >= 6)
                    {
                        const int count = group[4] | (group[5] << 8);
                        for (int i = 0; i < count && 6u + 14u * (i + 1) <= size; ++i)
                        {
                            const uint8_t* entry = group + 6 + 14 * i;
                            oldIds.push_back(WORD(entry[12] | (entry[13] << 8)));
                        }
                    }
                }
            FreeLibrary(module);
        }

        HANDLE update = BeginUpdateResourceW(exe.wstring().c_str(), FALSE);
        if (!update)
        {
            error = "couldn't open " + ToUtf8(exe.filename()) + " to change its icon (error " + std::to_string(GetLastError()) + ")";
            return false;
        }
        std::vector<uint8_t> group;
        Put16(group, 0);
        Put16(group, 1);
        Put16(group, uint32_t(images.size()));
        bool ok = true;
        for (size_t i = 0; i < images.size(); ++i)
        {
            const WORD id = WORD(i + 1);
            PutEntryStart(group, images[i]);
            Put16(group, id);
            ok = ok && UpdateResourceW(update, iconType, MAKEINTRESOURCEW(id), language,
                const_cast<uint8_t*>(images[i].bytes.data()), DWORD(images[i].bytes.size()));
        }
        // The engine's images the new ones didn't replace.
        for (const WORD id : oldIds)
            if (id > images.size())
                ok = ok && UpdateResourceW(update, iconType, MAKEINTRESOURCEW(id), language, nullptr, 0);
        ok = ok && UpdateResourceW(update, groupType, L"GLFW_ICON", language, group.data(), DWORD(group.size()));
        if (!ok)
        {
            error = "couldn't change " + ToUtf8(exe.filename()) + "'s icon (error " + std::to_string(GetLastError()) + ")";
            EndUpdateResourceW(update, TRUE);   // (nothing written)
            return false;
        }
        if (!EndUpdateResourceW(update, FALSE))
        {
            error = "couldn't write " + ToUtf8(exe.filename()) + "'s icon (error " + std::to_string(GetLastError()) + ")";
            return false;
        }
        return true;
#else
        (void)exe;
        error = "a program's icon can only be set on Windows";
        return false;
#endif
    }
}
