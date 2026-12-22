// RayEngine - the system's folder picker (File > Open Project, New Project's location).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace ray
{
    // Whether this system has one: Windows and the Mac; Linux with zenity or kdialog installed (FolderPickerProgram.h).
    // Without one the editor asks for the path as text.
    bool HasFolderDialog();
    // The folder chosen, or nothing (cancelled, or no picker here). `start`: where it opens.
    std::optional<std::filesystem::path> PickFolder(const std::string& title, const std::filesystem::path& start);
}
