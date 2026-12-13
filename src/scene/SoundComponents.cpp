// RayEngine - sound's components: see SoundComponents.h.
// Copyright (c) 2026 RayEngine contributors.

#include "scene/SoundComponents.h"

#include <algorithm>

namespace ray
{
    namespace
    {
        void SetSoundSource(flecs::entity entity, const Json::Value& fields, bool present)
        {
            const ValueType& t = SoundSourceType();
            SoundSource s;
            s.enabled = ToggleField(t, fields, "enabled");
            s.sound = MaterialField(fields, "sound");
            s.bus = SoundSourceBus(ChoiceField(t, fields, "bus"));
            s.ownBus = TextField(fields, "ownBus");
            s.volume = NumberField(t, fields, "volume");
            s.pitch = NumberField(t, fields, "pitch");
            s.pitchVariation = NumberField(t, fields, "pitchVariation");
            s.loop = ToggleField(t, fields, "loop");
            s.playOnStart = ToggleField(t, fields, "playOnStart");
            s.inTheWorld = ToggleField(t, fields, "inTheWorld");
            s.nearDistance = NumberField(t, fields, "nearDistance");
            s.farDistance = std::max(NumberField(t, fields, "farDistance"), s.nearDistance + 0.01f);
            s.falloff = SoundFalloff(ChoiceField(t, fields, "falloff"));
            s.fadeIn = NumberField(t, fields, "fadeIn");
            s.fadeOut = NumberField(t, fields, "fadeOut");
            s.present = present;
            entity.set<SoundSource>(s);
        }

        void SetSoundListener(flecs::entity entity, const Json::Value& fields, bool present)
        {
            SoundListener l;
            l.enabled = ToggleField(SoundListenerType(), fields, "enabled");
            l.present = present;
            entity.set<SoundListener>(l);
        }
    }

    const ValueType& SoundSourceType()
    {
        static const ValueType type = [] {
            auto placed = [](ValueField field) {
                field.shownWhen = "inTheWorld=On";   // (a toggle reads On or Off: "=1" never matched, the fields were hidden; 2026-11-19)
                return field;
            };
            return ValueType{
                "SoundSource",
                "Sound Source",
                {
                    { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "",
                        "Switch it off and it stops (fading out over Fade Out); on again, it plays if Play on Start is on." },
                    { "sound", "Sound", ValueKind::Sound, { 0.f }, 0.f, 0.f, 0.f, "",
                        "The sound it plays: a .wav, .ogg, .flac or .mp3 file in the project. Drag one from the Explorer. It plays "
                        "while the game runs (Play), not while editing." },
                    { "bus", "Bus", ValueKind::Choice, { 2.f }, 0.f, 0.f, 0.f, "",
                        "Which volume it's mixed under, so the player's settings and the game's code can turn a whole kind of "
                        "sound up or down at once (ray::Sound::SetBusVolume, FadeBus, Muffle): Music, Ambience (wind, birds, a "
                        "room's hum), Effects (most things), Voice (speech) or UI (menus: not paused with the game's sounds). "
                        "The Project's: one of the project's own buses (Build Settings > Audio), named below.",
                        "Music|Ambience|Effects|Voice|UI|The Project's" },
                    [] {
                        ValueField own{ "ownBus", "Own Bus", ValueKind::Text, { 0.f }, 0.f, 0.f, 0.f, "",
                            "The name of one of the project's own buses (Build Settings > Audio: Footsteps, Weapons). A name "
                            "that isn't one plays on Effects, with a Console line." };
                        own.shownWhen = "bus=The Project's";
                        return own;
                    }(),
                    { "volume", "Volume", ValueKind::Number, { 1.f }, 0.f, 2.f, 0.01f, "%.2f",
                        "How loud: 1 as recorded, 0 silent, up to 2 (twice as loud: it can distort)." },
                    { "pitch", "Pitch", ValueKind::Number, { 1.f }, 0.1f, 4.f, 0.01f, "%.2f",
                        "1 as recorded; 2 an octave higher and twice as fast, 0.5 an octave lower and half as fast." },
                    { "pitchVariation", "Pitch Variation", ValueKind::Number, { 0.f }, 0.f, 1.f, 0.01f, "%.2f",
                        "Each time it plays, the pitch moves a random amount up or down, up to this share of an octave (0.1: a "
                        "little), so a sound played again and again doesn't sound copied (footsteps, impacts)." },
                    { "loop", "Loop", ValueKind::Toggle, { 0.f }, 0.f, 1.f, 0.f, "",
                        "Starts again at its end, until stopped (a waterfall, a hum, music)." },
                    { "playOnStart", "Play on Start", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "",
                        "Plays as soon as the game starts, or when the object is spawned or switched on. Off: it waits for the "
                        "game's code to play it (ray::SoundSource Play)." },
                    { "inTheWorld", "In the World", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "",
                        "On: heard from its object's place, louder near and quieter far, from the left or the right as the "
                        "listener turns. Off: heard the same everywhere (music, the game's UI)." },
                    placed({ "nearDistance", "Near", ValueKind::Number, { 1.f }, 0.f, 1000.f, 0.05f, "%.2f m",
                        "Closer than this, it's at its full volume. Drawn as the inner sphere when selected." }),
                    placed({ "farDistance", "Far", ValueKind::Number, { 40.f }, 0.1f, 10000.f, 0.1f, "%.1f m",
                        "Past this, it can't be heard. Drawn as the outer sphere when selected." }),
                    placed({ "falloff", "Falloff", ValueKind::Choice, { 0.f }, 0.f, 0.f, 0.f, "",
                        "How it gets quieter between Near and Far. Natural: as sound does in the open, dropping quickly near "
                        "the source and slowly far off. Linear: evenly all the way.",
                        "Natural|Linear" }),
                    { "fadeIn", "Fade In", ValueKind::Number, { 0.f }, 0.f, 60.f, 0.01f, "%.2f s",
                        "Seconds it takes to rise to its volume each time it starts (0: at once)." },
                    { "fadeOut", "Fade Out", ValueKind::Number, { 0.f }, 0.f, 60.f, 0.01f, "%.2f s",
                        "Seconds it takes to fall silent when stopped, switched off or removed (0: at once). A sound that "
                        "simply reaches its end isn't faded." },
                },
                &SetSoundSource,
                [](flecs::entity entity) { entity.remove<SoundSource>(); },
                [](flecs::entity entity) { return entity.owns<SoundSource>(); },
            };
        }();
        return type;
    }

    const ValueType& SoundListenerType()
    {
        static const ValueType type = {
            "SoundListener",
            "Sound Listener",
            {
                { "enabled", "Enabled", ValueKind::Toggle, { 1.f }, 0.f, 1.f, 0.f, "",
                    "The ears: placed sounds are heard from here, facing where this object faces, instead of from the camera. "
                    "For a game whose camera is away from the player (third person, top down): put it on the character. The "
                    "first one that is on counts; with none, the camera listens." },
            },
            &SetSoundListener,
            [](flecs::entity entity) { entity.remove<SoundListener>(); },
            [](flecs::entity entity) { return entity.owns<SoundListener>(); },
        };
        return type;
    }

    float SoundDistanceGain(float distance, float nearDistance, float farDistance, SoundFalloff falloff)
    {
        nearDistance = std::max(nearDistance, 0.f);
        farDistance = std::max(farDistance, nearDistance + 0.01f);
        if (!(distance > nearDistance))
            return 1.f;
        if (distance >= farDistance)
            return 0.f;
        if (falloff == SoundFalloff::Linear)
            return 1.f - (distance - nearDistance) / (farDistance - nearDistance);
        // Natural: as 1 / distance (6 dB quieter each time the distance doubles), shifted down so it
        // reaches silence at Far instead of fading for ever. (Near 0: as Near 1 cm.)
        const float n = std::max(nearDistance, 0.01f);
        const float atFar = n / farDistance;
        return std::clamp((n / distance - atFar) / (1.f - atFar), 0.f, 1.f);
    }
}
