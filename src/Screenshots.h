// RayEngine - screenshots of the Scene view (the author's list, 2026-11-03: "a hotkey that takes a
// screenshot and logs its location to the console (would ideally be somewhere not in the project
// hierarchy)"): where they go and how they're named and written. The GPU read is the Viewer's
// (Viewer::SaveScreenshot); this part needs no GPU, so it is tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstddef>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <string>

namespace ray
{
    // The user's Pictures folder's "RayEngine" folder (Windows: the Pictures known folder, wherever
    // it was moved; elsewhere $XDG_PICTURES_DIR or ~/Pictures). Empty if none can be found.
    std::filesystem::path ScreenshotFolder();
    // The same, for a built game: its own folder in Pictures, named after it (characters a folder name
    // can't hold left out; "RayEngine" if nothing is left).
    std::filesystem::path ScreenshotFolder(const std::string& gameName);
    // `name` with the characters a Windows file name can't hold left out, and no space or dot at its end.
    std::string SafeFileName(const std::string& name);

    // A new file in `folder` for a screenshot of project `project` taken at `when` (local time):
    // "<project> 2026-11-04 13-05-09.png", with " 2", " 3" ... added if that name is taken. Characters a
    // file name can't hold are left out of the project's name ("Screenshot" if nothing is left).
    std::filesystem::path ScreenshotFile(const std::filesystem::path& folder, const std::string& project, const std::tm& when);

    // Writes `rgba` (width x height pixels, 4 bytes each, rowPitch bytes a row, sRGB-encoded as shown)
    // as an opaque PNG, its folder made if needed. False with `error` saying why.
    bool WriteScreenshot(const std::filesystem::path& file, const uint8_t* rgba, int width, int height, size_t rowPitch,
        std::string& error);
}
