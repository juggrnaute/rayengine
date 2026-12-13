// RayEngine - colour lookup tables in the .cube format (the Colour Lookup post effect, 2026-10-27):
// the plain text format image editors and grading programs export a grade as (Photoshop's Export
// Color Lookup Tables, DaVinci Resolve, and most others). Only 3D tables over 0 to 1 are taken; a
// 1D table, or one over another range, is refused with the reason. No GPU, tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ray
{
    struct CubeLut
    {
        uint32_t size = 0;              // entries along each side (2 to 64)
        std::vector<float> rgb;         // size^3 colours, red changing fastest, then green, then blue
    };

    bool ParseCubeLut(std::string_view text, CubeLut& out, std::string& error);
}
