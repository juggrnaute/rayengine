// RayEngine - screenshots (src/Screenshots): where they go, their names, and the file written.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <fstream>
#include <vector>
#include "Screenshots.h"
#include "project/GameGraphics.h"
#include "project/Guid.h"

using namespace ray;

TEST_CASE("Screenshots: named after the project and the time, never over another")
{
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / ("ray-shots-" + Guid::Generate().ToString());
    std::tm when{};
    when.tm_year = 2026 - 1900;
    when.tm_mon = 10;
    when.tm_mday = 4;
    when.tm_hour = 13;
    when.tm_min = 5;
    when.tm_sec = 9;
    CHECK(ScreenshotFile(folder, "NamingTest", when).filename() == "NamingTest 2026-11-04 13-05-09.png");
    CHECK(ScreenshotFile(folder, "a:b/c?", when).filename() == "abc 2026-11-04 13-05-09.png");   // (characters a file name can't hold)
    CHECK(ScreenshotFile(folder, "", when).filename() == "Screenshot 2026-11-04 13-05-09.png");

    // Written: an opaque PNG, its folder made; the same second again gets " 2".
    std::vector<uint8_t> rgba(4 * 3 * 2 + 8, 0);   // (3 x 2, rows of 16 bytes: a GPU's row pitch)
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 3; ++x)
        {
            uint8_t* p = rgba.data() + y * 16 + x * 4;
            p[0] = 200;
            p[1] = 100;
            p[2] = 50;
            p[3] = 0;   // (the renderer's alpha: left out)
        }
    const std::filesystem::path file = ScreenshotFile(folder, "NamingTest", when);
    std::string error;
    REQUIRE(WriteScreenshot(file, rgba.data(), 3, 2, 16, error));
    std::ifstream in(file, std::ios::binary);
    char signature[8] = {};
    in.read(signature, 8);
    CHECK(std::string(signature + 1, 3) == "PNG");
    CHECK(ScreenshotFile(folder, "NamingTest", when).filename() == "NamingTest 2026-11-04 13-05-09 2.png");
    CHECK_FALSE(WriteScreenshot(file, nullptr, 3, 2, 16, error));

    std::error_code ec;
    std::filesystem::remove_all(folder, ec);
}

TEST_CASE("Photos: every quality setting at its highest, the display and vsync as they were; a game's own folder")
{
    GameGraphics now;
    now.display = GameGraphics::Display::Windowed;
    now.vsync = false;
    now.resolution = 3;
    now.resolutionScale = 60;
    now.bounces = 1;
    now.fogQuality = 0;
    now.lightPicking = 2;
    now.textureQuality = 2;
    const GameGraphics photo = PhotoGraphics(now);
    CHECK(photo.display == GameGraphics::Display::Windowed);
    CHECK_FALSE(photo.vsync);
    CHECK(photo.resolution == 0);        // Native
    CHECK(photo.resolutionScale == 100);
    CHECK(photo.bounces == 4);
    CHECK(photo.fogQuality == 3);        // Ultra
    CHECK(photo.lightPicking == 32);     // the most
    CHECK(photo.textureQuality == 0);    // Full
    CHECK(kPhotoSettleFrames >= 30);     // (the denoiser's history filled)

    CHECK(SafeFileName("Forest: Walk?. ") == "Forest Walk");
    const std::filesystem::path engine = ScreenshotFolder();
    if (!engine.empty())
    {
        CHECK(ScreenshotFolder("Forest: Walk") == engine.parent_path() / "Forest Walk");
        CHECK(ScreenshotFolder("::") == engine);   // (nothing left of the name: the engine's folder)
    }
}
