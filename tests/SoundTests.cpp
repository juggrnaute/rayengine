// RayEngine - tests: sound (audio/SoundSystem.h), without an audio device: the mix is read back.

#include <doctest/doctest.h>
#include "audio/SoundSystem.h"

#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

using namespace ray;

namespace
{
    // A 16-bit WAV file of a tone, `seconds` long.
    std::vector<uint8_t> ToneWav(double seconds, uint32_t rate = 48000, uint16_t channels = 1, float loudness = 0.5f, double hertz = 440.0)
    {
        const uint32_t frames = uint32_t(seconds * rate);
        const uint32_t dataBytes = frames * channels * 2;
        std::vector<uint8_t> wav;
        auto put = [&](const void* data, size_t n) { wav.insert(wav.end(), (const uint8_t*)data, (const uint8_t*)data + n); };
        auto u32 = [&](uint32_t v) { put(&v, 4); };
        auto u16 = [&](uint16_t v) { put(&v, 2); };
        put("RIFF", 4); u32(36 + dataBytes); put("WAVE", 4);
        put("fmt ", 4); u32(16); u16(1); u16(channels); u32(rate); u32(rate * channels * 2); u16(uint16_t(channels * 2)); u16(16);
        put("data", 4); u32(dataBytes);
        for (uint32_t i = 0; i < frames; ++i)
        {
            const int16_t v = int16_t(std::sin(double(i) * 2.0 * 3.14159265 * hertz / rate) * loudness * 32767.0);
            for (uint16_t c = 0; c < channels; ++c)
                u16(uint16_t(v));
        }
        return wav;
    }

    float Loudest(const std::vector<float>& mix)
    {
        float most = 0.f;
        for (const float v : mix)
            most = std::max(most, std::abs(v));
        return most;
    }
}

TEST_CASE("Sound: a file's length, channels and rate are read; what isn't a sound is refused, saying why")
{
    SoundInfo info;
    std::string error;
    REQUIRE(ReadSoundInfo(ToneWav(0.5, 44100, 2), info, error));
    CHECK(info.format == "WAV");
    CHECK(info.channels == 2);
    CHECK(info.sampleRate == 44100);
    CHECK(info.frames == 22050);
    CHECK(info.seconds == doctest::Approx(0.5));

    const std::vector<uint8_t> notes = { 'h', 'e', 'l', 'l', 'o' };
    CHECK_FALSE(ReadSoundInfo(notes, info, error));
    CHECK(error.find("WAV, Ogg Vorbis, FLAC or MP3") != std::string::npos);
    // Says it's Ogg but isn't: refused, naming the format.
    const std::vector<uint8_t> fakeOgg = { 'O', 'g', 'g', 'S', 0, 0, 0, 0 };
    CHECK_FALSE(ReadSoundInfo(fakeOgg, info, error));
    CHECK(error.find("Ogg Vorbis") != std::string::npos);
}

TEST_CASE("Sound: a sound plays into the mix, is silent when muted, and is let go once it ends")
{
    SoundSystem sound;
    std::string error;
    REQUIRE(sound.Start(false, error));
    CHECK(sound.Running());
    CHECK_FALSE(sound.HasDevice());

    auto tone = std::make_shared<const std::vector<uint8_t>>(ToneWav(0.1));
    const uint32_t playing = sound.Play(tone, 1.f, error);
    REQUIRE(playing != 0);
    CHECK(sound.IsPlaying(playing));
    std::vector<float> mix(2 * 1024);
    sound.Render(mix.data(), 1024);
    CHECK(Loudest(mix) > 0.2f);   // (heard, in both ears)

    sound.SetMuted(true);
    sound.Render(mix.data(), 1024);
    CHECK(Loudest(mix) == 0.f);
    sound.SetMuted(false);

    // Past its end (0.1 s is 4800 frames): ended, and let go at the next Update.
    for (int i = 0; i < 6; ++i)
        sound.Render(mix.data(), 1024);
    CHECK_FALSE(sound.IsPlaying(playing));
    sound.Update();
    CHECK(sound.PlayingCount() == 0);

    // Quieter at half volume; stopped at once.
    const uint32_t quiet = sound.Play(tone, 0.25f, error);
    sound.Render(mix.data(), 1024);
    CHECK(Loudest(mix) < 0.2f);
    CHECK(Loudest(mix) > 0.05f);
    // Stopped: no longer playing at once, faded out over a few milliseconds (no click), then let go.
    sound.Stop(quiet);
    CHECK_FALSE(sound.IsPlaying(quiet));
    sound.Render(mix.data(), 1024);
    sound.Update();
    CHECK(sound.PlayingCount() == 0);
    sound.Render(mix.data(), 1024);
    CHECK(Loudest(mix) == 0.f);

    // What isn't a sound isn't played.
    CHECK(sound.Play(std::make_shared<const std::vector<uint8_t>>(std::vector<uint8_t>{ 1, 2, 3 }), 1.f, error) == 0);
    CHECK_FALSE(error.empty());
}

TEST_CASE("Sound: many at once, and stopping them all")
{
    SoundSystem sound;
    std::string error;
    REQUIRE(sound.Start(false, error));
    auto tone = std::make_shared<const std::vector<uint8_t>>(ToneWav(1.0));
    for (int i = 0; i < 32; ++i)
        REQUIRE(sound.Play(tone, 0.02f, error) != 0);
    CHECK(sound.PlayingCount() == 32);
    std::vector<float> mix(2 * 256);
    sound.Render(mix.data(), 256);
    CHECK(Loudest(mix) > 0.2f);
    sound.StopAll();
    CHECK(sound.PlayingCount() == 0);
}

TEST_CASE("Sound: buses: a bus's volume and fade, Master over all, the preview past them all")
{
    SoundSystem sound;
    std::string error;
    REQUIRE(sound.Start(false, error));
    auto tone = std::make_shared<const std::vector<uint8_t>>(ToneWav(2.0));
    std::vector<float> mix(2 * 2048);
    auto loudness = [&] {
        sound.Render(mix.data(), 2048);   // (past ramps and the volume's easing)
        sound.Render(mix.data(), 2048);
        return Loudest(mix);
    };
    SoundStart start;
    start.bus = kBusEffects;
    const uint32_t effect = sound.Play(tone, start, error);
    REQUIRE(effect != 0);
    CHECK(loudness() == doctest::Approx(0.5f).epsilon(0.02));
    sound.SetBusVolume(kBusEffects, 0.5f);
    CHECK(sound.BusVolume(kBusEffects) == 0.5f);
    CHECK(loudness() == doctest::Approx(0.25f).epsilon(0.02));
    // A fade on top of the volume, kept: a quarter of a half.
    sound.FadeBus(kBusEffects, 0.25f, 0.f);
    CHECK(loudness() == doctest::Approx(0.0625f).epsilon(0.05));
    CHECK(sound.BusFade(kBusEffects) == doctest::Approx(0.25f));
    // Another bus isn't touched; Master turns everything down.
    sound.ResetBuses();
    start.bus = kBusVoice;
    sound.Stop(effect);
    sound.Play(tone, start, error);
    sound.FadeBus(kBusEffects, 0.f, 0.f);
    CHECK(loudness() == doctest::Approx(0.5f).epsilon(0.02));
    sound.SetBusVolume(kBusMaster, 0.f);
    CHECK(loudness() < 1e-4f);
    // The Inspector's preview (no bus) is heard whatever the game did to the buses.
    sound.StopAll();
    const uint32_t preview = sound.Play(tone, 1.f, error);
    REQUIRE(preview != 0);
    CHECK(loudness() == doctest::Approx(0.5f).epsilon(0.02));
    CHECK(SoundBusOf("Voice") == kBusVoice);
    CHECK(SoundBusOf("Footsteps") == -1);
    CHECK(std::string(SoundBusName(kBusUi)) == "UI");
}

TEST_CASE("Sound: buses: muffling cuts the high sounds and keeps the low; a paused bus holds its sounds where they are")
{
    SoundSystem sound;
    std::string error;
    REQUIRE(sound.Start(false, error));
    std::vector<float> mix(2 * 2048);
    auto loudness = [&] {
        sound.Render(mix.data(), 2048);
        sound.Render(mix.data(), 2048);
        return Loudest(mix);
    };
    SoundStart start;
    start.bus = kBusEffects;
    const uint32_t high = sound.Play(std::make_shared<const std::vector<uint8_t>>(ToneWav(4.0, 48000, 1, 0.5f, 8000.0)), start, error);
    const float clear = loudness();
    sound.Muffle(kBusEffects, 1.f, 0.f);
    CHECK(sound.BusMuffle(kBusEffects) == 1.f);
    CHECK(loudness() < clear * 0.05f);   // (8 kHz through a 400 Hz cut-off: all but gone)
    sound.Stop(high, 0.f);
    sound.Render(mix.data(), 2048);
    sound.Update();
    const uint32_t low = sound.Play(std::make_shared<const std::vector<uint8_t>>(ToneWav(4.0, 48000, 1, 0.5f, 100.0)), start, error);
    CHECK(loudness() > 0.4f);   // (100 Hz passes)
    // Muffling reached over time: half way at half the time (by the mixer's clock).
    sound.Muffle(kBusEffects, 0.f, 0.f);
    sound.Muffle(kBusEffects, 1.f, 1.f);   // (over 48000 frames)
    std::vector<float> half(2 * 24000);
    sound.Render(half.data(), 24000);
    sound.Update();
    CHECK(sound.BusMuffle(kBusEffects) == doctest::Approx(0.5f).epsilon(0.05));

    // Paused: silent, and the sound doesn't move on; resumed, it goes on from there.
    const double before = sound.Position(low);
    sound.PauseBus(kBusEffects, true);
    CHECK(sound.BusPaused(kBusEffects));
    CHECK(loudness() < 1e-6f);   // (the filter's last ripple aside)
    CHECK(sound.Position(low) == doctest::Approx(before).epsilon(0.01));
    CHECK(sound.IsPlaying(low));
    // The UI bus plays on.
    SoundStart ui;
    ui.bus = kBusUi;
    sound.Play(std::make_shared<const std::vector<uint8_t>>(ToneWav(1.0)), ui, error);
    CHECK(loudness() > 0.4f);
    sound.PauseBus(kBusEffects, false);
    sound.Render(mix.data(), 2048);
    sound.Render(mix.data(), 2048);
    sound.Render(mix.data(), 2048);
    CHECK(sound.Position(low) > before + 0.05);
    // Reset: every bus back to the start.
    sound.ResetBuses();
    CHECK(sound.BusMuffle(kBusEffects) == 0.f);
    CHECK_FALSE(sound.BusPaused(kBusEffects));
}

#include "project/GameAudio.h"

TEST_CASE("Sound: the project's mixing settings: kept in Project.json as what differs, read back, nonsense put right")
{
    GameAudio defaults;
    CHECK(AudioToJson(defaults).empty());   // (nothing written for a project that changed nothing)
    GameAudio a;
    a.buses[4].compress = true;   // Voice
    a.buses[4].threshold = -24.f;
    a.buses[1].duckedBy = "Voice";   // Music under dialogue
    a.buses[1].duckTo = -12.f;
    a.own.push_back({ "Footsteps", "Effects", {} });
    a.limiterCeiling = -2.f;
    a.musicCrossfade = 2.5f;
    GameAudio b;
    AudioFromJson(AudioToJson(a), b);
    CHECK(b == a.Clamped());
    CHECK(b.BusNames().back() == "Footsteps");

    GameAudio bad;
    bad.own.push_back({ "", "Effects", {} });           // no name: dropped
    bad.own.push_back({ "Music", "Effects", {} });      // one of the six's: dropped
    bad.own.push_back({ "Radio", "Nowhere", {} });      // feeds nothing there is: Effects
    bad.own.push_back({ "Radio", "Voice", {} });        // taken: dropped
    bad.buses[1].duckedBy = "Music";                    // by itself: none
    bad.buses[2].duckedBy = "Thunder";                  // by nothing there is: none
    bad.buses[3].ratio = 500.f;
    const GameAudio c = bad.Clamped();
    REQUIRE(c.own.size() == 1);
    CHECK(c.own[0].name == "Radio");
    CHECK(c.own[0].feeds == "Effects");
    CHECK(c.buses[1].duckedBy.empty());
    CHECK(c.buses[2].duckedBy.empty());
    CHECK(c.buses[3].ratio == 20.f);
}

namespace
{
    struct Mixer
    {
        SoundSystem sound;
        std::vector<float> mix = std::vector<float>(2 * 4096);
        Mixer()
        {
            std::string error;
            REQUIRE(sound.Start(false, error));
        }
        uint32_t Play(int bus, float loudness, double seconds = 4.0, double hertz = 440.0)
        {
            std::string error;
            SoundStart start;
            start.bus = bus;
            return sound.Play(std::make_shared<const std::vector<uint8_t>>(ToneWav(seconds, 48000, 1, loudness, hertz)), start, error);
        }
        // The loudest sample over the next tenth of a second, after `settle` seconds' mixing.
        float Loudness(double settle = 0.1)
        {
            // (Update once per 1024 frames, about every 20 ms: as the engine does once a frame.)
            for (int left = int(settle * 48000); left > 0; left -= 1024)
            {
                sound.Render(mix.data(), 1024);
                sound.Update();
            }
            sound.Render(mix.data(), 4096);
            return Loudest(mix);
        }
    };
}

TEST_CASE("Sound: a compressor brings the loud down and leaves the quiet; the limiter holds the ceiling")
{
    Mixer m;
    GameAudio a;
    a.buses[kBusVoice].compress = true;
    a.buses[kBusVoice].threshold = -20.f;   // 0.1
    a.buses[kBusVoice].ratio = 4.f;
    m.sound.SetMixing(a);
    // Quiet (below the threshold): as it was.
    const uint32_t quiet = m.Play(kBusVoice, 0.05f);
    CHECK(m.Loudness() == doctest::Approx(0.05f).epsilon(0.05));
    m.sound.Stop(quiet, 0.f);
    m.Loudness();
    // Loud: 0.5 is 14 dB over; at 4:1, 3.5 dB over comes out: about 0.15.
    m.Play(kBusVoice, 0.5f);
    const float loud = m.Loudness(0.3);
    CHECK(loud < 0.2f);
    CHECK(loud > 0.12f);
    CHECK(m.sound.BusReduction(kBusVoice) < -6.f);
    m.sound.StopAll();

    // Three loud sounds at once: 1.5, over full scale. The limiter (on by default, -1 dB) holds it.
    Mixer n;
    for (int i = 0; i < 3; ++i)
        n.Play(kBusEffects, 0.5f);
    CHECK(n.Loudness() <= 0.8913f + 1e-3f);
    GameAudio off;
    off.limiter = false;
    n.sound.SetMixing(off);
    CHECK(n.Loudness() > 1.2f);
}

TEST_CASE("Sound: ducking: the music drops while a voice plays, and comes back after")
{
    Mixer m;
    GameAudio a;
    a.buses[kBusMusic].duckedBy = "Voice";
    a.buses[kBusMusic].duckTo = -20.f;   // 0.1 of it
    a.buses[kBusMusic].duckAttack = 0.05f;
    a.buses[kBusMusic].duckRelease = 0.05f;
    m.sound.SetMixing(a);
    m.Play(kBusMusic, 0.5f, 6.0);
    CHECK(m.Loudness() == doctest::Approx(0.5f).epsilon(0.05));
    // A short line on Voice, too quiet to hear here (the music's level is what's measured).
    const uint32_t line = m.Play(kBusVoice, 0.001f, 1.0, 100.0);
    REQUIRE(line != 0);
    m.Loudness(0.02);   // (Update sees it playing)
    CHECK(m.Loudness(0.4) < 0.07f);
    // The line ends: back up.
    CHECK(m.Loudness(1.2) == doctest::Approx(0.5f).epsilon(0.05));
}

TEST_CASE("Sound: a project's own bus feeds one of the six; renamed, it's made again")
{
    Mixer m;
    GameAudio a;
    a.own.push_back({ "Footsteps", "Effects", {} });
    m.sound.SetMixing(a);
    const int footsteps = m.sound.BusOf("Footsteps");
    REQUIRE(footsteps == kBusCount);
    CHECK(m.sound.BusName(footsteps) == "Footsteps");
    CHECK(m.sound.BusCount() == kBusCount + 1);
    const uint32_t step = m.Play(footsteps, 0.5f);
    CHECK(m.Loudness() == doctest::Approx(0.5f).epsilon(0.05));
    // Effects turned down: the footsteps with it.
    m.sound.SetBusVolume(kBusEffects, 0.f);
    CHECK(m.Loudness() < 1e-3f);
    m.sound.SetBusVolume(kBusEffects, 1.f);
    // The same settings again: nothing made again, the step plays on.
    m.sound.SetMixing(a);
    CHECK(m.sound.IsPlaying(step));
    // Renamed: made again; its sounds stop.
    a.own[0].name = "Steps";
    m.sound.SetMixing(a);
    CHECK(m.sound.BusOf("Footsteps") == -1);
    CHECK(m.sound.BusOf("Steps") == kBusCount);
    CHECK_FALSE(m.sound.IsPlaying(step));
    // Gone.
    m.sound.SetMixing(GameAudio());
    CHECK(m.sound.BusCount() == kBusCount);
}

#include "editor/MixerMath.h"
#include "project/PlayerSettings.h"

TEST_CASE("Sound: the player's volumes kept beside their graphics settings; the graphics written only once they chose them")
{
    PlayerSettings player;
    player.volumes["Music"] = 0.4f;
    player.volumes["Footsteps"] = 0.8f;
    const std::string text = FormatPlayerSettings(player);
    CHECK(text.find("\"display\"") == std::string::npos);   // (not chosen: a later game's defaults still apply)
    PlayerSettings back;
    REQUIRE(ParsePlayerSettings(text, back));
    CHECK_FALSE(back.graphicsChosen);
    CHECK(back.volumes == player.volumes);
    // Chosen graphics, with the volumes: both read back.
    player.graphicsChosen = true;
    player.graphics.vsync = false;
    PlayerSettings both;
    REQUIRE(ParsePlayerSettings(FormatPlayerSettings(player), both));
    CHECK(both.graphicsChosen);
    CHECK_FALSE(both.graphics.vsync);
    CHECK(both.volumes.at("Music") == doctest::Approx(0.4f));
    // A file from before (graphics only) still reads: chosen, no volumes.
    PlayerSettings old;
    REQUIRE(ParsePlayerSettings(FormatGraphicsFile(GameGraphics{}), old));
    CHECK(old.graphicsChosen);
    CHECK(old.volumes.empty());
    CHECK_FALSE(ParsePlayerSettings("not json", old));
}

TEST_CASE("Sound: the game's default volumes; the Mixer's mute, solo and meter")
{
    Mixer m;
    GameAudio a;
    a.buses[kBusMusic].volume = 0.5f;
    a.own.push_back({ "Radio", "Voice", {} });
    a.own[0].mixing.volume = 0.25f;
    m.sound.SetMixing(a);
    m.sound.SetDefaultVolumes(a);
    CHECK(m.sound.BusVolume(kBusMusic) == 0.5f);
    CHECK(m.sound.BusVolume(m.sound.BusOf("Radio")) == 0.25f);
    CHECK(m.sound.BusVolume(kBusEffects) == 1.f);
    m.sound.SetDefaultVolumes(GameAudio());   // (the six back to full; Radio isn't in it)
    m.sound.SetBusVolume(m.sound.BusOf("Radio"), 1.f);

    m.Play(kBusMusic, 0.5f);
    m.Play(m.sound.BusOf("Radio"), 0.5f, 4.0, 220.0);
    CHECK(m.Loudness() > 0.5f);   // (both)
    // The meter: what came out of Music since last asked; asked again at once, nothing new yet.
    CHECK(m.sound.TakeBusPeak(kBusMusic) == doctest::Approx(0.5f).epsilon(0.05));
    CHECK(m.sound.TakeBusPeak(kBusMusic) == 0.f);
    // Music muted: Radio alone.
    m.sound.SetBusMuted(kBusMusic, true);
    CHECK(m.Loudness() == doctest::Approx(0.5f).epsilon(0.05));
    CHECK(m.sound.BusVolume(kBusMusic) == 1.f);   // (its volume kept, only silenced)
    m.sound.SetBusMuted(kBusMusic, false);
    // Voice soloed: Radio (feeding it) heard, Music not; Master (fed by it) still passes it on.
    m.sound.SetBusSoloed(kBusVoice, true);
    CHECK(m.Loudness() == doctest::Approx(0.5f).epsilon(0.05));
    m.sound.TakeBusPeak(kBusMusic);
    m.Loudness();
    CHECK(m.sound.TakeBusPeak(kBusMusic) < 1e-3f);
    // Stop: mute and solo gone.
    m.sound.ResetBuses();
    CHECK_FALSE(m.sound.BusSoloed(kBusVoice));
    CHECK(m.Loudness() > 0.5f);
}

TEST_CASE("Sound: the Mixer's decibels: text, faders and meters")
{
    CHECK(DecibelText(1.f) == "+0.0 dB");
    CHECK(DecibelText(0.5f) == "-6.0 dB");
    CHECK(DecibelText(0.f) == "silent");
    CHECK(VolumeToDecibels(0.f) == kFaderFloorDb);
    CHECK(DecibelsToVolume(kFaderFloorDb) == 0.f);
    CHECK(DecibelsToVolume(VolumeToDecibels(0.3f)) == doctest::Approx(0.3f));
    CHECK(MeterFill(0.f) == 0.f);
    CHECK(MeterFill(DecibelsToVolume(kFaderTopDb)) == doctest::Approx(1.f));
    CHECK(MeterFill(1.f) > MeterFill(0.5f));
    CHECK(SnapFader(0.5f) == 0.f);
    CHECK(SnapFader(-0.6f) == 0.f);
    CHECK(SnapFader(-1.f) == -1.f);
    CHECK(SnapFader(3.f) == 3.f);
}

#include "TestFiles.h"
#include "project/ContentFiles.h"
#include "project/PackFile.h"

#include <chrono>
#include <fstream>
#include <thread>

TEST_CASE("Sound: a sound set to Stream is streamed: from a file, or from its part of a game's pack")
{
    test::TempFolder folder;
    const std::vector<uint8_t> wav = ToneWav(3.0, 48000, 2);
    {
        std::ofstream out(folder / "Music.wav", std::ios::binary);
        out.write(reinterpret_cast<const char*>(wav.data()), std::streamsize(wav.size()));
    }
    // A pack holding it uncompressed (as a game build stores sounds), after another file.
    std::string error;
    {
        PackWriter writer;
        REQUIRE(writer.Open(folder / "Game.raypack", error));
        const std::string other(5000, 'x');
        REQUIRE(writer.Add("Assets/Other.txt", other.data(), other.size(), error));
        writer.SetCompression(0);
        REQUIRE(writer.Add("Assets/Music.wav", wav.data(), wav.size(), error));
        REQUIRE(writer.Finish(error));
    }
    auto pack = std::make_shared<PackReader>();
    REQUIRE(pack->Open(folder / "Game.raypack", error));
    uint64_t offset = 0, size = 0;
    REQUIRE(pack->Span("Assets/Music.wav", offset, size));
    CHECK(size == wav.size());
    CHECK(offset > 0);
    CHECK_FALSE(pack->Span("Assets/Other.txt", offset, size));   // (compressed: not a part to read)

    for (const bool fromPack : { false, true })
    {
        CAPTURE(fromPack);
        SoundSystem sound;
        sound.SetStreamLocator([&](const std::string& name, SoundStreamSpan& span) {
            if (name != "Music.wav")
                return false;
            if (fromPack)
            {
                span.file = (folder / "Game.raypack").string();
                return pack->Span("Assets/Music.wav", span.offset, span.size);
            }
            span.file = (folder / "Music.wav").string();
            span.offset = 0;
            span.size = wav.size();
            return true;
        });
        REQUIRE(sound.Start(false, error));
        auto data = std::make_shared<SoundData>();
        data->stream = "Music.wav";
        SoundStart start;
        const uint32_t playing = sound.Play(SoundDataRef(data), start, error);
        REQUIRE_MESSAGE(playing != 0, error);
        CHECK(sound.StreamingCount() == 1);
        std::vector<float> mix(2 * 1024);
        sound.Render(mix.data(), 1024);
        sound.Render(mix.data(), 1024);
        CHECK(Loudest(mix) > 0.2f);   // (heard)
        // To its end (3 s is 144,000 frames), the rest read on miniaudio's own thread meanwhile.
        for (int i = 0; i < 200 && sound.IsPlaying(playing); ++i)
        {
            sound.Render(mix.data(), 1024);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        CHECK_FALSE(sound.IsPlaying(playing));
        sound.Update();
        CHECK(sound.PlayingCount() == 0);
        CHECK(sound.StreamingCount() == 0);
        // A name the locator doesn't know: refused, saying so.
        data->stream = "Missing.wav";
        CHECK(sound.Play(SoundDataRef(data), start, error) == 0);
        CHECK(error.find("streamed") != std::string::npos);
    }
}

#include "project/AssetDatabase.h"
#include "project/AssetMeta.h"

TEST_CASE("Sound: a sound's Loading (Always Load or Stream) is kept in its sidecar and a game's asset table")
{
    test::TempFolder folder;
    const std::filesystem::path meta = folder / "Music.ogg.meta";
    test::WriteFile(meta, "{ \"guid\": \"0123456789abcdef0123456789abcdef\" }");
    SoundImportSettings settings;
    std::string error;
    REQUIRE(ReadMetaSoundImport(meta, settings, error));
    CHECK_FALSE(settings.stream);   // (Always Load by default: no automatic choice)
    settings.stream = true;
    bool changed = false;
    REQUIRE(WriteMetaSoundImport(meta, settings, changed, error));
    CHECK(changed);
    SoundImportSettings back;
    REQUIRE(ReadMetaSoundImport(meta, back, error));
    CHECK(back.stream);
    Guid guid;
    REQUIRE(ReadMetaGuid(meta, guid, error) == MetaReadResult::Ok);
    REQUIRE(WriteMetaSoundImport(meta, SoundImportSettings(), changed, error));
    std::ifstream in(meta);
    const std::string text((std::istreambuf_iterator<char>(in)), {});
    CHECK(text.find("import") == std::string::npos);   // (the default: left out)

    AssetRecord record;
    record.guid = Guid::Generate();
    record.path = "Music.ogg";
    record.type = AssetType::Sound;
    record.soundImport.stream = true;
    std::vector<AssetRecord> parsed;
    REQUIRE(ParseAssetTable(FormatAssetTable({ record }), parsed, error));
    REQUIRE(parsed.size() == 1);
    CHECK(parsed[0].soundImport.stream);
}
