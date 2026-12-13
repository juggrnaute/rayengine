// RayEngine - tests: a sound as it plays (sound S4c: audio/SoundPrepare): its import settings worked
// out on the audio, the 16-bit WAV the editor plays, the Ogg Vorbis a game build packs.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "TestFiles.h"
#include "audio/SoundPrepare.h"
#include "audio/SoundSystem.h"
#include "project/AssetMeta.h"
#include "project/GameAudio.h"

#include <cmath>
#include <fstream>
#include <iterator>

using namespace ray;

namespace
{
    constexpr double kPi = 3.14159265358979323846;

    std::vector<float> Sine(double hz, double seconds, uint32_t rate, uint32_t channels, float amplitude = 0.5f, float offset = 0.f)
    {
        const size_t frames = size_t(seconds * rate);
        std::vector<float> samples(frames * channels);
        for (size_t f = 0; f < frames; ++f)
            for (uint32_t c = 0; c < channels; ++c)
                samples[f * channels + c] = offset + amplitude * float(std::sin(2.0 * kPi * hz * double(f) / rate));
        return samples;
    }

    double Rms(const std::vector<float>& samples)
    {
        double sum = 0.0;
        for (float s : samples)
            sum += double(s) * s;
        return samples.empty() ? 0.0 : std::sqrt(sum / double(samples.size()));
    }

    double Mean(const std::vector<float>& samples)
    {
        double sum = 0.0;
        for (float s : samples)
            sum += s;
        return samples.empty() ? 0.0 : sum / double(samples.size());
    }
}

TEST_CASE("Sound prepare: the DC offset always comes off; nothing else changes by default")
{
    std::vector<float> samples = Sine(440.0, 1.0, 48000, 1, 0.5f, 0.2f);
    const size_t before = samples.size();
    uint32_t channels = 1, rate = 48000;
    PrepareSamples(samples, channels, rate, SoundPrepare{});
    CHECK(samples.size() == before);
    CHECK(channels == 1);
    CHECK(rate == 48000);
    CHECK(std::abs(Mean(samples)) < 1e-4);
    CHECK(Rms(samples) == doctest::Approx(0.5 / std::sqrt(2.0)).epsilon(0.01));
}

TEST_CASE("Sound prepare: Trim Silence cuts the dead air from both ends, keeping 5 ms either side")
{
    std::vector<float> samples(24000, 0.f);   // half a second of silence
    const std::vector<float> tone = Sine(440.0, 1.0, 48000, 1);
    samples.insert(samples.end(), tone.begin(), tone.end());
    samples.insert(samples.end(), 24000, 0.f);
    uint32_t channels = 1, rate = 48000;
    SoundPrepare prepare;
    prepare.trimSilence = true;
    double trimmed = 0.0;
    PrepareSamples(samples, channels, rate, prepare, &trimmed);
    CHECK(trimmed == doctest::Approx(0.5 - 0.005).epsilon(0.01));
    CHECK(double(samples.size()) / 48000.0 == doctest::Approx(1.0 + 0.01).epsilon(0.01));

    // All silent: left as it is (nothing to keep).
    std::vector<float> silent(4800, 0.f);
    PrepareSamples(silent, channels, rate, prepare);
    CHECK(silent.size() == 4800);
}

TEST_CASE("Sound prepare: Force Mono averages the channels; a lower Sample Rate resamples without aliasing")
{
    std::vector<float> stereo = Sine(1000.0, 0.5, 48000, 2);
    uint32_t channels = 2, rate = 48000;
    SoundPrepare mono;
    mono.forceMono = true;
    PrepareSamples(stereo, channels, rate, mono);
    CHECK(channels == 1);
    CHECK(stereo.size() == 24000);
    CHECK(Rms(stereo) == doctest::Approx(0.5 / std::sqrt(2.0)).epsilon(0.01));

    // 1 kHz kept at 22,050 Hz; 20 kHz (above the new rate's 11 kHz Nyquist) filtered out, not folded down.
    SoundPrepare lower;
    lower.sampleRate = 22050;
    std::vector<float> low = Sine(1000.0, 0.5, 48000, 1);
    channels = 1;
    rate = 48000;
    PrepareSamples(low, channels, rate, lower);
    CHECK(rate == 22050);
    CHECK(double(low.size()) == doctest::Approx(0.5 * 22050).epsilon(0.01));
    CHECK(Rms(low) == doctest::Approx(0.5 / std::sqrt(2.0)).epsilon(0.03));
    std::vector<float> high = Sine(20000.0, 0.5, 48000, 1);
    rate = 48000;
    PrepareSamples(high, channels, rate, lower);
    CHECK(Rms(high) < 0.05);
}

TEST_CASE("Sound prepare: the 16-bit WAV and the Ogg Vorbis read back as the same sound")
{
    const std::vector<float> samples = Sine(440.0, 2.0, 44100, 2, 0.4f);
    const std::vector<uint8_t> wav = EncodeWav16(samples, 2, 44100);
    std::vector<float> decoded;
    SoundInfo info;
    std::string error;
    REQUIRE(DecodeSound(wav, decoded, info, error));
    CHECK(info.channels == 2);
    CHECK(info.sampleRate == 44100);
    REQUIRE(decoded.size() == samples.size());
    double worst = 0.0;
    for (size_t i = 0; i < samples.size(); ++i)
        worst = std::max(worst, double(std::abs(decoded[i] - samples[i])));
    CHECK(worst < 2.0 / 32768.0);   // (a step and the dither)

    std::vector<uint8_t> ogg;
    REQUIRE(EncodeOggVorbis(samples, 2, 44100, 5, ogg, error));
    CHECK(ogg.size() < wav.size() / 4);   // (a steady tone: far smaller still)
    REQUIRE(DecodeSound(ogg, decoded, info, error));
    CHECK(info.format == "Ogg Vorbis");
    CHECK(info.channels == 2);
    CHECK(info.sampleRate == 44100);
    CHECK(double(decoded.size()) == doctest::Approx(double(samples.size())).epsilon(0.02));
    CHECK(Rms(decoded) == doctest::Approx(Rms(samples)).epsilon(0.05));

    // Mono, and a lower quality smaller.
    const std::vector<float> mono = Sine(440.0, 2.0, 22050, 1, 0.4f);
    std::vector<uint8_t> low, high;
    REQUIRE(EncodeOggVorbis(mono, 1, 22050, 0, low, error));
    REQUIRE(EncodeOggVorbis(mono, 1, 22050, 10, high, error));
    CHECK(low.size() < high.size());
}

TEST_CASE("Sound prepare: the files: prepared once, compressed from that, named by what changes the audio")
{
    test::TempFolder folder;
    const std::vector<float> samples = Sine(440.0, 1.0, 48000, 2, 0.4f, 0.1f);
    const std::vector<uint8_t> source = EncodeWav16(samples, 2, 48000);
    {
        std::ofstream out(folder / "Hum.wav", std::ios::binary);
        out.write(reinterpret_cast<const char*>(source.data()), std::streamsize(source.size()));
    }
    SoundImportSettings settings;
    settings.forceMono = true;
    settings.sampleRate = 24000;
    const uint64_t hash = PreparedSoundHash(77, settings);
    const auto prepared = PreparedSoundPath(folder.Path(), "guid", hash);
    std::string error;
    REQUIRE(PrepareSoundFile(folder / "Hum.wav", PrepareOf(settings), prepared, error));
    std::ifstream in(prepared, std::ios::binary);
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
    std::vector<float> decoded;
    SoundInfo info;
    REQUIRE(DecodeSound(bytes, decoded, info, error));
    CHECK(info.channels == 1);
    CHECK(info.sampleRate == 24000);
    CHECK(std::abs(Mean(decoded)) < 0.002);

    const auto ogg = CompressedSoundPath(folder.Path(), "guid", hash, 5);
    REQUIRE(CompressSoundFile(prepared, 5, ogg, error));
    CHECK(std::filesystem::file_size(ogg) < std::filesystem::file_size(prepared));
    CHECK(ogg.extension() == ".ogg");
    CHECK(CompressedSoundPath(folder.Path(), "guid", hash, 3) != ogg);   // (a quality its own file)

    // What changes the audio changes the name; Normalize, loop points, Loading and Compress don't.
    SoundImportSettings other = settings;
    other.normalize = true;
    other.loopStart = 1.0;
    other.stream = true;
    other.compress = false;
    CHECK(PreparedSoundHash(77, other) == hash);
    other.trimSilence = true;
    CHECK(PreparedSoundHash(77, other) != hash);
    CHECK(PreparedSoundHash(78, settings) != hash);
}

TEST_CASE("Sound import settings: Trim Silence, Force Mono, Sample Rate and Compress kept in the sidecar")
{
    SoundImportSettings settings;
    CHECK(settings.compress);   // (on for every sound: 2026-11-18)
    CHECK(settings.IsDefault());
    CHECK(SoundImportJson(settings).empty());
    settings.trimSilence = true;
    settings.forceMono = true;
    settings.sampleRate = 22050;
    settings.compress = false;
    CHECK(!settings.IsDefault());
    const Json::Value json = SoundImportJson(settings);
    CHECK(json["compress"].asBool() == false);
    CHECK(SoundImportFromJson(json) == settings);

    GameAudio audio;
    CHECK(audio.compressionQuality == 5);
    audio.compressionQuality = 3;
    GameAudio read;
    AudioFromJson(AudioToJson(audio), read);
    CHECK(read.compressionQuality == 3);
    audio.compressionQuality = 40;
    CHECK(audio.Clamped().compressionQuality == 10);
}
