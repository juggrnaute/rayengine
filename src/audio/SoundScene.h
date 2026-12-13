// RayEngine - the scene's sounds while the game runs (docs/plans/sound.md, S2): every Sound Source
// started, moved, faded and stopped as its object is; sounds played at a place from code; the
// listener at the first Sound Listener that is on, else at the camera. Once a frame, from the
// viewer; GPU-free (tested with a SoundSystem that has no device).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "audio/SoundSystem.h"
#include "project/Guid.h"
#include "scene/Flecs.h"

#include <donut/core/math/math.h>

#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ray
{
    class SceneWorld;

    // Where the ears are, and which way they face (the camera's, when no Sound Listener is on).
    struct SoundEars
    {
        donut::math::float3 position = { 0.f, 0.f, 0.f };
        donut::math::float3 forward = { 0.f, 0.f, 1.f };
        donut::math::float3 up = { 0.f, 1.f, 0.f };
        donut::math::float3 right = { -1.f, 0.f, 0.f };   // (the world is right-handed, +Z ahead: right is -X)
    };

    // A point `position` in the ears' own space (SoundStart::position: +X right, +Y up, -Z ahead).
    donut::math::float3 SoundEarSpace(const SoundEars& ears, const donut::math::float3& position);

    class SoundScene
    {
    public:
        // A Sound asset to play: its bytes, or streamed (null, with the reason, when it can't be read).
        using Reader = std::function<SoundDataRef(const Guid& sound, std::string& error)>;

        // The game started: Play on Start sounds start at the next Update.
        void Begin();
        // The game stopped: every sound it played stops (quickly, without a click).
        void End(SoundSystem& sound);
        [[nodiscard]] bool Running() const { return m_running; }

        // Once a frame while playing: the camera's ears (a Sound Listener's win), every Sound Source
        // followed.
        void Update(SoundSystem& sound, SceneWorld& world, const SoundEars& camera, const Reader& read);

        // From code (ray::SoundSource): an object's Sound Source played (fading in over `fade` seconds;
        // below 0: its own Fade In), stopped (fading out; below 0: its Fade Out), faded to a share of
        // its volume; whether it plays.
        void PlaySource(flecs::entity entity, float fade);
        void StopSource(SoundSystem& sound, flecs::entity entity, float fade);
        void FadeSource(SoundSystem& sound, flecs::entity entity, float volume, float seconds);
        [[nodiscard]] bool SourcePlaying(const SoundSystem& sound, flecs::entity entity) const;

        // From code (ray::Sound::PlayAt): a sound once at a place, Natural falloff between `nearDistance`
        // and `farDistance`. Its number (0: it couldn't).
        uint32_t PlayAt(SoundSystem& sound, const SoundDataRef& bytes, const donut::math::float3& position,
            float volume, float nearDistance, float farDistance, std::string& error, int bus = kBusEffects);

        // From code (ray::Sound::PlayMusic): `bytes` (the sound `asset`) as the music, on the Music bus,
        // looping, crossfading from what played over `fade` seconds (below 0: 1). The same asset while
        // it plays: left as it is. StopMusic: fading out over `fade` (below 0: 1).
        uint32_t PlayMusic(SoundSystem& sound, const SoundDataRef& bytes, const Guid& asset, float fade,
            std::string& error);
        void StopMusic(SoundSystem& sound, float fade);
        // PlayMusic's and StopMusic's fade when given none (Build Settings > Audio > Music Crossfade).
        void SetMusicCrossfade(float seconds) { m_musicCrossfade = seconds; }
        [[nodiscard]] uint32_t Music() const { return m_music.sound; }

        // The ears used last frame (tests; the editor draws nothing for them).
        [[nodiscard]] const SoundEars& Ears() const { return m_ears; }
        [[nodiscard]] size_t PlayingSources() const { return m_voices.size(); }

    private:
        struct Voice
        {
            uint32_t sound = 0;     // SoundSystem's number (0: not playing)
            Guid asset;
            int bus = kBusEffects;
            float pitchScale = 1.f; // this play's random share of Pitch Variation
            // (FadeTo's share is the mixer's fader, apart from the volume set each frame: neither undoes the other.)
        };
        struct Placed
        {
            uint32_t sound = 0;
            donut::math::float3 position;
            float volume = 1.f, nearDistance = 1.f, farDistance = 40.f;
        };
        bool m_running = false;
        SoundEars m_ears;
        std::unordered_map<flecs::entity_t, Voice> m_voices;
        std::unordered_set<flecs::entity_t> m_seenOn;        // on last frame (Play on Start fires when one comes on)
        std::unordered_map<flecs::entity_t, float> m_asked;  // played from code, with its fade (below 0: its own)
        std::vector<Placed> m_placed;
        struct
        {
            uint32_t sound = 0;
            Guid asset;
        } m_music;
        uint32_t m_random = 12345u;
        float m_musicCrossfade = 1.f;
        std::unordered_set<std::string> m_warnedBuses;
        int BusOf(SoundSystem& sound, flecs::entity entity, const struct SoundSource& source);

        float Random01();
        void Start(SoundSystem& sound, flecs::entity entity, const struct SoundSource& source, float fade, const Reader& read);
    };
}
