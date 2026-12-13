// RayEngine - tests: the scene's sounds while playing (audio/SoundScene.h, sound S2), mixed without
// an audio device and read back.

#include <doctest/doctest.h>
#include "audio/SoundScene.h"
#include "scene/Components.h"
#include "scene/SceneWorld.h"
#include "scene/SoundComponents.h"
#include "project/GameAudio.h"

#include <cmath>
#include <memory>
#include <string>
#include <vector>

using namespace ray;
using namespace donut::math;

namespace
{
    // A 16-bit mono WAV file of a tone, `seconds` long.
    std::vector<uint8_t> Tone(double seconds)
    {
        const uint32_t rate = 48000, frames = uint32_t(seconds * rate), dataBytes = frames * 2;
        std::vector<uint8_t> wav;
        auto put = [&](const void* data, size_t n) { wav.insert(wav.end(), (const uint8_t*)data, (const uint8_t*)data + n); };
        auto u32 = [&](uint32_t v) { put(&v, 4); };
        auto u16 = [&](uint16_t v) { put(&v, 2); };
        put("RIFF", 4); u32(36 + dataBytes); put("WAVE", 4);
        put("fmt ", 4); u32(16); u16(1); u16(1); u32(rate); u32(rate * 2); u16(2); u16(16);
        put("data", 4); u32(dataBytes);
        for (uint32_t i = 0; i < frames; ++i)
            u16(uint16_t(int16_t(std::sin(double(i) * 2.0 * 3.14159265 * 440.0 / rate) * 0.5 * 32767.0)));
        return wav;
    }

    // The loudest sample in each ear over `frames`.
    struct Ears { float left = 0.f, right = 0.f; float Most() const { return std::max(left, right); } };
    Ears Listen(SoundSystem& sound, uint64_t frames = 2048)
    {
        std::vector<float> mix(frames * 2);
        sound.Render(mix.data(), frames);
        Ears ears;
        for (uint64_t i = 0; i < frames; ++i)
        {
            ears.left = std::max(ears.left, std::abs(mix[i * 2]));
            ears.right = std::max(ears.right, std::abs(mix[i * 2 + 1]));
        }
        return ears;
    }

    struct Setup
    {
        SoundSystem sound;
        SceneWorld world;
        SoundScene scene;
        SoundEars camera;   // at the origin, facing +Z (right is -X)
        Guid tone = Guid::Generate();
        SoundDataRef bytes = std::make_shared<const SoundData>(SoundData{ Tone(2.0), {} });
        SoundScene::Reader read = [this](const Guid& guid, std::string& error) -> SoundDataRef {
            if (guid == tone)
                return bytes;
            error = "no such sound";
            return nullptr;
        };
        Setup()
        {
            std::string error;
            REQUIRE(sound.Start(false, error));
        }
        flecs::entity Source(const float3& at, bool playOnStart = true)
        {
            Transform t;
            t.position = at;
            flecs::entity e = world.CreateEntity("Speaker", t);
            SoundSource source;
            source.sound = tone;
            source.playOnStart = playOnStart;
            source.loop = true;
            source.nearDistance = 1.f;
            source.farDistance = 20.f;
            e.set(source);
            world.UpdateTransforms();
            return e;
        }
        void Frame()
        {
            world.UpdateTransforms();
            scene.Update(sound, world, camera, read);
            sound.Update();
        }
    };
}

TEST_CASE("Sound: distance makes a sound quieter, Natural as in the open air or Linear, silent past Far")
{
    CHECK(SoundDistanceGain(0.5f, 1.f, 40.f, SoundFalloff::Natural) == 1.f);   // (inside Near: full)
    CHECK(SoundDistanceGain(1.f, 1.f, 40.f, SoundFalloff::Natural) == doctest::Approx(1.f));
    // Natural: about half at twice Near (a bit under, so it reaches silence at Far rather than never).
    const float twice = SoundDistanceGain(2.f, 1.f, 40.f, SoundFalloff::Natural);
    CHECK(twice > 0.45f);
    CHECK(twice < 0.5f);
    CHECK(SoundDistanceGain(40.f, 1.f, 40.f, SoundFalloff::Natural) == doctest::Approx(0.f));
    CHECK(SoundDistanceGain(100.f, 1.f, 40.f, SoundFalloff::Natural) == 0.f);
    // Linear: a straight line from Near to Far.
    CHECK(SoundDistanceGain(10.f, 0.f, 20.f, SoundFalloff::Linear) == doctest::Approx(0.5f));
    CHECK(SoundDistanceGain(25.f, 0.f, 20.f, SoundFalloff::Linear) == 0.f);
    // Each step further is quieter.
    float last = 2.f;
    for (float d = 1.f; d < 40.f; d += 1.f)
    {
        const float g = SoundDistanceGain(d, 1.f, 40.f, SoundFalloff::Natural);
        CHECK(g < last + 1e-6f);
        last = g;
    }
}

TEST_CASE("Sound: a place in the listener's own space: right is right however the world is turned")
{
    SoundEars ears;   // facing +Z: right is -X
    CHECK(SoundEarSpace(ears, float3(-3.f, 0.f, 0.f)).x == doctest::Approx(3.f));
    CHECK(SoundEarSpace(ears, float3(0.f, 0.f, 5.f)).z == doctest::Approx(-5.f));   // (ahead is -Z)
    CHECK(SoundEarSpace(ears, float3(0.f, 2.f, 0.f)).y == doctest::Approx(2.f));
    // Turned to face +X: right is now +Z.
    ears.forward = float3(1.f, 0.f, 0.f);
    ears.right = cross(ears.forward, ears.up);
    CHECK(ears.right.z == doctest::Approx(1.f));
    CHECK(SoundEarSpace(ears, float3(0.f, 0.f, 4.f)).x == doctest::Approx(4.f));
}

TEST_CASE("Sound: a Sound Source plays on start, from its side, quieter far off, and stops when switched off or the game ends")
{
    Setup s;
    // On the listener's right (-X), within Near.
    const flecs::entity right = s.Source(float3(-0.5f, 0.f, 0.f));
    // Nothing until the game runs.
    s.Frame();
    CHECK(s.scene.PlayingSources() == 0);
    s.scene.Begin();
    s.Frame();
    REQUIRE(s.scene.PlayingSources() == 1);
    Listen(s.sound, 1024);   // (past the start's fade-in)
    const Ears heard = Listen(s.sound);
    CHECK(heard.Most() > 0.1f);
    CHECK(heard.right > heard.left * 1.5f);

    // Moved far off (past Far): silent, still playing.
    {
        Transform t;
        t.position = float3(-30.f, 0.f, 0.f);
        s.world.SetTransform(right, t);
    }
    s.Frame();
    Listen(s.sound, 1024);
    CHECK(Listen(s.sound).Most() < 0.001f);
    CHECK(s.scene.SourcePlaying(s.sound, right));

    // Back close, then switched off: stops (fading out), and on again: plays again (Play on Start).
    {
        Transform t;
        t.position = float3(-0.5f, 0.f, 0.f);
        s.world.SetTransform(right, t);
    }
    s.Frame();
    right.get_mut<SoundSource>().enabled = false;
    s.Frame();
    CHECK(s.scene.PlayingSources() == 0);
    Listen(s.sound, 1024);
    s.sound.Update();
    CHECK(Listen(s.sound).Most() < 1e-6f);   // (the buses' filters' last ripple dying away)
    right.get_mut<SoundSource>().enabled = true;
    s.Frame();
    CHECK(s.scene.PlayingSources() == 1);

    // The game ends: every sound stops.
    s.scene.End(s.sound);
    CHECK(s.scene.PlayingSources() == 0);
    CHECK_FALSE(s.scene.SourcePlaying(s.sound, right));
    Listen(s.sound, 1024);
    s.sound.Update();
    CHECK(s.sound.PlayingCount() == 0);
}

TEST_CASE("Sound: a Sound Source without Play on Start waits for code; Stop and FadeTo from code; a Sound Listener hears in place of the camera")
{
    Setup s;
    const flecs::entity source = s.Source(float3(0.f, 0.f, 2.f), false);
    s.scene.Begin();
    s.Frame();
    CHECK(s.scene.PlayingSources() == 0);
    CHECK_FALSE(s.scene.SourcePlaying(s.sound, source));

    s.scene.PlaySource(source, -1.f);
    CHECK(s.scene.SourcePlaying(s.sound, source));   // (asked: counts as playing)
    s.Frame();
    REQUIRE(s.scene.PlayingSources() == 1);
    Listen(s.sound, 1024);
    const float full = Listen(s.sound).Most();
    CHECK(full > 0.05f);

    // Faded to a quarter over no time (its 5 ms ramp): a quarter as loud, and the volume set each frame keeps it.
    s.scene.FadeSource(s.sound, source, 0.25f, 0.f);
    s.Frame();
    Listen(s.sound, 1024);
    CHECK(Listen(s.sound).Most() == doctest::Approx(full * 0.25f).epsilon(0.1));

    s.scene.StopSource(s.sound, source, 0.f);
    CHECK_FALSE(s.scene.SourcePlaying(s.sound, source));
    s.Frame();
    CHECK(s.scene.PlayingSources() == 0);   // (and not started again: Play on Start is off)

    // A Sound Listener 30 m away (past Far) hears nothing, though the camera is close.
    Transform t;
    t.position = float3(0.f, 0.f, 40.f);
    s.world.CreateEntity("Ears", t).set(SoundListener{});
    s.scene.PlaySource(source, 0.f);
    s.Frame();
    CHECK(s.scene.Ears().position.z == doctest::Approx(40.f));
    Listen(s.sound, 1024);
    CHECK(Listen(s.sound).Most() < 0.001f);
    s.scene.End(s.sound);
}

TEST_CASE("Sound: a sound played at a place stays there as the listener turns")
{
    Setup s;
    s.scene.Begin();
    s.Frame();
    std::string error;
    // To the listener's left (+X).
    REQUIRE(s.scene.PlayAt(s.sound, s.bytes, float3(3.f, 0.f, 0.f), 1.f, 1.f, 40.f, error) != 0);
    s.Frame();
    Listen(s.sound, 1024);
    Ears heard = Listen(s.sound);
    CHECK(heard.left > heard.right * 1.5f);
    // Turned round (facing -Z): it's on the right now.
    s.camera.forward = float3(0.f, 0.f, -1.f);
    s.camera.right = cross(s.camera.forward, s.camera.up);
    s.Frame();
    Listen(s.sound, 1024);
    heard = Listen(s.sound);
    CHECK(heard.right > heard.left * 1.5f);
    s.scene.End(s.sound);
    // Not while the game isn't running.
    CHECK(s.scene.PlayAt(s.sound, s.bytes, float3(0.f), 1.f, 1.f, 40.f, error) == 0);
}

TEST_CASE("Sound: the music: one track, looping on the Music bus, crossfading to the next; a Sound Source's bus")
{
    Setup s;
    s.scene.Begin();
    s.Frame();
    std::string error;
    const Guid other = Guid::Generate();
    const uint32_t first = s.scene.PlayMusic(s.sound, s.bytes, s.tone, 0.f, error);
    REQUIRE(first != 0);
    // The same again: left playing.
    CHECK(s.scene.PlayMusic(s.sound, s.bytes, s.tone, 2.f, error) == first);
    Listen(s.sound, 1024);
    CHECK(Listen(s.sound).Most() > 0.4f);
    // The Music bus turned down: the music with it.
    s.sound.SetBusVolume(kBusMusic, 0.f);
    Listen(s.sound, 2048);
    CHECK(Listen(s.sound).Most() < 1e-3f);
    s.sound.SetBusVolume(kBusMusic, 1.f);
    // Another: the first fades out (stopped), the second in.
    const uint32_t second = s.scene.PlayMusic(s.sound, s.bytes, other, 0.5f, error);
    REQUIRE(second != 0);
    CHECK(second != first);
    CHECK_FALSE(s.sound.IsPlaying(first));
    CHECK(s.sound.IsPlaying(second));
    CHECK(s.scene.Music() == second);
    s.scene.StopMusic(s.sound, 0.f);
    CHECK_FALSE(s.sound.IsPlaying(second));
    CHECK(s.scene.Music() == 0);

    // A Sound Source on the Voice bus: silent when Voice is.
    s.sound.SetBusVolume(kBusVoice, 0.f);
    const flecs::entity speaker = s.Source(float3(0.f, 0.f, 0.5f));
    speaker.get_mut<SoundSource>().bus = SoundSourceBus::Voice;
    s.Frame();
    REQUIRE(s.scene.PlayingSources() == 1);
    for (int i = 0; i < 14; ++i)
        Listen(s.sound, 2048);   // (past the first music's half-second fade out)
    CHECK(Listen(s.sound).Most() < 1e-3f);
    // The game ends: the buses as at the start, ready for the next.
    s.scene.End(s.sound);
    CHECK(s.sound.BusVolume(kBusVoice) == 1.f);
}

TEST_CASE("Sound: a Sound Source on one of the project's own buses; a name that isn't one plays on Effects")
{
    Setup s;
    GameAudio a;
    a.own.push_back({ "Radio", "Voice", {} });
    s.sound.SetMixing(a);
    s.scene.Begin();
    const flecs::entity radio = s.Source(float3(0.f, 0.f, 0.5f));
    radio.get_mut<SoundSource>().bus = SoundSourceBus::Project;
    radio.get_mut<SoundSource>().ownBus = "Radio";
    s.Frame();
    REQUIRE(s.scene.PlayingSources() == 1);
    s.sound.SetBusVolume(kBusVoice, 0.f);   // (Radio feeds Voice)
    Listen(s.sound, 2048);
    CHECK(Listen(s.sound).Most() < 1e-3f);
    s.sound.SetBusVolume(kBusVoice, 1.f);
    // Misnamed: on Effects, heard.
    radio.get_mut<SoundSource>().ownBus = "Radoi";
    s.Frame();
    s.sound.SetBusVolume(kBusVoice, 0.f);
    Listen(s.sound, 2048);
    CHECK(Listen(s.sound).Most() > 0.1f);
    s.scene.End(s.sound);
}

TEST_CASE("Sound Source: Near, Far and Falloff show while In the World is on")
{
    // (2026-11-19: they were hidden: their condition said "inTheWorld=1", a toggle reads On or Off.)
    const ValueType& type = SoundSourceType();
    const ValueField* nearField = FindValueField(type, "nearDistance");
    REQUIRE(nearField);
    CHECK(FieldShown(type, *nearField, Json::Value(Json::objectValue)));
    Json::Value off(Json::objectValue);
    off["inTheWorld"] = false;
    CHECK_FALSE(FieldShown(type, *nearField, off));
}

TEST_CASE("Every field's show-when condition names a value its field can have")
{
    // A toggle reads On or Off; a choice one of its names. Anything else never matches, and the field hides
    // for good (the Sound Source's Near and Far, until 2026-11-19).
    std::function<void(const std::vector<ValueField>&, const std::string&)> check = [&](const std::vector<ValueField>& fields,
                                                                                         const std::string& where) {
        for (const ValueField& field : fields)
        {
            if (field.entries)
                check(*field.entries, where + "." + field.name);
            std::string condition = field.shownWhen ? field.shownWhen : "";
            const size_t equals = condition.find('=');
            if (equals == std::string::npos)
                continue;
            std::string other = condition.substr(0, equals);
            if (!other.empty() && other.back() == '!')
                other.pop_back();
            const ValueField* subject = nullptr;
            for (const ValueField& f : fields)
                if (other == f.name)
                    subject = &f;
            CAPTURE(where);
            CAPTURE(field.name);
            CAPTURE(condition);
            if (!subject)
                continue;   // (a field of the component around a list's entry, or a shader setting's: not checked here)
            const std::string wanted = condition.substr(equals + 1);
            for (size_t start = 0; start <= wanted.size();)
            {
                const size_t bar = wanted.find('|', start);
                const std::string value = wanted.substr(start, (bar == std::string::npos ? wanted.size() : bar) - start);
                if (subject->kind == ValueKind::Toggle)
                    CHECK((value == "On" || value == "Off"));
                else if (subject->kind == ValueKind::Choice)
                    CHECK(("|" + std::string(subject->choices) + "|").find("|" + value + "|") != std::string::npos);
                start = (bar == std::string::npos ? wanted.size() : bar) + 1;
            }
        }
    };
    for (const ValueType& type : ValueTypes())
        check(type.fields, type.type);
}
