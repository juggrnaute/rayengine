// RayEngine - a game's mixing (sound S3b; docs/plans/sound.md): what Build Settings > Audio sets,
// kept in Project.json as "audio". A project's own buses, each bus's compressor and ducking, the
// limiter on Master, the music's crossfade. Plain data, no sound device: audio/SoundSystem applies it.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <json/json.h>

#include <string>
#include <vector>

namespace ray
{
    // What a bus does to the sound passing through it, beyond its volume.
    struct BusMixing
    {
        // Its volume the first time a player starts the game, 0 to 1 (after that, the player's own:
        // ray::Sound::SetBusVolume, remembered). 1 for all, usually.
        float volume = 1.f;
        // Loudness Target (sound S4b): a sound marked Normalize plays on this bus at this loudness
        // (LUFS, as measured by BS.1770), whatever it was recorded at. -18 for every bus by default.
        float loudness = -18.f;
        // A compressor: above `threshold` (dB), the level rises only 1/`ratio` as fast (3: 3 dB louder
        // in, 1 dB louder out), so the loud and the quiet sit closer together (voices recorded on
        // different microphones). `attack` and `release` (milliseconds): how fast it reacts and lets go.
        // `makeup` (dB): turned up afterwards, back to about where it was.
        bool compress = false;
        float threshold = -18.f;
        float ratio = 3.f;
        float attack = 10.f;
        float release = 150.f;
        float makeup = 0.f;
        // Ducking: while any sound plays on the bus named `duckedBy` (or a bus feeding it), this one
        // drops to `duckTo` (dB) over `duckAttack` seconds, and comes back over `duckRelease` once it
        // stops (the music under dialogue, with no code). Empty: never.
        std::string duckedBy;
        float duckTo = -10.f;
        float duckAttack = 0.2f;
        float duckRelease = 0.8f;

        friend bool operator==(const BusMixing&, const BusMixing&) = default;
    };

    // A bus of the project's own (Footsteps, Weapons): by name, feeding one of the five or Master.
    struct OwnBus
    {
        std::string name;
        std::string feeds = "Effects";
        BusMixing mixing;

        friend bool operator==(const OwnBus&, const OwnBus&) = default;
    };

    struct GameAudio
    {
        // The engine's six (Master, Music, Ambience, Effects, Voice, UI: audio/SoundSystem's order).
        BusMixing buses[6];
        std::vector<OwnBus> own;
        // The limiter on Master: nothing goes out louder than `limiterCeiling` (dB below full scale),
        // however many loud sounds pile up, so the mix never clips (crackles). On by default.
        bool limiter = true;
        float limiterCeiling = -1.f;
        // ray::Sound::PlayMusic's crossfade when it's given none (seconds).
        float musicCrossfade = 1.f;
        // Compression Quality (S4c): the Ogg Vorbis quality of every sound a game build compresses, 0 to
        // 10 (Vorbis's scale; 5, about 160 kbit/s for stereo at 44.1 kHz, sounds the same as the WAV to
        // nearly everyone; 3, about 112, for a smaller game).
        int compressionQuality = 5;

        // Values brought within range; own buses with no name, a taken name or feeding a bus that isn't
        // one of the six dropped or put right; a duck by a bus that doesn't exist, or by itself, removed.
        [[nodiscard]] GameAudio Clamped() const;
        // Every bus's name: the six, then the project's own.
        [[nodiscard]] std::vector<std::string> BusNames() const;
        friend bool operator==(const GameAudio&, const GameAudio&) = default;
    };

    // The six's names, in order.
    extern const char* const kEngineBusNames[6];

    // As JSON (only what differs from the defaults), and back (a missing value keeps the default).
    Json::Value AudioToJson(const GameAudio& settings);
    void AudioFromJson(const Json::Value& json, GameAudio& settings);
}
