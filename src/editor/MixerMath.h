// RayEngine - the numbers behind the Mixer panel and Build Settings > Audio (sound S3c): volumes
// shown in decibels, faders in decibels, a meter's height. No GPU, tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <string>

namespace ray
{
    // The quietest a fader goes before it's silent, and the loudest (decibels).
    constexpr float kFaderFloorDb = -60.f;
    constexpr float kFaderTopDb = 6.f;

    // A volume (1: as it is) in decibels: "+0.0 dB", "-6.0 dB", "silent".
    std::string DecibelText(float volume);
    // A volume as decibels (kFaderFloorDb at and below its floor), and back (0 at the floor).
    float VolumeToDecibels(float volume);
    float DecibelsToVolume(float decibels);
    // How full a meter is for a level (a sample's size, 1 full scale): 0 at kFaderFloorDb, 1 at
    // kFaderTopDb, even in decibels between.
    float MeterFill(float level);
    // A fader dragged near 0 dB catches there (within kFaderSnapDb), so it's easy to put back.
    constexpr float kFaderSnapDb = 0.75f;
    float SnapFader(float decibels);
}
