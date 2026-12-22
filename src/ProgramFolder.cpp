// RayEngine - where this program is.
// Copyright (c) 2026 RayEngine contributors.

#include "ProgramFolder.h"

#include <string>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <cstdint>
#include <mach-o/dyld.h>
#endif

namespace ray
{
    std::filesystem::path ProgramPath()
    {
#if defined(_WIN32)
        std::wstring exe(32768, L'\0');
        const DWORD length = GetModuleFileNameW(nullptr, exe.data(), DWORD(exe.size()));
        exe.resize(length < exe.size() ? length : 0);
        return std::filesystem::path(exe);
#elif defined(__APPLE__)
        uint32_t size = 0;
        _NSGetExecutablePath(nullptr, &size);   // (says how much room the path needs)
        std::string exe(size, '\0');
        if (_NSGetExecutablePath(exe.data(), &size) != 0)
            return {};
        // (As it was started: links and "./" are still in it.)
        std::error_code ec;
        const std::filesystem::path real = std::filesystem::canonical(exe.c_str(), ec);
        return ec ? std::filesystem::path() : real;
#else
        std::error_code ec;
        return std::filesystem::read_symlink("/proc/self/exe", ec);
#endif
    }

    std::filesystem::path ProgramFolder()
    {
        return ProgramPath().parent_path();
    }

    std::filesystem::path AppBundleOf(const std::filesystem::path& program)
    {
        const std::filesystem::path macOS = program.parent_path(), contents = macOS.parent_path(), app = contents.parent_path();
        return macOS.filename() == "MacOS" && contents.filename() == "Contents" && app.extension() == ".app" ? app : std::filesystem::path();
    }

    std::filesystem::path ResourceFolderOf(const std::filesystem::path& program)
    {
        const std::filesystem::path app = AppBundleOf(program);
        return app.empty() ? program.parent_path() : app / "Contents" / "Resources";
    }

    std::filesystem::path ResourceFolder()
    {
        return ResourceFolderOf(ProgramPath());
    }

    std::filesystem::path AppBundle()
    {
        return AppBundleOf(ProgramPath());
    }
}
