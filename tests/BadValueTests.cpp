// RayEngine - tests: the bad pixel finder's report (View > Debug > Find Bad Pixels; render/BadValueReport).
// Copyright (c) 2026 RayEngine contributors.

#include "render/BadValueReport.h"

#include <doctest/doctest.h>

#include <cstring>

using namespace ray;

namespace
{
    std::vector<uint32_t> Slot(uint32_t count, uint32_t kinds, uint32_t firstAt, float most, uint32_t mostAt)
    {
        std::vector<uint32_t> words(BAD_VALUE_SLOT_WORDS, 0u);
        words[BAD_VALUE_COUNT] = count;
        words[BAD_VALUE_KINDS] = kinds;
        words[BAD_VALUE_FIRST_AT] = firstAt;
        std::memcpy(&words[BAD_VALUE_MOST], &most, sizeof(float));
        words[BAD_VALUE_MOST_AT] = mostAt;
        return words;
    }
}

TEST_CASE("Bad pixels: nothing found says nothing; the first texture with any is named first, with where")
{
    const std::vector<uint32_t> clean = Slot(0, 0, 0xFFFFFFFFu, 3.5f, 10);
    CHECK(DescribeBadValues({ ReadBadValueSlot(clean.data(), "Sky without clouds", 512, 256) }).empty());

    // The panorama first (its texel at x 5, y 2 of 2048 wide), then the image it was passed on to.
    const std::vector<uint32_t> panorama = Slot(3, BAD_VALUE_TOO_BRIGHT, 2 * 2048 + 5, 60000.f, 2 * 2048 + 5);
    const std::vector<uint32_t> image = Slot(1000, BAD_VALUE_NAN | BAD_VALUE_INFINITE, 7, 2.f, 0);
    const BadValueFinding a = ReadBadValueSlot(panorama.data(), "Cloud panorama", 2048, 1024);
    CHECK(a.count == 3);
    CHECK(a.most == doctest::Approx(60000.f));
    const std::string line = DescribeBadValues({ ReadBadValueSlot(clean.data(), "Sky without clouds", 512, 256), a,
        ReadBadValueSlot(image.data(), "Real-time image (before bloom)", 1280, 720) });
    CHECK(line.find("Bad pixels: Cloud panorama: 3 bad pixels (too bright), the first at (5, 2) of 2048 x 1024") == 0);
    CHECK(line.find("brightest 6e+04 at (5, 2)") != std::string::npos);
    CHECK(line.find("; then Real-time image (before bloom): 1000 bad pixels (not a number, infinite), the first at (7, 0)") != std::string::npos);
    CHECK(line.find("brightest in the others: Sky without clouds 3.5.") != std::string::npos);   // (clean: only its brightest)
}
