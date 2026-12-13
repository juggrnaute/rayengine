// RayEngine - the Mixer's numbers (editor/MixerMath.h).
// Copyright (c) 2026 RayEngine contributors.

#include "editor/MixerMath.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ray
{
    std::string DecibelText(float volume)
    {
        if (!(volume > 0.f) || VolumeToDecibels(volume) <= kFaderFloorDb)
            return "silent";
        char text[32];
        std::snprintf(text, sizeof(text), "%+.1f dB", 20.f * std::log10(volume));
        return text;
    }

    float VolumeToDecibels(float volume)
    {
        if (!(volume > 0.f))
            return kFaderFloorDb;
        return std::max(20.f * std::log10(volume), kFaderFloorDb);
    }

    float DecibelsToVolume(float decibels)
    {
        if (decibels <= kFaderFloorDb)
            return 0.f;
        return std::pow(10.f, decibels / 20.f);
    }

    float MeterFill(float level)
    {
        return std::clamp((VolumeToDecibels(level) - kFaderFloorDb) / (kFaderTopDb - kFaderFloorDb), 0.f, 1.f);
    }

    float SnapFader(float decibels) { return std::abs(decibels) < kFaderSnapDb ? 0.f : decibels; }
}
