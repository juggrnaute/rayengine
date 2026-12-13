// RayEngine - sound's components (docs/plans/sound.md, S2): a Sound Source plays a sound, from its
// object's place or everywhere at once; a Sound Listener puts the ears on its object instead of at
// the camera. Plain data: audio/SoundScene plays them while the game runs.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "project/Guid.h"
#include "scene/ValueComponents.h"

#include <cstdint>
#include <string>

namespace ray
{
    // How a placed sound gets quieter between its Near and Far.
    enum class SoundFalloff : uint8_t
    {
        Natural = 0,   // as sound does in the open: halving in loudness each time the distance doubles, silent at Far
        Linear = 1,    // evenly from full at Near to silent at Far
    };
    // A Sound Source's bus (SoundSystem's kBusMusic and on, less one: Master isn't offered).
    enum class SoundSourceBus : uint8_t { Music = 0, Ambience, Effects, Voice, Ui, Project };

    struct SoundSource
    {
        bool enabled = true;
        Guid sound;                     // a Sound asset (null: none)
        SoundSourceBus bus = SoundSourceBus::Effects;   // what it's mixed under
        std::string ownBus;                             // Project: one of the project's own buses, by name
        float volume = 1.f;             // 0 to 2
        float pitch = 1.f;              // 1 as recorded; 2 an octave up, 0.5 an octave down (and faster, slower)
        float pitchVariation = 0.f;     // 0 to 1: each play's pitch a random amount up or down, as a share of an octave
        bool loop = false;
        bool playOnStart = true;
        bool inTheWorld = true;         // placed (louder near, panned) or heard the same everywhere
        float nearDistance = 1.f;       // metres: full volume closer than this
        float farDistance = 40.f;       // metres: silent past this
        SoundFalloff falloff = SoundFalloff::Natural;
        float fadeIn = 0.f;             // seconds, when it starts
        float fadeOut = 0.f;            // seconds, when it is stopped (or switched off)
        bool present = true;
    };

    struct SoundListener
    {
        bool enabled = true;
        bool present = true;
    };

    const ValueType& SoundSourceType();
    const ValueType& SoundListenerType();

    // How loud a placed sound is at `distance` metres (0 to 1), before its Volume.
    float SoundDistanceGain(float distance, float nearDistance, float farDistance, SoundFalloff falloff);
}
