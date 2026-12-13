// RayEngine - the bad pixel finder's findings and its Console line (BadValueCheck.h): no GPU, tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "debug/BadValueParameters.h"

#include <cstdint>
#include <string>
#include <vector>

namespace ray
{
    // One checked texture's findings, from the GPU's slot.
    struct BadValueFinding
    {
        std::string name;               // "Cloud panorama"
        uint32_t width = 0, height = 0;
        uint32_t count = 0;             // bad pixels
        uint32_t kinds = 0;             // BAD_VALUE_NAN | BAD_VALUE_INFINITE | BAD_VALUE_TOO_BRIGHT
        uint32_t firstAt = 0xFFFFFFFFu; // the first (top-left-most) bad pixel, y x width + x
        float most = 0.f;               // the largest finite value
        uint32_t mostAt = 0;
    };
    // A slot's words (BAD_VALUE_SLOT_WORDS) as a finding.
    BadValueFinding ReadBadValueSlot(const uint32_t* words, const std::string& name, uint32_t width, uint32_t height);
    // The Console line for a frame's findings (in the order checked: the first with bad pixels is
    // where they started, the others had them passed on), or "" when none has any.
    std::string DescribeBadValues(const std::vector<BadValueFinding>& findings);

}
