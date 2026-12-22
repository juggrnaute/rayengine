// RayEngine - the desktop's Trash on Linux and the Mac: where deleted assets go, so a mistake can be undone from the
// file manager (Windows has its Recycle Bin: AssetFiles.cpp calls the shell for it; a Mac, its own call: TrashMac.mm). Linux's is written from the
// freedesktop.org Trash specification 1.0, which GNOME's, KDE's and the other file managers read.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace ray
{
#ifndef _WIN32
    // Moves the files and folders to the Trash, all of them or none: if one can't go, those already moved
    // come back and `error` says why. Never deletes anything for good. Missing ones are skipped. Safe on
    // a worker thread.
#ifdef __APPLE__
    // `where`: where each file went (the tests put theirs back from there).
    bool MoveToTrash(const std::vector<std::filesystem::path>& files, std::string& error, std::vector<std::filesystem::path>* where = nullptr);
#else
    bool MoveToTrash(const std::vector<std::filesystem::path>& files, std::string& error);
#endif
#endif
}
