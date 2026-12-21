// RayEngine - the folder picker on Linux: the desktop's own, through the small program that shows it
// (zenity on GNOME and most others, kdialog on KDE). The engine needs no toolkit of its own for it.
// No window code here, so it is tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace ray
{
#ifndef _WIN32
    // The program to use, looked for in `searchPath` (PATH's form); empty if there is none. `desktop`: XDG_CURRENT_DESKTOP's.
    std::filesystem::path FindFolderPicker(const std::string& searchPath, const std::string& desktop);
    // What to start it with. It opens at `start`, or the nearest folder above it that exists.
    std::vector<std::string> FolderPickerCommand(const std::filesystem::path& program, const std::string& title,
        const std::filesystem::path& start);
    // Runs it until it closes, calling `idle` about 60 times a second meanwhile. Nothing if it was cancelled.
    std::optional<std::filesystem::path> RunFolderPicker(const std::vector<std::string>& command, const std::function<void()>& idle);
#endif
}
