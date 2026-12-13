// RayEngine - RayPlayer --quality's names for the rendering resolution. (The player's settings are
// the game's graphics settings, project/GameGraphics.h, since game builds GB5.) No GPU, tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "render/DlssMath.h"

#include <string>

namespace ray
{
    // "native", "quality", "balanced" or "performance"; false for anything else.
    bool ParseQualityResolution(const std::string& name, QualityResolution& out);
}
