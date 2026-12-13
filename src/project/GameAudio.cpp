// RayEngine - a game's mixing (project/GameAudio.h).
// Copyright (c) 2026 RayEngine contributors.

#include "project/GameAudio.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace ray
{
    const char* const kEngineBusNames[6] = { "Master", "Music", "Ambience", "Effects", "Voice", "UI" };

    namespace
    {
        bool EngineBus(const std::string& name)
        {
            return std::find(std::begin(kEngineBusNames), std::end(kEngineBusNames), name) != std::end(kEngineBusNames);
        }

        float Finite(float value, float fallback) { return std::isfinite(value) ? value : fallback; }

        BusMixing ClampedMixing(BusMixing m)
        {
            const BusMixing d;
            m.volume = std::clamp(Finite(m.volume, d.volume), 0.f, 1.f);
            m.loudness = std::clamp(Finite(m.loudness, d.loudness), -40.f, -6.f);
            m.threshold = std::clamp(Finite(m.threshold, d.threshold), -60.f, 0.f);
            m.ratio = std::clamp(Finite(m.ratio, d.ratio), 1.f, 20.f);
            m.attack = std::clamp(Finite(m.attack, d.attack), 0.1f, 500.f);
            m.release = std::clamp(Finite(m.release, d.release), 5.f, 5000.f);
            m.makeup = std::clamp(Finite(m.makeup, d.makeup), 0.f, 24.f);
            m.duckTo = std::clamp(Finite(m.duckTo, d.duckTo), -60.f, 0.f);
            m.duckAttack = std::clamp(Finite(m.duckAttack, d.duckAttack), 0.f, 10.f);
            m.duckRelease = std::clamp(Finite(m.duckRelease, d.duckRelease), 0.f, 10.f);
            return m;
        }

        Json::Value MixingToJson(const BusMixing& m)
        {
            const BusMixing d;
            Json::Value json(Json::objectValue);
            if (m.volume != d.volume)
                json["volume"] = m.volume;
            if (m.loudness != d.loudness)
                json["loudness"] = m.loudness;
            if (m.compress != d.compress || m.threshold != d.threshold || m.ratio != d.ratio || m.attack != d.attack || m.release != d.release
                || m.makeup != d.makeup)
            {
                json["compress"] = m.compress;
                json["threshold"] = m.threshold;
                json["ratio"] = m.ratio;
                json["attack"] = m.attack;
                json["release"] = m.release;
                json["makeup"] = m.makeup;
            }
            if (!m.duckedBy.empty())
            {
                json["duckedBy"] = m.duckedBy;
                json["duckTo"] = m.duckTo;
                json["duckAttack"] = m.duckAttack;
                json["duckRelease"] = m.duckRelease;
            }
            return json;
        }

        void MixingFromJson(const Json::Value& json, BusMixing& m)
        {
            if (!json.isObject())
                return;
            auto number = [&](const char* key, float& out) {
                if (json[key].isNumeric())
                    out = json[key].asFloat();
            };
            number("volume", m.volume);
            number("loudness", m.loudness);
            if (json["compress"].isBool())
                m.compress = json["compress"].asBool();
            number("threshold", m.threshold);
            number("ratio", m.ratio);
            number("attack", m.attack);
            number("release", m.release);
            number("makeup", m.makeup);
            if (json["duckedBy"].isString())
                m.duckedBy = json["duckedBy"].asString();
            number("duckTo", m.duckTo);
            number("duckAttack", m.duckAttack);
            number("duckRelease", m.duckRelease);
        }
    }

    GameAudio GameAudio::Clamped() const
    {
        GameAudio c = *this;
        // The project's own: named, each name once and none of the six's, feeding one of the six.
        std::set<std::string> taken(std::begin(kEngineBusNames), std::end(kEngineBusNames));
        std::vector<OwnBus> own;
        for (OwnBus bus : c.own)
        {
            if (bus.name.empty() || !taken.insert(bus.name).second)
                continue;
            if (!EngineBus(bus.feeds))
                bus.feeds = "Effects";
            own.push_back(std::move(bus));
        }
        c.own = std::move(own);
        const std::vector<std::string> names = c.BusNames();
        auto fix = [&](BusMixing& m, const std::string& self) {
            m = ClampedMixing(m);
            if (!m.duckedBy.empty() && (m.duckedBy == self || std::find(names.begin(), names.end(), m.duckedBy) == names.end()))
                m.duckedBy.clear();
        };
        for (int i = 0; i < 6; ++i)
            fix(c.buses[i], kEngineBusNames[i]);
        for (OwnBus& bus : c.own)
            fix(bus.mixing, bus.name);
        c.limiterCeiling = std::clamp(Finite(c.limiterCeiling, -1.f), -24.f, 0.f);
        c.musicCrossfade = std::clamp(Finite(c.musicCrossfade, 1.f), 0.f, 30.f);
        c.compressionQuality = std::clamp(c.compressionQuality, 0, 10);
        return c;
    }

    std::vector<std::string> GameAudio::BusNames() const
    {
        std::vector<std::string> names(std::begin(kEngineBusNames), std::end(kEngineBusNames));
        for (const OwnBus& bus : own)
            names.push_back(bus.name);
        return names;
    }

    Json::Value AudioToJson(const GameAudio& settings)
    {
        const GameAudio s = settings.Clamped();
        const GameAudio d;
        Json::Value json(Json::objectValue);
        Json::Value buses(Json::objectValue);
        for (int i = 0; i < 6; ++i)
            if (!(s.buses[i] == d.buses[i]))
                buses[kEngineBusNames[i]] = MixingToJson(s.buses[i]);
        if (!buses.empty())
            json["buses"] = buses;
        if (!s.own.empty())
        {
            Json::Value own(Json::arrayValue);
            for (const OwnBus& bus : s.own)
            {
                Json::Value entry = MixingToJson(bus.mixing);
                entry["name"] = bus.name;
                entry["feeds"] = bus.feeds;
                own.append(entry);
            }
            json["ownBuses"] = own;
        }
        if (s.limiter != d.limiter)
            json["limiter"] = s.limiter;
        if (s.limiterCeiling != d.limiterCeiling)
            json["limiterCeiling"] = s.limiterCeiling;
        if (s.musicCrossfade != d.musicCrossfade)
            json["musicCrossfade"] = s.musicCrossfade;
        if (s.compressionQuality != d.compressionQuality)
            json["compressionQuality"] = s.compressionQuality;
        return json;
    }

    void AudioFromJson(const Json::Value& json, GameAudio& settings)
    {
        if (!json.isObject())
            return;
        if (json["buses"].isObject())
            for (int i = 0; i < 6; ++i)
                MixingFromJson(json["buses"][kEngineBusNames[i]], settings.buses[i]);
        if (json["ownBuses"].isArray())
        {
            settings.own.clear();
            for (const Json::Value& entry : json["ownBuses"])
            {
                if (!entry.isObject() || !entry["name"].isString())
                    continue;
                OwnBus bus;
                bus.name = entry["name"].asString();
                if (entry["feeds"].isString())
                    bus.feeds = entry["feeds"].asString();
                MixingFromJson(entry, bus.mixing);
                settings.own.push_back(std::move(bus));
            }
        }
        if (json["limiter"].isBool())
            settings.limiter = json["limiter"].asBool();
        if (json["limiterCeiling"].isNumeric())
            settings.limiterCeiling = json["limiterCeiling"].asFloat();
        if (json["musicCrossfade"].isNumeric())
            settings.musicCrossfade = json["musicCrossfade"].asFloat();
        if (json["compressionQuality"].isNumeric())
            settings.compressionQuality = json["compressionQuality"].asInt();
        settings = settings.Clamped();
    }
}
