// RayEngine - a Sound Source while playing: its settings (Volume, Pitch, Near, Far and the rest:
// change them while playing), and playing, stopping and fading it. Get it as any component:
// `self.Get<ray::SoundSource>()`, or a system's `ray::SoundSource&` parameter; the object needs a
// Sound Source component in the Inspector (its Sound is chosen there).
#pragma once

#include "rayengine/EngineComponents.generated.h"
#include "rayengine/detail/Api.h"

namespace ray
{
    // A Sound Source component: its settings are fields (volume, pitch, nearDistance, ...), and these
    // calls play, stop and fade it.
    struct SoundSource : detail::SoundSourceFields
    {
        // Plays its sound from the start (cutting short the play before, if it still plays), switching
        // nothing else; fading in over `fadeSeconds` (below 0: its own Fade In). Starts at the next frame.
        void Play(float fadeSeconds = -1.f) const { Call(0, fadeSeconds, 0.f); }
        // Stops it, fading out over `fadeSeconds` (below 0: its own Fade Out; 0: at once).
        void Stop(float fadeSeconds = -1.f) const { Call(1, fadeSeconds, 0.f); }
        // Fades it from where it is to `share` of its Volume (0 silent, 1 its Volume) over `seconds`,
        // and keeps it there while it plays (the music under a voice; a radio turned down).
        void FadeTo(float share, float seconds) const { Call(2, share, seconds); }
        // Whether it's playing (asked to play this frame counts).
        bool IsPlaying() const { return rayObject != 0 && detail::g_api && detail::g_api->soundSourcePlaying(detail::g_api->engine, rayObject) != 0; }

    private:
        void Call(int what, float a, float b) const
        {
            if (rayObject != 0 && detail::g_api)
                detail::g_api->soundSourceCall(detail::g_api->engine, rayObject, what, a, b);
        }
    };
    // (The engine's: what SoundSource is, for Get<SoundSource>, and that it is its fields' size.)
    inline detail::ComponentDesc* RayComponentDesc(SoundSource*) { return &detail::SoundSourceFields_rayDesc; }
    // (Checked: nothing added to its fields but calls.)
    static_assert(sizeof(SoundSource) == sizeof(detail::SoundSourceFields), "a Sound Source is its fields, and calls");
}
