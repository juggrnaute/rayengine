// RayEngine - RayPlayer --quality's names.
// Copyright (c) 2026 RayEngine contributors.

#include "play/PlayerQuality.h"

namespace ray
{
    bool ParseQualityResolution(const std::string& name, QualityResolution& out)
    {
        if (name == "native")
            out = QualityResolution::Native;
        else if (name == "quality")
            out = QualityResolution::Quality;
        else if (name == "balanced")
            out = QualityResolution::Balanced;
        else if (name == "performance")
            out = QualityResolution::Performance;
        else
            return false;
        return true;
    }
}
