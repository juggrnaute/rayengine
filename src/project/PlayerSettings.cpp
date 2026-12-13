// RayEngine - a player's own settings (project/PlayerSettings.h).
// Copyright (c) 2026 RayEngine contributors.

#include "project/PlayerSettings.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace ray
{
    std::string FormatPlayerSettings(const PlayerSettings& settings)
    {
        Json::Value json = settings.graphicsChosen ? GraphicsToJson(settings.graphics) : Json::Value(Json::objectValue);
        if (!settings.volumes.empty())
        {
            Json::Value volumes(Json::objectValue);
            for (const auto& [bus, volume] : settings.volumes)
                volumes[bus] = volume;
            json["volumes"] = volumes;
        }
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "  ";
        return Json::writeString(builder, json) + "\n";
    }

    bool ParsePlayerSettings(const std::string& text, PlayerSettings& settings)
    {
        Json::Value json;
        std::string error;
        Json::CharReaderBuilder builder;
        std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
        if (!reader->parse(text.data(), text.data() + text.size(), &json, &error) || !json.isObject())
            return false;
        GraphicsFromJson(json, settings.graphics);
        settings.graphicsChosen |= json.isMember("display") || json.isMember("resolution") || json.isMember("vsync");
        if (json["volumes"].isObject())
            for (const std::string& bus : json["volumes"].getMemberNames())
                if (const Json::Value& v = json["volumes"][bus]; v.isNumeric() && std::isfinite(v.asFloat()))
                    settings.volumes[bus] = std::clamp(v.asFloat(), 0.f, 4.f);
        return true;
    }
}
