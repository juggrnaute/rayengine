// RayEngine - the scene's sounds while the game runs (audio/SoundScene.h).
// Copyright (c) 2026 RayEngine contributors.

#include "audio/SoundScene.h"

#include "scene/Components.h"
#include "scene/SceneWorld.h"
#include "scene/SoundComponents.h"

#include <donut/core/log.h>

#include <algorithm>
#include <cmath>

using namespace donut::math;

namespace ray
{
    float3 SoundEarSpace(const SoundEars& ears, const float3& position)
    {
        const float3 d = position - ears.position;
        return float3(dot(d, ears.right), dot(d, ears.up), -dot(d, ears.forward));
    }

    namespace
    {
        // A Sound Source's object: its place, and whether it's in the game (switched on, in the scene).
        bool Live(SceneWorld& world, flecs::entity entity, const SoundSource& source)
        {
            return source.enabled && source.present && world.InCurrentStage(entity) && SceneWorld::ActiveInHierarchy(entity);
        }

        float3 PlaceOf(flecs::entity entity)
        {
            const WorldTransform* world = entity.try_get<WorldTransform>();
            return world ? world->value.m_translation : float3(0.f);
        }
    }

    int SoundScene::BusOf(SoundSystem& sound, flecs::entity entity, const SoundSource& source)
    {
        if (source.bus != SoundSourceBus::Project)
            return kBusMusic + int(source.bus);
        const int bus = sound.BusOf(source.ownBus);
        if (bus >= kBusCount)
            return bus;
        if (m_warnedBuses.insert(source.ownBus).second)
            donut::log::warning("Sound Source on %s: the project has no bus \"%s\" of its own (Build Settings > Audio); it plays on Effects.",
                entity.name().c_str(), source.ownBus.c_str());
        return kBusEffects;
    }

    float SoundScene::Random01()
    {
        m_random = m_random * 1664525u + 1013904223u;
        return float(m_random >> 8) / 16777216.f;
    }

    void SoundScene::Begin()
    {
        m_running = true;
        m_voices.clear();
        m_seenOn.clear();
        m_asked.clear();
        m_placed.clear();
    }

    void SoundScene::End(SoundSystem& sound)
    {
        for (const auto& [entity, voice] : m_voices)
            sound.Stop(voice.sound);
        for (const Placed& placed : m_placed)
            sound.Stop(placed.sound);
        StopMusic(sound, 0.f);
        m_voices.clear();
        m_seenOn.clear();
        m_asked.clear();
        m_placed.clear();
        m_warnedBuses.clear();
        // (What the game did to the buses goes with it: the next Play starts as the first did.)
        sound.ResetBuses();
        m_running = false;
    }

    void SoundScene::Start(SoundSystem& sound, flecs::entity entity, const SoundSource& source, float fade, const Reader& read)
    {
        if (source.sound.IsNull())
            return;
        std::string error;
        const SoundDataRef bytes = read ? read(source.sound, error) : nullptr;
        if (!bytes)
        {
            donut::log::warning("Sound Source on %s: %s.", entity.name().c_str(), error.c_str());
            return;
        }
        Voice voice;
        voice.asset = source.sound;
        voice.bus = BusOf(sound, entity, source);
        // (Pitch Variation: up or down by up to that share of an octave.)
        voice.pitchScale = std::exp2((Random01() * 2.f - 1.f) * std::clamp(source.pitchVariation, 0.f, 1.f));
        SoundStart start;
        start.volume = 0.f;   // (set below, for its distance, before it's heard)
        start.pitch = source.pitch * voice.pitchScale;
        start.loop = source.loop;
        start.placed = source.inTheWorld;
        start.fadeIn = fade >= 0.f ? fade : source.fadeIn;
        start.bus = voice.bus;
        const float3 at = SoundEarSpace(m_ears, PlaceOf(entity));
        start.position[0] = at.x;
        start.position[1] = at.y;
        start.position[2] = at.z;
        start.volume = source.volume * (source.inTheWorld ? SoundDistanceGain(length(at), source.nearDistance, source.farDistance, source.falloff) : 1.f);
        voice.sound = sound.Play(bytes, start, error);
        if (!voice.sound)
        {
            donut::log::warning("Sound Source on %s: %s.", entity.name().c_str(), error.c_str());
            return;
        }
        m_voices[entity.id()] = voice;
    }

    void SoundScene::Update(SoundSystem& sound, SceneWorld& world, const SoundEars& camera, const Reader& read)
    {
        if (!m_running)
            return;
        // The ears: the first Sound Listener that is on (the lowest entity, so the choice holds still), else the camera.
        m_ears = camera;
        flecs::entity_t listener = 0;
        world.World().each([&](flecs::entity entity, const SoundListener& l) {
            if (!l.enabled || !l.present || !world.InCurrentStage(entity) || !SceneWorld::ActiveInHierarchy(entity))
                return;
            if (listener != 0 && entity.id() > listener)
                return;
            const WorldTransform* t = entity.try_get<WorldTransform>();
            if (!t)
                return;
            listener = entity.id();
            m_ears.position = t->value.m_translation;
            m_ears.forward = normalize(t->value.transformVector(float3(0.f, 0.f, 1.f)));
            m_ears.up = normalize(t->value.transformVector(float3(0.f, 1.f, 0.f)));
            m_ears.right = normalize(cross(m_ears.forward, m_ears.up));
        });

        // Every Sound Source: started when it comes on (Play on Start) or code asks, stopped when it
        // goes, its volume, pitch and place kept up with.
        std::unordered_set<flecs::entity_t> on;
        world.World().each([&](flecs::entity entity, const SoundSource& source) {
            if (!Live(world, entity, source))
                return;
            const flecs::entity_t id = entity.id();
            on.insert(id);
            auto voice = m_voices.find(id);
            // A sound that ended by itself is let go (it can be played again).
            if (voice != m_voices.end() && !sound.IsPlaying(voice->second.sound))
            {
                m_voices.erase(voice);
                voice = m_voices.end();
            }
            const auto asked = m_asked.find(id);
            const bool cameOn = !m_seenOn.count(id);
            // Played again while it plays: from the start (the one playing cut short).
            if (asked != m_asked.end() && voice != m_voices.end())
            {
                sound.Stop(voice->second.sound);
                m_voices.erase(voice);
                voice = m_voices.end();
            }
            if (voice == m_voices.end() && (asked != m_asked.end() || (cameOn && source.playOnStart)))
            {
                Start(sound, entity, source, asked != m_asked.end() ? asked->second : -1.f, read);
                voice = m_voices.find(id);
            }
            if (asked != m_asked.end())
                m_asked.erase(asked);
            if (voice == m_voices.end())
                return;
            // A different sound (or bus) picked while it plays: the new one from the start.
            if (voice->second.asset != source.sound || voice->second.bus != BusOf(sound, entity, source))
            {
                sound.Stop(voice->second.sound);
                m_voices.erase(voice);
                Start(sound, entity, source, 0.f, read);
                voice = m_voices.find(id);
                if (voice == m_voices.end())
                    return;
            }
            const uint32_t s = voice->second.sound;
            float gain = 1.f;
            if (source.inTheWorld)
            {
                const float3 at = SoundEarSpace(m_ears, PlaceOf(entity));
                const float p[3] = { at.x, at.y, at.z };
                sound.SetPosition(s, p);
                gain = SoundDistanceGain(length(at), source.nearDistance, source.farDistance, source.falloff);
            }
            sound.SetVolume(s, source.volume * gain);
            sound.SetPitch(s, source.pitch * voice->second.pitchScale);
        });
        // Gone, switched off, or out of the scene: stopped, fading out over its Fade Out.
        for (auto it = m_voices.begin(); it != m_voices.end();)
        {
            if (on.count(it->first))
            {
                ++it;
                continue;
            }
            const flecs::entity entity(world.World(), it->first);
            const SoundSource* source = entity.is_alive() ? entity.try_get<SoundSource>() : nullptr;
            sound.Stop(it->second.sound, source ? source->fadeOut : 0.f);
            it = m_voices.erase(it);
        }
        m_seenOn = std::move(on);
        // Played from code at a place: they stay there as the ears move; let go once ended.
        for (auto it = m_placed.begin(); it != m_placed.end();)
        {
            if (!sound.IsPlaying(it->sound))
            {
                it = m_placed.erase(it);
                continue;
            }
            const float3 at = SoundEarSpace(m_ears, it->position);
            const float p[3] = { at.x, at.y, at.z };
            sound.SetPosition(it->sound, p);
            sound.SetVolume(it->sound, it->volume * SoundDistanceGain(length(at), it->nearDistance, it->farDistance, SoundFalloff::Natural));
            ++it;
        }
    }

    void SoundScene::PlaySource(flecs::entity entity, float fade)
    {
        if (m_running && entity)
            m_asked[entity.id()] = fade;   // (started at the next Update, where its place is known)
    }

    void SoundScene::StopSource(SoundSystem& sound, flecs::entity entity, float fade)
    {
        if (!entity)
            return;
        m_asked.erase(entity.id());
        const auto voice = m_voices.find(entity.id());
        if (voice == m_voices.end())
            return;
        const SoundSource* source = entity.try_get<SoundSource>();
        sound.Stop(voice->second.sound, fade >= 0.f ? fade : source ? source->fadeOut : 0.f);
        m_voices.erase(voice);
    }

    void SoundScene::FadeSource(SoundSystem& sound, flecs::entity entity, float volume, float seconds)
    {
        if (!entity)
            return;
        if (const auto voice = m_voices.find(entity.id()); voice != m_voices.end())
            sound.FadeTo(voice->second.sound, std::max(volume, 0.f), seconds);
    }

    bool SoundScene::SourcePlaying(const SoundSystem& sound, flecs::entity entity) const
    {
        if (!entity)
            return false;
        if (m_asked.count(entity.id()))
            return true;   // (asked to play this frame: starting)
        const auto voice = m_voices.find(entity.id());
        return voice != m_voices.end() && sound.IsPlaying(voice->second.sound);
    }

    uint32_t SoundScene::PlayAt(SoundSystem& sound, const SoundDataRef& bytes, const float3& position,
        float volume, float nearDistance, float farDistance, std::string& error, int bus)
    {
        if (!m_running)
        {
            error = "the game isn't running";
            return 0;
        }
        Placed placed;
        placed.position = position;
        placed.volume = std::max(volume, 0.f);
        placed.nearDistance = std::max(nearDistance, 0.f);
        placed.farDistance = std::max(farDistance, placed.nearDistance + 0.01f);
        SoundStart start;
        start.placed = true;
        start.bus = bus;
        const float3 at = SoundEarSpace(m_ears, position);
        start.position[0] = at.x;
        start.position[1] = at.y;
        start.position[2] = at.z;
        start.volume = placed.volume * SoundDistanceGain(length(at), placed.nearDistance, placed.farDistance, SoundFalloff::Natural);
        placed.sound = sound.Play(bytes, start, error);
        if (placed.sound)
            m_placed.push_back(placed);
        return placed.sound;
    }

    uint32_t SoundScene::PlayMusic(SoundSystem& sound, const SoundDataRef& bytes, const Guid& asset, float fade,
        std::string& error)
    {
        if (!m_running)
        {
            error = "the game isn't running";
            return 0;
        }
        if (m_music.sound && m_music.asset == asset && sound.IsPlaying(m_music.sound))
            return m_music.sound;   // (already the music)
        const float seconds = fade >= 0.f ? fade : m_musicCrossfade;
        StopMusic(sound, seconds);
        SoundStart start;
        start.bus = kBusMusic;
        start.loop = true;
        start.fadeIn = seconds;
        m_music.sound = sound.Play(bytes, start, error);
        m_music.asset = m_music.sound ? asset : Guid();
        return m_music.sound;
    }

    void SoundScene::StopMusic(SoundSystem& sound, float fade)
    {
        if (m_music.sound)
            sound.Stop(m_music.sound, fade >= 0.f ? fade : m_musicCrossfade);
        m_music = {};
    }
}
