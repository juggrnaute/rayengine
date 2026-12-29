// RayEngine - writing a film's pictures (VideoWriter.h): the parts every system shares.
// Copyright (c) 2026 RayEngine contributors.

#include "video/VideoWriter.h"

#include "Screenshots.h"
#include "project/AssetMeta.h"   // ToUtf8

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#endif

namespace ray
{
    namespace
    {
        class PictureWriter final : public VideoWriter
        {
        public:
            PictureWriter(std::filesystem::path folder, const VideoFormat& format) : m_folder(std::move(folder)), m_format(format) {}

            bool Add(const uint8_t* rgba, size_t pitch, std::string& error) override
            {
                char name[24];
                std::snprintf(name, sizeof name, "%05u.png", m_next);
                if (!WriteScreenshot(m_folder / name, rgba, int(m_format.width), int(m_format.height), pitch, error))
                    return false;
                ++m_next;
                return true;
            }
            bool Finish(std::string&) override { return true; }

        private:
            std::filesystem::path m_folder;
            VideoFormat m_format;
            uint32_t m_next = 0;
        };
    }

    std::unique_ptr<VideoWriter> MakePictureWriter(const std::filesystem::path& folder, const VideoFormat& format, std::string& error)
    {
        std::error_code ec;
        std::filesystem::create_directories(folder, ec);
        if (ec)
        {
            error = "couldn't make the folder " + ToUtf8(folder) + " (" + ec.message() + ")";
            return nullptr;
        }
        return std::make_unique<PictureWriter>(folder, format);
    }

#if !defined(_WIN32) && !defined(__APPLE__)
    bool CanWriteMovies() { return false; }
    std::unique_ptr<VideoWriter> MakeMovieWriter(const std::filesystem::path&, const VideoFormat&, std::string& error)
    {
        error = "this system has no video encoder the engine can use: record Pictures instead";
        return nullptr;
    }
#endif

    std::filesystem::path VideoFolder()
    {
#ifdef _WIN32
        PWSTR videos = nullptr;
        std::filesystem::path folder;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Videos, 0, nullptr, &videos)) && videos)
            folder = std::filesystem::path(videos) / "RayEngine";
        CoTaskMemFree(videos);
        return folder;
#else
        if (const char* videos = std::getenv("XDG_VIDEOS_DIR"); videos && *videos)
            return std::filesystem::path(videos) / "RayEngine";
        const char* home = std::getenv("HOME");
        if (!home || !*home)
            return {};
#ifdef __APPLE__
        return std::filesystem::path(home) / "Movies" / "RayEngine";
#else
        return std::filesystem::path(home) / "Videos" / "RayEngine";
#endif
#endif
    }

    uint32_t MovieBitRate(const VideoFormat& format)
    {
        const double pixels = double(format.width) * format.height * format.frameRate;
        return uint32_t(std::clamp(pixels * 0.4, 8.0e6, 120.0e6));
    }

    void ToNv12(const uint8_t* rgba, size_t pitch, uint32_t width, uint32_t height, uint8_t* luma, size_t lumaPitch, uint8_t* chroma, size_t chromaPitch)
    {
        // BT.709: Y = 0.2126 R + 0.7152 G + 0.0722 B in 16 to 235, Cb and Cr in 16 to 240, as 16-bit fixed point.
        for (uint32_t y = 0; y < height; ++y)
        {
            const uint8_t* row = rgba + size_t(y) * pitch;
            uint8_t* out = luma + size_t(y) * lumaPitch;
            for (uint32_t x = 0; x < width; ++x)
                out[x] = uint8_t((11966 * row[x * 4] + 40254 * row[x * 4 + 1] + 4064 * row[x * 4 + 2] + (16 << 16) + 32768) >> 16);
        }
        for (uint32_t y = 0; y + 1 < height; y += 2)
        {
            const uint8_t* a = rgba + size_t(y) * pitch;
            const uint8_t* b = a + pitch;
            uint8_t* out = chroma + size_t(y / 2) * chromaPitch;
            for (uint32_t x = 0; x + 1 < width; x += 2)
            {
                const int red = a[x * 4] + a[x * 4 + 4] + b[x * 4] + b[x * 4 + 4];
                const int green = a[x * 4 + 1] + a[x * 4 + 5] + b[x * 4 + 1] + b[x * 4 + 5];
                const int blue = a[x * 4 + 2] + a[x * 4 + 6] + b[x * 4 + 2] + b[x * 4 + 6];
                out[x] = uint8_t((-6596 * red - 22189 * green + 28785 * blue + (128 << 18) + 131072) >> 18);
                out[x + 1] = uint8_t((28785 * red - 26145 * green - 2640 * blue + (128 << 18) + 131072) >> 18);
            }
        }
    }
}
