// RayEngine - a game's graphics settings.
// Copyright (c) 2026 RayEngine contributors.

#include "project/GameGraphics.h"

#include <algorithm>
#include <iterator>
#include <memory>

namespace ray
{
    namespace
    {
        const char* const kResolutions[] = { "Native", "Quality", "Balanced", "Performance" };
        const char* const kFogQualities[] = { "Low", "Medium", "High", "Ultra" };
        const char* const kTextureQualities[] = { "Full", "Half", "Quarter" };

        template <size_t N> bool Named(const Json::Value& value, const char* const (&names)[N], uint32_t& out)
        {
            if (!value.isString())
                return false;
            for (uint32_t i = 0; i < N; ++i)
                if (value.asString() == names[i])
                {
                    out = i;
                    return true;
                }
            return false;
        }
    }

    GameGraphics PhotoGraphics(const GameGraphics& now)
    {
        GameGraphics g = now;
        g.resolution = 0;
        g.resolutionScale = 100;
        g.bounces = 4;
        g.lightPicking = kLightSamplesMost;
        g.fogQuality = 3;
        g.textureQuality = 0;
        return g.Clamped();
    }

    GameGraphics GameGraphics::Clamped() const
    {
        GameGraphics c = *this;
        if (c.display != Display::Fullscreen && c.display != Display::Windowed)
            c.display = Display::Fullscreen;
        c.resolution = std::min(c.resolution, 3u);
        c.resolutionScale = std::clamp(c.resolutionScale, 50u, 100u);
        c.bounces = std::min(c.bounces, 4u);
        c.lightPicking = ClampedLightSamples(c.lightPicking);
        c.fogQuality = std::min(c.fogQuality, 3u);
        c.textureQuality = std::min(c.textureQuality, 2u);
        return c;
    }

    Json::Value GraphicsToJson(const GameGraphics& settings)
    {
        const GameGraphics s = settings.Clamped();
        Json::Value json(Json::objectValue);
        json["display"] = s.display == GameGraphics::Display::Windowed ? "Windowed" : "Fullscreen";
        json["vsync"] = s.vsync;
        json["resolution"] = kResolutions[s.resolution];
        json["resolutionScale"] = s.resolutionScale;
        json["bounces"] = s.bounces;
        json["lightPicking"] = s.lightPicking;
        json["fogQuality"] = kFogQualities[s.fogQuality];
        json["textureQuality"] = kTextureQualities[s.textureQuality];
        return json;
    }

    void GraphicsFromJson(const Json::Value& json, GameGraphics& settings)
    {
        if (!json.isObject())
            return;
        if (json["display"].isString())
            settings.display = json["display"].asString() == "Windowed" ? GameGraphics::Display::Windowed : GameGraphics::Display::Fullscreen;
        if (json["vsync"].isBool())
            settings.vsync = json["vsync"].asBool();
        Named(json["resolution"], kResolutions, settings.resolution);
        if (json["resolutionScale"].isIntegral())
            settings.resolutionScale = uint32_t(std::clamp(json["resolutionScale"].asInt(), 50, 100));
        if (json["bounces"].isIntegral())
            settings.bounces = uint32_t(std::clamp(json["bounces"].asInt(), 0, 4));
        if (json["lightPicking"].isIntegral())
            settings.lightPicking = ClampedLightSamples(uint32_t(std::max(json["lightPicking"].asInt(), 0)));
        Named(json["fogQuality"], kFogQualities, settings.fogQuality);
        Named(json["textureQuality"], kTextureQualities, settings.textureQuality);
        // (A "smokeDetail" from before 2026-11-02 is left: the smoke is always at its finest now.)
    }

    std::string FormatGraphicsFile(const GameGraphics& settings)
    {
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "  ";
        return Json::writeString(builder, GraphicsToJson(settings)) + "\n";
    }

    bool ParseGraphicsFile(const std::string& text, GameGraphics& settings)
    {
        Json::Value json;
        std::string error;
        Json::CharReaderBuilder builder;
        std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
        if (!reader->parse(text.data(), text.data() + text.size(), &json, &error) || !json.isObject())
            return false;
        GraphicsFromJson(json, settings);
        return true;
    }
}
