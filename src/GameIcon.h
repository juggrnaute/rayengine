// RayEngine - a built game's icon (game builds GB4, docs/plans/game-build.md): a picture from the
// project (Build Settings' Icon) made into the sizes Windows shows (16 to 256 pixels), and put into the
// game's program in place of the engine's icon. Making the sizes is tested; putting them into the
// program is Windows only.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ray
{
    struct IconImage
    {
        int size = 0;                   // width and height, in pixels
        std::vector<uint8_t> bytes;     // as an icon holds it: PNG at 256, a 32-bit bitmap below
    };

    // The sizes made, largest first: 256 (Explorer's large icons), 64, 48, 32, 24, 16.
    inline constexpr int kIconSizes[] = { 256, 64, 48, 32, 24, 16 };

    // `rgba` (`width` x `height`, 8 bits a channel, straight alpha) in every size: a picture that isn't
    // square is fitted inside the square, centred, the rest transparent.
    std::vector<IconImage> MakeIconImages(const uint8_t* rgba, int width, int height);

    // The same from a picture file (PNG, JPG, TGA or BMP). Empty, with `error` saying why, if it
    // can't be read.
    std::vector<IconImage> LoadIconImages(const std::filesystem::path& picture, std::string& error);

    // The same picture as a Mac app's icon (an .icns file: PNGs from 16 to 1024 pixels, none larger than the picture
    // needs). Empty, with `error` saying why, if it can't be read.
    std::vector<uint8_t> LoadMacIcon(const std::filesystem::path& picture, std::string& error);
    std::vector<uint8_t> MacIconBytes(const uint8_t* rgba, int width, int height);

    // An .ico file holding the images.
    std::vector<uint8_t> IconFileBytes(const std::vector<IconImage>& images);

    // Puts the images into the program `exe` (a copy of RayPlayer.exe) as its icon, replacing the
    // engine's: what Explorer and the taskbar show, and the window's icon (the resource GLFW_ICON,
    // src/RayEngine.rc). Windows only: elsewhere false with a note.
    bool SetProgramIcon(const std::filesystem::path& exe, const std::vector<IconImage>& images, std::string& error);
}
