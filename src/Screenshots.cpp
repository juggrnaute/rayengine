// RayEngine - screenshots of the Scene view.
// Copyright (c) 2026 RayEngine contributors.

#include "Screenshots.h"
#include "TerrainContent.h"   // WritePng
#include "project/AssetMeta.h"   // ToUtf8, FromUtf8

#include <cstdio>
#include <cstdlib>
#include <vector>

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
    std::filesystem::path ScreenshotFolder()
    {
#ifdef _WIN32
        PWSTR pictures = nullptr;
        std::filesystem::path folder;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Pictures, 0, nullptr, &pictures)) && pictures)
            folder = std::filesystem::path(pictures) / "RayEngine";
        CoTaskMemFree(pictures);
        if (folder.empty())
            if (const wchar_t* profile = _wgetenv(L"USERPROFILE"); profile && *profile)
                folder = std::filesystem::path(profile) / "Pictures" / "RayEngine";
        return folder;
#else
        if (const char* pictures = std::getenv("XDG_PICTURES_DIR"); pictures && *pictures)
            return std::filesystem::path(pictures) / "RayEngine";
        if (const char* home = std::getenv("HOME"); home && *home)
            return std::filesystem::path(home) / "Pictures" / "RayEngine";
        return {};
#endif
    }

    std::string SafeFileName(const std::string& text)
    {
        std::string name;
        for (const char c : text)
            if (!(c == '<' || c == '>' || c == ':' || c == '"' || c == '/' || c == '\\' || c == '|' || c == '?' || c == '*'
                    || static_cast<unsigned char>(c) < 32))
                name += c;
        while (!name.empty() && (name.back() == ' ' || name.back() == '.'))
            name.pop_back();
        return name;
    }

    std::filesystem::path ScreenshotFolder(const std::string& gameName)
    {
        const std::filesystem::path folder = ScreenshotFolder();
        const std::string name = SafeFileName(gameName);
        return folder.empty() || name.empty() ? folder : folder.parent_path() / FromUtf8(name);
    }

    std::filesystem::path ScreenshotFile(const std::filesystem::path& folder, const std::string& project, const std::tm& when)
    {
        std::string name = SafeFileName(project);
        if (name.empty())
            name = "Screenshot";
        char stamp[32];
        std::snprintf(stamp, sizeof stamp, " %04d-%02d-%02d %02d-%02d-%02d", when.tm_year + 1900, when.tm_mon + 1, when.tm_mday,
            when.tm_hour, when.tm_min, when.tm_sec);
        name += stamp;
        std::error_code ec;
        std::filesystem::path file = folder / FromUtf8(name + ".png");
        for (int n = 2; std::filesystem::exists(file, ec) && n < 1000; ++n)
            file = folder / FromUtf8(name + " " + std::to_string(n) + ".png");
        return file;
    }

    bool WriteScreenshot(const std::filesystem::path& file, const uint8_t* rgba, int width, int height, size_t rowPitch,
        std::string& error)
    {
        if (!rgba || width < 1 || height < 1 || rowPitch < size_t(width) * 4)
        {
            error = "there's no picture to save";
            return false;
        }
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        if (ec)
        {
            error = "couldn't make the folder " + ToUtf8(file.parent_path()) + " (" + ec.message() + ")";
            return false;
        }
        // (RGB only: the renderer's alpha isn't coverage, and a screenshot is opaque.)
        std::vector<uint8_t> pixels(size_t(width) * size_t(height) * 3);
        for (int y = 0; y < height; ++y)
        {
            const uint8_t* row = rgba + size_t(y) * rowPitch;
            uint8_t* out = pixels.data() + size_t(y) * size_t(width) * 3;
            for (int x = 0; x < width; ++x)
            {
                out[x * 3 + 0] = row[x * 4 + 0];
                out[x * 3 + 1] = row[x * 4 + 1];
                out[x * 3 + 2] = row[x * 4 + 2];
            }
        }
        if (!WritePng(file, width, height, 3, pixels))
        {
            error = "couldn't write " + ToUtf8(file);
            return false;
        }
        return true;
    }
}
