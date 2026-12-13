// RayEngine - tests: how loud a sound is perceived (audio/Loudness.h, ITU-R BS.1770-4; sound S4b).
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "audio/Loudness.h"

#include <cmath>
#include <vector>

using namespace ray;

namespace
{
    std::vector<float> Sine(double seconds, uint32_t rate, uint32_t channels, float amplitude, double hertz = 997.0)
    {
        std::vector<float> samples;
        const size_t frames = size_t(seconds * rate);
        for (size_t f = 0; f < frames; ++f)
            for (uint32_t c = 0; c < channels; ++c)
                samples.push_back(float(amplitude * std::sin(2.0 * 3.14159265358979 * hertz * double(f) / rate)));
        return samples;
    }
}

TEST_CASE("Loudness: a sine reads as the standard says, at any sample rate")
{
    // BS.1770's own check: a full-scale 997 Hz sine in one channel is -3.01 LUFS; both channels, 0.
    for (const uint32_t rate : { 44100u, 48000u, 22050u })
    {
        CAPTURE(rate);
        CHECK(MeasureLoudness(Sine(3.0, rate, 1, 1.f), 1, rate).lufs == doctest::Approx(-3.01f).epsilon(0.03));
        CHECK(MeasureLoudness(Sine(3.0, rate, 2, 1.f), 2, rate).lufs == doctest::Approx(0.f).scale(1.f).epsilon(0.1));
        // A tenth of the amplitude: 20 dB quieter.
        CHECK(MeasureLoudness(Sine(3.0, rate, 1, 0.1f), 1, rate).lufs == doctest::Approx(-23.01f).epsilon(0.01));
    }
    const LoudnessMeasure measure = MeasureLoudness(Sine(1.0, 48000, 1, 0.5f), 1, 48000);
    CHECK(measure.peak == doctest::Approx(0.5f).epsilon(0.01));
}

TEST_CASE("Loudness: silence and quiet stretches don't drag the measure down (the gates)")
{
    CHECK(MeasureLoudness(std::vector<float>(48000, 0.f), 1, 48000).lufs <= -70.f);
    // A line of dialogue with long pauses reads as loud as the speech, not the average with the gaps.
    std::vector<float> speech = Sine(2.0, 48000, 1, 0.25f);
    const float alone = MeasureLoudness(speech, 1, 48000).lufs;
    std::vector<float> withPauses(48000 * 3, 0.f);
    withPauses.insert(withPauses.end(), speech.begin(), speech.end());
    withPauses.insert(withPauses.end(), size_t(48000 * 3), 0.f);
    // (Within 1 LU: the blocks across speech's start and end count partly, as the standard means them
    // to; the plain average over the whole file would be 6 LU under.)
    const float paused = MeasureLoudness(withPauses, 1, 48000).lufs;
    CHECK(paused > alone - 1.f);
    CHECK(paused <= alone + 0.01f);
    // Rumble counts for little (the K-weighting's high-pass): a 20 Hz tone reads far quieter than 1 kHz.
    CHECK(MeasureLoudness(Sine(3.0, 48000, 1, 1.f, 20.0), 1, 48000).lufs < -10.f);
    // A short sound (under a block) is still measured.
    CHECK(MeasureLoudness(Sine(0.1, 48000, 1, 1.f), 1, 48000).lufs > -10.f);
}

TEST_CASE("Loudness: the gain to a target, held within -24 and +12 dB, and its cache file")
{
    LoudnessMeasure quiet;
    quiet.lufs = -30.f;
    CHECK(NormalizeGainDb(quiet, -18.f) == doctest::Approx(12.f));
    quiet.lufs = -36.f;
    CHECK(NormalizeGainDb(quiet, -18.f) == doctest::Approx(12.f));   // (held)
    LoudnessMeasure loud;
    loud.lufs = -8.f;
    CHECK(NormalizeGainDb(loud, -18.f) == doctest::Approx(-10.f));
    CHECK(NormalizeGainDb(LoudnessMeasure(), -18.f) == 0.f);   // (silence: left as it is)

    loud.peak = 0.9f;
    LoudnessMeasure back;
    REQUIRE(ParseLoudness(FormatLoudness(loud), back));
    CHECK(back.lufs == doctest::Approx(-8.f));
    CHECK(back.peak == doctest::Approx(0.9f));
    CHECK_FALSE(ParseLoudness("not json", back));
    CHECK(LoudnessFileName("abc", 255) == "abc-00000000000000ff-loudness.json");
}
