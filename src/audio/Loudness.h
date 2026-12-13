// RayEngine - how loud a sound is perceived (sound S4b; docs/plans/sound.md): its integrated loudness
// in LUFS as broadcast and game audio measure it (ITU-R BS.1770-4: each channel K-weighted, its power
// over 400 ms blocks, overlapping by three quarters; blocks quieter than -70 LUFS left out, then those
// more than 10 LU under the rest), and its peak. Measured once a sound (in the background), so a sound
// marked Normalize plays at its bus's loudness target whatever it was recorded at: the volume it has
// anyway, no cost while playing. Plain arithmetic, tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ray
{
    struct LoudnessMeasure
    {
        float lufs = -70.f;   // integrated loudness (-70: silence, or too short to say)
        float peak = 0.f;     // the loudest sample, 0 to 1 and over (full scale 1)
    };

    // Samples interleaved, `channels` of them (each weighted 1: left, right, centre; BS.1770's surround
    // weights don't come up for a game's mono and stereo files), at `sampleRate`.
    LoudnessMeasure MeasureLoudness(const std::vector<float>& samples, uint32_t channels, uint32_t sampleRate);

    // The gain (dB) that brings `measured` to `target` (LUFS), held within -24 and +12 dB (a near-silent
    // file isn't turned up to full); 0 for silence.
    float NormalizeGainDb(const LoudnessMeasure& measured, float target);

    // A measure kept beside its sound in the cache (Cache/Sounds/<guid>-<hash>.json), and read back.
    std::string FormatLoudness(const LoudnessMeasure& measure);
    bool ParseLoudness(const std::string& text, LoudnessMeasure& measure);
    // Its file's name: the sound's GUID and content hash (a sound edited is measured again).
    std::string LoudnessFileName(const std::string& guid, uint64_t contentHash);
    // Reads a sound file, measures it and writes the result to `destination` (a temporary file first).
    bool MeasureLoudnessFile(const std::filesystem::path& source, const std::filesystem::path& destination, std::string& error);
}
