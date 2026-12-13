// RayEngine - sound (docs/plans/sound.md; decision 0020): the audio device and the sounds playing
// through it, over miniaudio, which mixes on its own thread. The game's frame only starts, stops and
// moves sounds; nothing here waits on that thread. Step S1: hearing anything (the Inspector's
// preview, the Scene panel's Mute); sounds in the world, buses and game builds come in S2 to S4.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace ray
{
    struct GameAudio;
    // What a sound file holds.
    struct SoundInfo
    {
        double seconds = 0.0;
        uint32_t channels = 0;      // 1 mono, 2 stereo
        uint32_t sampleRate = 0;    // samples a second (44100, 48000)
        uint64_t frames = 0;        // samples per channel
        std::string format;         // "WAV", "Ogg Vorbis", "FLAC", "MP3"
    };

    // A sound file's bytes: whether it can be played, and what it holds. False, with the reason, if
    // not (not one of the four formats, or damaged).
    bool ReadSoundInfo(const std::vector<uint8_t>& bytes, SoundInfo& info, std::string& error);
    // A sound file decoded whole: its samples as floats, channels interleaved (S4b: measuring its
    // loudness). False, with the reason, if it can't be read.
    bool DecodeSound(const std::vector<uint8_t>& bytes, std::vector<float>& samples, SoundInfo& info, std::string& error);

    // A sound to play (S4a): its file's bytes, held in memory (Always Load: they start at once), or a
    // file streamed, read a little ahead while it plays (Stream: music, ambience, dialogue), named for
    // the stream locator (SetStreamLocator). One of the two; the sound's import setting chooses.
    struct SoundData
    {
        std::vector<uint8_t> bytes;
        std::string stream;
        // Normalize (S4b): its measured loudness (LUFS); NaN: played as recorded (not marked, or not
        // measured yet). Played at its bus's Loudness Target (NormalizeGainDb).
        float loudness = std::numeric_limits<float>::quiet_NaN();
        // Loop points (seconds): a looping sound plays from its start, then loops between these (music
        // whose intro plays once). loopEnd 0: its end.
        double loopStart = 0.0, loopEnd = 0.0;
    };
    using SoundDataRef = std::shared_ptr<const SoundData>;
    // Where a streamed sound's bytes are: a file, and the part of it that is the sound (a game's pack
    // holds its sounds as they are, uncompressed, so they can be read a part at a time).
    struct SoundStreamSpan
    {
        std::string file;   // UTF-8
        uint64_t offset = 0;
        uint64_t size = 0;
    };

    // How a sound is started (Play).
    struct SoundStart
    {
        float volume = 1.f;
        float pitch = 1.f;
        bool loop = false;
        // Placed: heard from `position` (metres, in the listener's own space: +X to its right, +Y up,
        // -Z ahead), panned left and right. Not placed: the same in both ears. How loud it is for its
        // distance is the caller's (SoundScene), in `volume`.
        bool placed = false;
        float position[3] = { 0.f, 0.f, 0.f };
        float fadeIn = 0.f;   // seconds
        // The bus it plays through (SoundSystem's numbers: kMusic, ...); below 0, none: straight to the
        // output, past every bus's volume, fade, muffling and pause (the Inspector's preview).
        int bus = -1;
    };

    // The buses every sound plays through (sound S3), all into Master. Numbers for SoundStart::bus.
    enum SoundBus : int
    {
        kBusMaster = 0,
        kBusMusic,
        kBusAmbience,
        kBusEffects,
        kBusVoice,
        kBusUi,
        kBusCount
    };
    // Their names, as code and the Sound Source's Bus name them ("Music"); -1 for a name that isn't one.
    const char* SoundBusName(int bus);
    int SoundBusOf(const std::string& name);

    class SoundSystem
    {
    public:
        SoundSystem();
        ~SoundSystem();
        SoundSystem(const SoundSystem&) = delete;
        SoundSystem& operator=(const SoundSystem&) = delete;

        // Opens the default audio device (`device`), or mixes without one (tests: Render reads the mix).
        // False, with the reason, when there's no device: everything below still works, silently.
        bool Start(bool device, std::string& error);
        void Shutdown();
        [[nodiscard]] bool Running() const;
        [[nodiscard]] bool HasDevice() const;

        // Plays a sound file's bytes once, not in the world (the Inspector's preview; `ray::Sound::Play`
        // later), at `volume`. Its number (0: it couldn't). The bytes are kept until it ends.
        uint32_t Play(std::shared_ptr<const std::vector<uint8_t>> bytes, float volume, std::string& error);
        uint32_t Play(std::shared_ptr<const std::vector<uint8_t>> bytes, const SoundStart& start, std::string& error);
        // A sound held or streamed (SoundData). A streamed one's file is opened now (its start read), the
        // rest read on miniaudio's own thread, ahead of where it plays.
        uint32_t Play(const SoundDataRef& data, const SoundStart& start, std::string& error);
        // How a streamed sound's name is found (the editor: a file in the project; a game: its part of
        // the pack). Set before playing any.
        void SetStreamLocator(std::function<bool(const std::string& name, SoundStreamSpan& span)> locate);
        [[nodiscard]] size_t StreamingCount() const;   // (Stats)
        // Stops a sound, fading out over `fadeSeconds` (at least a few milliseconds, so it doesn't click);
        // let go once silent.
        void Stop(uint32_t sound, float fadeSeconds = 0.f);
        // From its volume now to `volume` (0 to 1, times its own volume) over `seconds`.
        void FadeTo(uint32_t sound, float volume, float seconds);
        // While it plays: its volume, pitch, and (placed) where it is in the listener's space.
        void SetVolume(uint32_t sound, float volume);
        void SetPitch(uint32_t sound, float pitch);
        void SetPosition(uint32_t sound, const float position[3]);
        void StopAll();
        [[nodiscard]] bool IsPlaying(uint32_t sound) const;
        // Where a sound is, in seconds, and how long it is.
        [[nodiscard]] double Position(uint32_t sound) const;

        // Buses (S3). Each has the player's volume (`SetBusVolume`: steady, 0 to 1, for a settings
        // menu), a fade on top of it (`FadeBus`: to `share` of that volume over `seconds`, kept there),
        // muffling (`Muffle`: 0 clear to 1 heavily muffled, high frequencies cut, reached over
        // `seconds`) and a pause (its sounds hold where they are, unheard, until it's resumed). A bus
        // passes all of that on to the buses feeding it: Master's volume is everything's.
        void SetBusVolume(int bus, float volume);
        [[nodiscard]] float BusVolume(int bus) const;
        void FadeBus(int bus, float share, float seconds);
        [[nodiscard]] float BusFade(int bus) const;   // where its fade is now
        void Muffle(int bus, float amount, float seconds);
        [[nodiscard]] float BusMuffle(int bus) const;   // where its muffling is now
        void PauseBus(int bus, bool paused);
        [[nodiscard]] bool BusPaused(int bus) const;
        // Every bus as at the start: full volume, no fade, clear, playing (the game stopped).
        void ResetBuses();
        // The project's mixing (Build Settings > Audio; S3b): its own buses (after the six, in its order;
        // made again, their sounds stopped, only when they change), each bus's compressor and ducking,
        // Master's limiter. Without it: the six, the limiter on at -1 dB, nothing else.
        void SetMixing(const GameAudio& settings);
        // A bus by its name, the six's or the project's (-1: none); how many; each one's name.
        [[nodiscard]] int BusOf(const std::string& name) const;
        [[nodiscard]] int BusCount() const;
        [[nodiscard]] std::string BusName(int bus) const;
        // How much a bus's compressor and limiter took off the level lately, in dB (0: nothing; -6: half).
        [[nodiscard]] float BusReduction(int bus) const;
        // Each bus's volume as the project's mixing has it (the game's defaults, before a player's own).
        void SetDefaultVolumes(const GameAudio& settings);
        // The Mixer panel's, while testing (never saved; ResetBuses clears them): a bus muted, or soloed
        // (only soloed buses heard, with what feeds them and what they feed).
        void SetBusMuted(int bus, bool muted);
        void SetBusSoloed(int bus, bool soloed);
        [[nodiscard]] bool BusMuted(int bus) const;
        [[nodiscard]] bool BusSoloed(int bus) const;
        // The loudest sample out of a bus since this was last asked (0 to 1 and over; its volume, fade,
        // compressor and ducking in, its muffling not): the Mixer's meter.
        float TakeBusPeak(int bus);

        // Everything silent (the editor's Mute); sounds go on playing, unheard.
        void SetMuted(bool muted);
        [[nodiscard]] bool Muted() const { return m_muted; }

        // Once a frame: sounds that ended are let go (their memory freed); muffling moved on.
        void Update();
        [[nodiscard]] size_t PlayingCount() const;

        // Without a device: the next `frames` of the mix, stereo floats interleaved (tests).
        void Render(float* out, uint64_t frames);

    private:
        struct Voice;
        uint32_t StartVoice(std::unique_ptr<Voice> voice, const SoundStart& start);
        void MakeBuses();
        int AddBus(const std::string& name, int parent);
        void RemoveBusesFrom(int first);
        void ApplyAudible();
        void UpdateMuffle(int bus, float amount);
        struct State;
        std::unique_ptr<State> m_state;
        bool m_muted = false;
    };
}
