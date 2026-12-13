// RayEngine - sound: playing the project's sounds while the game runs. Part of the project code API
// (docs/code.md, "Sound").
#pragma once

#include "rayengine/Math.h"
#include "rayengine/SoundRef.h"
#include "rayengine/detail/Api.h"

#include <cstdint>
#include <initializer_list>

namespace ray::Bus
{
    // The buses every sound plays through, by name: each a volume the player's settings and the game's
    // code turn up and down, fade, muffle and pause, for a whole kind of sound at once. All feed Master
    // (everything's volume). A Sound Source picks its bus in the Inspector; code passes one of these.
    inline constexpr const char* Master = "Master";
    inline constexpr const char* Music = "Music";         // PlayMusic's, and Sound Sources set to it
    inline constexpr const char* Ambience = "Ambience";   // wind, birds, a room's hum
    inline constexpr const char* Effects = "Effects";     // most things: Play and PlayAt's, unless told otherwise
    inline constexpr const char* Voice = "Voice";         // speech
    inline constexpr const char* UI = "UI";               // menus: not paused by Sound::Pause
}

namespace ray::Sound
{
    // A sound that was started: stop it, or ask whether it still plays. Copies refer to the same
    // sound. Empty (none) if Play couldn't start one.
    struct Playing
    {
        // The sound's number while it plays (0: none). Kept by the engine; nothing to set.
        uint32_t id = 0;

        // Whether it was started at all.
        bool Valid() const { return id != 0; }
        // Whether it is still playing (false once it ended or was stopped).
        bool IsPlaying() const { return id != 0 && detail::g_api && detail::g_api->soundPlaying(detail::g_api->engine, id) != 0; }
        // Stops it at once.
        void Stop() const
        {
            if (id != 0 && detail::g_api)
                detail::g_api->stopSound(detail::g_api->engine, id);
        }
    };

    // Plays `sound` once at `volume` (1 as recorded, 0 silent, a little above 1 louder), not placed
    // anywhere: heard the same wherever the camera is (a click, a stinger, a voice on a radio). Many
    // can play at once; each ends on its own. The sound's file is read the first time it plays and
    // kept, so later plays start at once. While playing only: when the game stops, every sound stops.
    // Returns the sound playing (empty if `sound` is None, or isn't a sound).
    // On the Effects bus.
    inline Playing Play(const SoundRef& sound, float volume = 1.f)
    {
        if (!detail::g_api || !sound.Valid())
            return Playing();
        return Playing{ detail::g_api->playSound(detail::g_api->engine, sound.guid, volume) };
    }

    // The same on `bus` (ray::Bus::UI, ray::Bus::Voice, ...): a menu's click on UI, so it's heard while
    // the game's sounds are paused.
    inline Playing Play(const SoundRef& sound, const char* bus, float volume = 1.f)
    {
        if (!detail::g_api || !sound.Valid())
            return Playing();
        return Playing{ detail::g_api->playSoundOn(detail::g_api->engine, sound.guid, bus, volume, nullptr, 0.f, 0.f) };
    }

    // Plays `sound` once at `point` in the world (a footstep, an impact, a door): full volume within
    // `nearDistance` metres of the listener, quieter further off (as sound is in the open), silent past
    // `farDistance`, from the left or the right as the listener turns. It stays where it started
    // (for a sound that moves with an object, use a Sound Source on it). As Play otherwise.
    inline Playing PlayAt(const SoundRef& sound, const Vec3& point, float volume = 1.f, float nearDistance = 1.f, float farDistance = 40.f)
    {
        if (!detail::g_api || !sound.Valid())
            return Playing();
        const float at[3] = { point.x, point.y, point.z };
        return Playing{ detail::g_api->playSoundAt(detail::g_api->engine, sound.guid, at, volume, nearDistance, farDistance) };
    }

    // The same on `bus` (Effects for the other).
    inline Playing PlayAt(const SoundRef& sound, const Vec3& point, const char* bus, float volume = 1.f, float nearDistance = 1.f, float farDistance = 40.f)
    {
        if (!detail::g_api || !sound.Valid())
            return Playing();
        const float at[3] = { point.x, point.y, point.z };
        return Playing{ detail::g_api->playSoundOn(detail::g_api->engine, sound.guid, bus, volume, at, nearDistance, farDistance) };
    }

    // Plays `sound` as the game's music, on the Music bus, looping: the music playing fades out as it
    // fades in over `crossfadeSeconds` (below 0: 1 second; 0: a cut). The same sound again while it
    // plays: nothing changes (call it every frame the player is in combat, say, without restarting it).
    inline Playing PlayMusic(const SoundRef& sound, float crossfadeSeconds = -1.f)
    {
        if (!detail::g_api || !sound.Valid())
            return Playing();
        return Playing{ detail::g_api->playMusic(detail::g_api->engine, sound.guid, crossfadeSeconds) };
    }

    // The music stops, fading out over `fadeSeconds` (below 0: 1 second).
    inline void StopMusic(float fadeSeconds = -1.f)
    {
        if (detail::g_api)
            detail::g_api->playMusic(detail::g_api->engine, nullptr, fadeSeconds);
    }

    // A bus's volume, 0 silent to 1 full (above 1 louder): the player's setting, what a settings menu's
    // slider sets. At once (smoothed over a few milliseconds, so dragging a slider doesn't crackle), and
    // remembered for the player's next start in a built game (in the editor, until Stop).
    inline void SetBusVolume(const char* bus, float volume)
    {
        if (detail::g_api)
            detail::g_api->busCall(detail::g_api->engine, bus, 0, volume, 0.f);
    }
    // A bus's volume, as SetBusVolume left it (1 at the start).
    inline float BusVolume(const char* bus) { return detail::g_api ? detail::g_api->busValue(detail::g_api->engine, bus, 0) : 1.f; }

    // Fades a bus to `share` of its volume over `seconds`, and keeps it there (the music down to 0.3
    // under dialogue, then back to 1): on top of SetBusVolume, so the player's setting is kept.
    inline void FadeBus(const char* bus, float share, float seconds)
    {
        if (detail::g_api)
            detail::g_api->busCall(detail::g_api->engine, bus, 1, share, seconds);
    }
    // Where a bus's fade is now (1: none).
    inline float BusFade(const char* bus) { return detail::g_api ? detail::g_api->busValue(detail::g_api->engine, bus, 1) : 1.f; }

    // Muffles a bus, `amount` 0 clear to 1 heavily muffled (only the low sounds left, as through a wall
    // or under water), reached over `seconds`: a pause menu, a dazed player, under water.
    inline void Muffle(const char* bus, float amount, float seconds = 0.f)
    {
        if (detail::g_api)
            detail::g_api->busCall(detail::g_api->engine, bus, 2, amount, seconds);
    }
    // Where a bus's muffling is now (0: clear).
    inline float BusMuffle(const char* bus) { return detail::g_api ? detail::g_api->busValue(detail::g_api->engine, bus, 2) : 0.f; }

    // Pauses the game's sounds (every bus but UI): each holds where it is, silent, until Resume. For a
    // pause menu: its clicks on the UI bus are still heard.
    inline void Pause()
    {
        if (detail::g_api)
            for (const char* bus : { Bus::Music, Bus::Ambience, Bus::Effects, Bus::Voice })
                detail::g_api->busCall(detail::g_api->engine, bus, 3, 1.f, 0.f);
    }
    // The game's sounds go on from where Pause held them.
    inline void Resume()
    {
        if (detail::g_api)
            for (const char* bus : { Bus::Music, Bus::Ambience, Bus::Effects, Bus::Voice })
                detail::g_api->busCall(detail::g_api->engine, bus, 3, 0.f, 0.f);
    }
    // Whether the game's sounds are paused.
    inline bool IsPaused() { return detail::g_api && detail::g_api->busValue(detail::g_api->engine, Bus::Effects, 3) != 0.f; }
}
