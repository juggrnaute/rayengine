// RayEngine - game project folders.
// Copyright (c) 2026 RayEngine contributors.

#include "project/Project.h"
#include "project/AssetMeta.h"
#include "project/ContentFiles.h"
#include "Version.h"

#include <algorithm>
#include <json/json.h>
#include <memory>
#include <system_error>

namespace fs = std::filesystem;

namespace ray
{
    std::optional<Project> Project::Open(const fs::path& folder, std::string& error)
    {
        std::error_code ec;
        const fs::path root = fs::weakly_canonical(fs::absolute(folder, ec), ec);
        const fs::path projectFile = root / kProjectFileName;

        std::string text;
        if (!ContentFiles::Exists(projectFile) || !ReadTextFile(projectFile, text))
        {
            error = "'" + ToUtf8(root) + "' is not a RayEngine project (no " + kProjectFileName
                + "). Make one with --new-project.";
            return std::nullopt;
        }

        Json::Value json;
        std::string parseError;
        Json::CharReaderBuilder builder;
        std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
        if (!reader->parse(text.data(), text.data() + text.size(), &json, &parseError) || !json.isObject())
        {
            error = ToUtf8(projectFile) + " is not valid JSON: " + parseError;
            return std::nullopt;
        }
        const int version = json["version"].isInt() ? json["version"].asInt() : 0;
        if (version < 1 || version > kProjectVersion)
        {
            error = ToUtf8(projectFile) + " has version " + std::to_string(version)
                + "; this engine reads version " + std::to_string(kProjectVersion) + ".";
            return std::nullopt;
        }

        Project project;
        project.m_root = root;
        project.m_name = json["name"].isString() ? json["name"].asString() : ToUtf8(root.filename());
        project.m_fileText = text;
        auto guids = [&](const char* key, std::vector<Guid>& out) {
            if (json[key].isArray())
                for (const Json::Value& item : json[key])
                    if (const std::optional<Guid> guid = item.isString() ? Guid::Parse(item.asString()) : std::nullopt)
                        out.push_back(*guid);
        };
        guids("scenes", project.m_gameScenes);
        guids("alwaysLoaded", project.m_alwaysLoaded);
        if (json["gameName"].isString())
            project.m_gameName = json["gameName"].asString();
        if (json["gameIcon"].isString())
            project.m_gameIcon = Guid::Parse(json["gameIcon"].asString()).value_or(Guid());
        project.m_creditsAttributionOnly = json["credits"].isString() && json["credits"].asString() == "attribution";
        project.m_pluginSplashLine = !json["pluginSplashLine"].isBool() || json["pluginSplashLine"].asBool();
        GraphicsFromJson(json["graphics"], project.m_graphics);
        AudioFromJson(json["audio"], project.m_audio);
        project.m_frontPlusZ = json["front"].isString() && json["front"].asString() == "+Z";
        project.m_navigation = json["navigation"].isBool() && json["navigation"].asBool();
        if (json["navigationAgents"].isArray())
            for (const Json::Value& agent : json["navigationAgents"])
            {
                if (!agent.isObject())
                    continue;
                NavAgentType type;
                auto number = [&](const char* key, float& value, float lo, float hi) {
                    if (agent[key].isNumeric())
                        value = std::clamp(agent[key].asFloat(), lo, hi);
                };
                if (agent["name"].isString() && !agent["name"].asString().empty())
                    type.name = agent["name"].asString();
                number("radius", type.radius, 0.05f, 10.f);
                number("height", type.height, 0.1f, 20.f);
                number("stepHeight", type.stepHeight, 0.f, 5.f);
                number("maxSlope", type.maxSlope, 0.f, 89.f);
                number("maxWaterDepth", type.maxWaterDepth, 0.f, 100.f);
                project.m_navAgents.push_back(type);
            }

        // Assets/ is required content; Cache/ is derived and may be missing (fresh git clone).
        if (!ContentFiles::IsFolder(project.AssetsFolder()))
        {
            error = "Project '" + project.m_name + "' has no " + kAssetsFolderName + " folder at "
                + ToUtf8(project.AssetsFolder()) + ".";
            return std::nullopt;
        }
        if (!ContentFiles::InPack(project.CacheFolder()))   // (a built game's is in its pack, read-only)
            fs::create_directories(project.CacheFolder(), ec);
        return project;
    }

    std::optional<Project> Project::Create(const fs::path& folder, std::string& error)
    {
        std::error_code ec;
        const fs::path root = fs::weakly_canonical(fs::absolute(folder, ec), ec);
        if (fs::exists(root / kProjectFileName, ec))
        {
            error = "'" + ToUtf8(root) + "' is already a project. Open it with --project.";
            return std::nullopt;
        }
        if (fs::exists(root, ec) && (!fs::is_directory(root, ec) || !fs::is_empty(root, ec)))
        {
            error = "'" + ToUtf8(root) + "' already has files in it. New projects go in an empty or new folder.";
            return std::nullopt;
        }

        fs::create_directories(root / kAssetsFolderName, ec);
        if (!ec)
            fs::create_directories(root / kCacheFolderName, ec);
        if (ec)
        {
            error = "Couldn't create folders in '" + ToUtf8(root) + "': " + ec.message();
            return std::nullopt;
        }

        Json::Value json(Json::objectValue);
        json["version"] = kProjectVersion;
        json["savedWith"] = EngineVersionNumber();
        json["name"] = ToUtf8(root.filename());
        json["front"] = "+Z";   // (decision 0017: made so, nothing to turn)
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "  ";

        const bool written = WriteTextFile(root / kProjectFileName, Json::writeString(builder, json) + "\n")
            && WriteTextFile(root / ".gitignore",
                "# Derived data, rebuilt by the engine from Assets/\n/Cache/\n"
                "# Personal editor settings (panel layout): not committed\n/UserSettings/\n");
        if (!written)
        {
            error = "Couldn't write the project files in '" + ToUtf8(root) + "'.";
            return std::nullopt;
        }
        return Open(root, error);
    }

    bool Project::Save(std::string& error)
    {
        Json::Value json(Json::objectValue);
        {
            Json::CharReaderBuilder builder;
            std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
            std::string parseError;
            Json::Value read;
            if (reader->parse(m_fileText.data(), m_fileText.data() + m_fileText.size(), &read, &parseError) && read.isObject())
                json = read;
        }
        json["version"] = kProjectVersion;
        // The engine that last saved it (Version.h), for a later engine to know what made a file.
        // Nothing reads it yet: recorded now because it can't be added to old files afterwards.
        json["savedWith"] = EngineVersionNumber();
        json["name"] = m_name;
        auto list = [](const std::vector<Guid>& guids) {
            Json::Value out(Json::arrayValue);
            for (const Guid& guid : guids)
                out.append(guid.ToString());
            return out;
        };
        json["scenes"] = list(m_gameScenes);
        if (!m_alwaysLoaded.empty() || json.isMember("alwaysLoaded"))
            json["alwaysLoaded"] = list(m_alwaysLoaded);
        if (!m_gameName.empty())
            json["gameName"] = m_gameName;
        else
            json.removeMember("gameName");
        if (!m_gameIcon.IsNull())
            json["gameIcon"] = m_gameIcon.ToString();
        else
            json.removeMember("gameIcon");
        if (m_creditsAttributionOnly)
            json["credits"] = "attribution";
        else
            json.removeMember("credits");
        if (!m_pluginSplashLine)
            json["pluginSplashLine"] = false;
        else
            json.removeMember("pluginSplashLine");
        if (const Json::Value audio = AudioToJson(m_audio); !audio.empty())
            json["audio"] = audio;
        else
            json.removeMember("audio");
        if (!(m_graphics == GameGraphics()))
            json["graphics"] = GraphicsToJson(m_graphics);
        else
            json.removeMember("graphics");
        if (m_navigation)
            json["navigation"] = true;
        else
            json.removeMember("navigation");
        if (!m_navAgents.empty())
        {
            Json::Value agents(Json::arrayValue);
            for (const NavAgentType& type : m_navAgents)
            {
                Json::Value agent(Json::objectValue);
                agent["name"] = type.name;
                agent["radius"] = type.radius;
                agent["height"] = type.height;
                agent["stepHeight"] = type.stepHeight;
                agent["maxSlope"] = type.maxSlope;
                if (type.maxWaterDepth > 0.f)
                    agent["maxWaterDepth"] = type.maxWaterDepth;
                agents.append(agent);
            }
            json["navigationAgents"] = agents;
        }
        else
            json.removeMember("navigationAgents");
        if (m_frontPlusZ)
            json["front"] = "+Z";
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "  ";
        const std::string text = Json::writeString(builder, json) + "\n";
        if (!WriteTextFile(m_root / kProjectFileName, text))
        {
            error = "Couldn't write " + ToUtf8(m_root / kProjectFileName) + " (is it read-only, or open in another program?)";
            return false;
        }
        m_fileText = text;
        return true;
    }
}
