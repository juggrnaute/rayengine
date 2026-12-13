// RayEngine - asset sidecar files.
// Copyright (c) 2026 RayEngine contributors.

#include "project/AssetMeta.h"
#include "project/ContentFiles.h"

#include <json/json.h>
#include <algorithm>
#include <fstream>
#include <memory>
#include <sstream>
#include <optional>
#include <system_error>

namespace fs = std::filesystem;

namespace ray
{
    fs::path MetaPathFor(const fs::path& assetPath)
    {
        fs::path meta = assetPath;
        meta += kMetaExtension;
        return meta;
    }

    std::string ToUtf8(const fs::path& path)
    {
        const std::u8string text = path.generic_u8string();
        return std::string(text.begin(), text.end());
    }

    fs::path FromUtf8(const std::string& text)
    {
        return fs::path(std::u8string(text.begin(), text.end()));
    }

    bool ReadTextFile(const fs::path& path, std::string& text)
    {
        return ContentFiles::ReadText(path, text);   // (a built game's files come from its pack)
    }

    bool WriteTextFile(const fs::path& path, const std::string& text)
    {
        if (ContentFiles::InPack(path))
            return false;   // (a built game is read-only)
        fs::path temp = path;
        temp += ".tmp";
        {
            std::ofstream file(temp, std::ios::binary | std::ios::trunc);
            if (!file)
                return false;
            file << text;
            if (!file.flush())
                return false;
        }
        std::error_code ec;
        fs::rename(temp, path, ec);
        if (ec)
        {
            fs::remove(temp, ec);
            return false;
        }
        return true;
    }

    static bool ParseJson(const std::string& text, Json::Value& root, std::string& error)
    {
        Json::CharReaderBuilder builder;
        std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
        return reader->parse(text.data(), text.data() + text.size(), &root, &error);
    }

    static std::string FormatJson(const Json::Value& root)
    {
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "  ";
        return Json::writeString(builder, root) + "\n";
    }

    namespace
    {
        // The file's first characters, after any byte-order mark and blank space.
        std::string FileStart(const fs::path& path, size_t count)
        {
            std::ifstream in(path, std::ios::binary);
            std::string head(256, '\0');
            in.read(head.data(), std::streamsize(head.size()));
            head.resize(size_t(in.gcount()));
            if (head.rfind("\xEF\xBB\xBF", 0) == 0)
                head.erase(0, 3);
            const size_t first = head.find_first_not_of(" \t\r\n");
            return first == std::string::npos ? std::string() : head.substr(first, count);
        }
    }

    bool IsOtherEngineSidecar(const fs::path& metaPath)
    {
        return FileStart(metaPath, 18) == "fileFormatVersion:";
    }

    bool SetAsideOtherEngineSidecar(const fs::path& metaPath, std::string& error)
    {
        fs::path aside = metaPath;
        aside += kSetAsideSidecarSuffix;
        std::error_code ec;
        fs::rename(metaPath, aside, ec);
        if (ec)
            error = ec.message();
        return !ec;
    }

    bool IsOtherEngineFile(const fs::path& path)
    {
        return FileStart(path, 5) == "%YAML";
    }

    MetaReadResult ReadMetaGuid(const fs::path& metaPath, Guid& guid, std::string& error)
    {
        std::error_code ec;
        if (!fs::exists(metaPath, ec))
            return MetaReadResult::Missing;

        std::string text;
        if (!ReadTextFile(metaPath, text))
        {
            error = "couldn't read the file";
            return MetaReadResult::Invalid;
        }

        Json::Value root;
        std::string parseError;
        if (!ParseJson(text, root, parseError) || !root.isObject())
        {
            error = "not valid JSON (an unresolved git merge conflict?)";
            return MetaReadResult::Invalid;
        }
        if (root.isMember("version") && root["version"].isInt() && root["version"].asInt() > kMetaVersion)
        {
            error = "made by a newer engine version (" + std::to_string(root["version"].asInt()) + ")";
            return MetaReadResult::Invalid;
        }
        const std::optional<Guid> parsed = root["guid"].isString() ? Guid::Parse(root["guid"].asString()) : std::nullopt;
        if (!parsed || parsed->IsNull())
        {
            error = "no valid \"guid\" (expected 32 hex characters)";
            return MetaReadResult::Invalid;
        }
        guid = *parsed;
        return MetaReadResult::Ok;
    }

    bool WriteMetaGuid(const fs::path& metaPath, const Guid& guid, std::string& error)
    {
        Json::Value root(Json::objectValue);
        std::string existing;
        if (ReadTextFile(metaPath, existing))
        {
            Json::Value parsed;
            std::string parseError;
            if (ParseJson(existing, parsed, parseError) && parsed.isObject())
                root = parsed;
        }
        root["version"] = kMetaVersion;
        root["guid"] = guid.ToString();

        if (!WriteTextFile(metaPath, FormatJson(root)))
        {
            error = "couldn't write " + ToUtf8(metaPath);
            return false;
        }
        return true;
    }

    bool ReadMetaMaterials(const fs::path& metaPath, MetaMaterials& materials, std::string& error)
    {
        materials = MetaMaterials();
        std::string text;
        if (!ReadTextFile(metaPath, text))
        {
            error = "couldn't read " + ToUtf8(metaPath.filename());
            return false;
        }
        Json::Value root;
        std::string parseError;
        if (!ParseJson(text, root, parseError) || !root.isObject())
        {
            error = ToUtf8(metaPath.filename()) + " is not valid JSON (an unresolved git merge conflict?)";
            return false;
        }
        const Json::Value& slots = root["materials"];
        if (!slots.isNull() && !slots.isObject())
        {
            error = "\"materials\" in " + ToUtf8(metaPath.filename()) + " should be { \"slot name\": \"material GUID\" }";
            return false;
        }
        for (const std::string& name : slots.getMemberNames())
        {
            const Json::Value& value = slots[name];
            Guid guid;
            if (value.isString() && !value.asString().empty())
            {
                const std::optional<Guid> parsed = Guid::Parse(value.asString());
                if (!parsed)
                {
                    error = "material slot \"" + name + "\" in " + ToUtf8(metaPath.filename())
                        + " should hold a material's GUID (32 hex characters from its .meta file) or \"\"";
                    return false;
                }
                guid = *parsed;
            }
            else if (!value.isNull() && !(value.isString()))
            {
                error = "material slot \"" + name + "\" in " + ToUtf8(metaPath.filename()) + " should be a GUID or \"\"";
                return false;
            }
            materials.slots[name] = guid;
        }
        return true;
    }

    bool WriteMetaMaterials(const fs::path& metaPath, const MetaMaterials& materials, bool& changed, std::string& error)
    {
        changed = false;
        MetaMaterials current;
        std::string readError;
        if (ReadMetaMaterials(metaPath, current, readError) && current == materials)
            return true;

        std::string text;
        Json::Value root(Json::objectValue);
        if (ReadTextFile(metaPath, text))
        {
            Json::Value parsed;
            std::string parseError;
            if (!ParseJson(text, parsed, parseError) || !parsed.isObject())
            {
                error = ToUtf8(metaPath.filename()) + " is not valid JSON; not overwriting it";
                return false;
            }
            root = parsed;
        }
        Json::Value slots(Json::objectValue);
        for (const auto& [name, guid] : materials.slots)
            slots[name] = guid.IsNull() ? std::string() : guid.ToString();
        root["materials"] = slots;
        if (!WriteTextFile(metaPath, FormatJson(root)))
        {
            error = "couldn't write " + ToUtf8(metaPath);
            return false;
        }
        changed = true;
        return true;
    }

    namespace
    {
        // A sidecar's { "name": "GUID" } map under `key` ("clips", "objects").
        bool ReadNamedGuids(const fs::path& metaPath, const char* key, std::map<std::string, Guid>& out, std::string& error)
        {
            out.clear();
            std::string text;
            if (!ReadTextFile(metaPath, text))
            {
                error = "couldn't read " + ToUtf8(metaPath.filename());
                return false;
            }
            Json::Value root;
            std::string parseError;
            if (!ParseJson(text, root, parseError) || !root.isObject())
            {
                error = ToUtf8(metaPath.filename()) + " is not valid JSON (an unresolved git merge conflict?)";
                return false;
            }
            const Json::Value& listed = root[key];
            if (!listed.isNull() && !listed.isObject())
            {
                error = std::string("\"") + key + "\" in " + ToUtf8(metaPath.filename()) + " should be { \"name\": \"GUID\" }";
                return false;
            }
            for (const std::string& name : listed.getMemberNames())
                if (const std::optional<Guid> guid = listed[name].isString() ? Guid::Parse(listed[name].asString()) : std::nullopt)
                    out[name] = *guid;
            return true;
        }

        bool WriteNamedGuids(const fs::path& metaPath, const char* key, const std::map<std::string, Guid>& named, bool& changed,
            std::string& error)
        {
            changed = false;
            std::map<std::string, Guid> current;
            std::string readError;
            if (ReadNamedGuids(metaPath, key, current, readError) && current == named)
                return true;
            std::string text;
            Json::Value root(Json::objectValue);
            if (ReadTextFile(metaPath, text))
            {
                Json::Value parsed;
                std::string parseError;
                if (!ParseJson(text, parsed, parseError) || !parsed.isObject())
                {
                    error = ToUtf8(metaPath.filename()) + " is not valid JSON; not overwriting it";
                    return false;
                }
                root = parsed;
            }
            Json::Value listed(Json::objectValue);
            for (const auto& [name, guid] : named)
                listed[name] = guid.ToString();
            root[key] = listed;
            if (!WriteTextFile(metaPath, FormatJson(root)))
            {
                error = "couldn't write " + ToUtf8(metaPath);
                return false;
            }
            changed = true;
            return true;
        }
    }

    bool ReadMetaObjects(const fs::path& metaPath, MetaObjects& objects, std::string& error)
    {
        return ReadNamedGuids(metaPath, "objects", objects.objects, error);
    }

    bool WriteMetaObjects(const fs::path& metaPath, const MetaObjects& objects, bool& changed, std::string& error)
    {
        return WriteNamedGuids(metaPath, "objects", objects.objects, changed, error);
    }

    bool ReadMetaClips(const fs::path& metaPath, MetaClips& clips, std::string& error)
    {
        clips = MetaClips();
        std::string text;
        if (!ReadTextFile(metaPath, text))
        {
            error = "couldn't read " + ToUtf8(metaPath.filename());
            return false;
        }
        Json::Value root;
        std::string parseError;
        if (!ParseJson(text, root, parseError) || !root.isObject())
        {
            error = ToUtf8(metaPath.filename()) + " is not valid JSON (an unresolved git merge conflict?)";
            return false;
        }
        const Json::Value& listed = root["clips"];
        if (!listed.isNull() && !listed.isObject())
        {
            error = "\"clips\" in " + ToUtf8(metaPath.filename()) + " should be { \"clip name\": \"GUID\" }";
            return false;
        }
        for (const std::string& name : listed.getMemberNames())
            if (const std::optional<Guid> guid = listed[name].isString() ? Guid::Parse(listed[name].asString()) : std::nullopt)
                clips.clips[name] = *guid;
        return true;
    }

    bool WriteMetaClips(const fs::path& metaPath, const MetaClips& clips, bool& changed, std::string& error)
    {
        changed = false;
        MetaClips current;
        std::string readError;
        if (ReadMetaClips(metaPath, current, readError) && current == clips)
            return true;
        std::string text;
        Json::Value root(Json::objectValue);
        if (ReadTextFile(metaPath, text))
        {
            Json::Value parsed;
            std::string parseError;
            if (!ParseJson(text, parsed, parseError) || !parsed.isObject())
            {
                error = ToUtf8(metaPath.filename()) + " is not valid JSON; not overwriting it";
                return false;
            }
            root = parsed;
        }
        Json::Value listed(Json::objectValue);
        for (const auto& [name, guid] : clips.clips)
            listed[name] = guid.ToString();
        root["clips"] = listed;
        if (!WriteTextFile(metaPath, FormatJson(root)))
        {
            error = "couldn't write " + ToUtf8(metaPath);
            return false;
        }
        changed = true;
        return true;
    }

    bool ReadMetaHumanoid(const fs::path& metaPath, MetaHumanoid& humanoid, std::string& error)
    {
        humanoid = MetaHumanoid();
        std::string text;
        if (!ReadTextFile(metaPath, text))
        {
            error = "couldn't read " + ToUtf8(metaPath.filename());
            return false;
        }
        Json::Value root;
        std::string parseError;
        if (!ParseJson(text, root, parseError) || !root.isObject())
        {
            error = ToUtf8(metaPath.filename()) + " is not valid JSON (an unresolved git merge conflict?)";
            return false;
        }
        const Json::Value& listed = root["humanoid"];
        if (!listed.isNull() && !listed.isObject())
        {
            error = "\"humanoid\" in " + ToUtf8(metaPath.filename()) + " should be { \"body part\": \"bone name\" }";
            return false;
        }
        for (const std::string& part : listed.getMemberNames())
            if (listed[part].isString())
                humanoid.parts[part] = listed[part].asString();
        return true;
    }

    bool WriteMetaHumanoid(const fs::path& metaPath, const MetaHumanoid& humanoid, bool& changed, std::string& error)
    {
        changed = false;
        MetaHumanoid current;
        std::string readError;
        if (ReadMetaHumanoid(metaPath, current, readError) && current == humanoid)
            return true;
        std::string text;
        Json::Value root(Json::objectValue);
        if (ReadTextFile(metaPath, text))
        {
            Json::Value parsed;
            std::string parseError;
            if (!ParseJson(text, parsed, parseError) || !parsed.isObject())
            {
                error = ToUtf8(metaPath.filename()) + " is not valid JSON; not overwriting it";
                return false;
            }
            root = parsed;
        }
        if (humanoid.parts.empty())
            root.removeMember("humanoid");
        else
        {
            Json::Value listed(Json::objectValue);
            for (const auto& [part, bone] : humanoid.parts)
                listed[part] = bone;
            root["humanoid"] = listed;
        }
        if (!WriteTextFile(metaPath, FormatJson(root)))
        {
            error = "couldn't write " + ToUtf8(metaPath);
            return false;
        }
        changed = true;
        return true;
    }

    bool ReadMetaEvents(const fs::path& metaPath, MetaEvents& events, std::string& error)
    {
        events = MetaEvents();
        std::string text;
        if (!ReadTextFile(metaPath, text))
        {
            error = "couldn't read " + ToUtf8(metaPath.filename());
            return false;
        }
        Json::Value root;
        std::string parseError;
        if (!ParseJson(text, root, parseError) || !root.isObject())
        {
            error = ToUtf8(metaPath.filename()) + " is not valid JSON (an unresolved git merge conflict?)";
            return false;
        }
        const Json::Value& listed = root["events"];
        if (!listed.isNull() && !listed.isObject())
        {
            error = "\"events\" in " + ToUtf8(metaPath.filename()) + " should be { \"clip\": [ { \"name\": ..., \"time\": ... } ] }";
            return false;
        }
        for (const std::string& clip : listed.getMemberNames())
        {
            const Json::Value& list = listed[clip];
            if (!list.isArray())
                continue;
            std::vector<MetaEvent>& out = events.clips[clip];
            for (const Json::Value& item : list)
                if (item.isObject() && item["name"].isString())
                    out.push_back({ item["name"].asString(), item["time"].isNumeric() ? item["time"].asFloat() : 0.f });
            if (out.empty())
                events.clips.erase(clip);
        }
        return true;
    }

    Json::Value TextureImportJson(const TextureImportSettings& settings)
    {
        Json::Value json(Json::objectValue);
        if (settings.flipGreen)
            json["flipGreen"] = true;
        if (settings.maxSize > 0)
            json["maxSize"] = settings.maxSize;
        return json;
    }

    TextureImportSettings TextureImportFromJson(const Json::Value& json)
    {
        TextureImportSettings settings;
        if (!json.isObject())
            return settings;
        settings.flipGreen = json["flipGreen"].isBool() && json["flipGreen"].asBool();
        if (json["maxSize"].isUInt())
            settings.maxSize = json["maxSize"].asUInt();
        return settings;
    }

    uint64_t TextureCacheHash(uint64_t contentHash, const TextureImportSettings& settings)
    {
        if (settings.IsDefault())
            return contentHash;
        uint64_t hash = contentHash ^ 0x9e3779b97f4a7c15ull;
        const uint64_t mixed[] = { settings.flipGreen ? 1ull : 0ull, settings.maxSize };
        for (uint64_t value : mixed)
        {
            hash ^= value + 0x9e3779b97f4a7c15ull + (hash << 6) + (hash >> 2);
            hash *= 1099511628211ull;
        }
        return hash == 0 ? 1 : hash;
    }

    namespace
    {
        // A sidecar's "import" (null when it has none), and writing it back keeping the rest.
        bool ReadMetaImportJson(const fs::path& metaPath, Json::Value& import, std::string& error)
        {
            import = Json::Value();
            std::string text;
            if (!ReadTextFile(metaPath, text))
            {
                error = "couldn't read " + ToUtf8(metaPath.filename());
                return false;
            }
            Json::Value root;
            std::string parseError;
            if (!ParseJson(text, root, parseError) || !root.isObject())
            {
                error = ToUtf8(metaPath.filename()) + " is not valid JSON (an unresolved git merge conflict?)";
                return false;
            }
            import = root["import"];
            return true;
        }

        bool WriteMetaImportJson(const fs::path& metaPath, const Json::Value& import, std::string& error)
        {
            std::string text;
            Json::Value root(Json::objectValue);
            if (ReadTextFile(metaPath, text))
            {
                Json::Value parsed;
                std::string parseError;
                if (!ParseJson(text, parsed, parseError) || !parsed.isObject())
                {
                    error = ToUtf8(metaPath.filename()) + " is not valid JSON; not overwriting it";
                    return false;
                }
                root = parsed;
            }
            if (import.isNull() || (import.isObject() && import.empty()))
                root.removeMember("import");
            else
                root["import"] = import;
            if (!WriteTextFile(metaPath, FormatJson(root)))
            {
                error = "couldn't write " + ToUtf8(metaPath.filename());
                return false;
            }
            return true;
        }
    }

    Json::Value SoundImportJson(const SoundImportSettings& settings)
    {
        Json::Value json(Json::objectValue);
        if (settings.stream)
            json["loading"] = "Stream";
        if (settings.normalize)
            json["normalize"] = true;
        if (settings.loopStart > 0.0)
            json["loopStart"] = settings.loopStart;
        if (settings.loopEnd > 0.0)
            json["loopEnd"] = settings.loopEnd;
        if (settings.trimSilence)
            json["trimSilence"] = true;
        if (settings.forceMono)
            json["forceMono"] = true;
        if (settings.sampleRate != 0)
            json["sampleRate"] = settings.sampleRate;
        if (!settings.compress)
            json["compress"] = false;
        return json;
    }

    SoundImportSettings SoundImportFromJson(const Json::Value& json)
    {
        SoundImportSettings settings;
        if (!json.isObject())
            return settings;
        settings.stream = json["loading"].isString() && json["loading"].asString() == "Stream";
        settings.normalize = json["normalize"].isBool() && json["normalize"].asBool();
        if (json["loopStart"].isNumeric())
            settings.loopStart = std::max(json["loopStart"].asDouble(), 0.0);
        if (json["loopEnd"].isNumeric())
            settings.loopEnd = std::max(json["loopEnd"].asDouble(), 0.0);
        settings.trimSilence = json["trimSilence"].isBool() && json["trimSilence"].asBool();
        settings.forceMono = json["forceMono"].isBool() && json["forceMono"].asBool();
        if (json["sampleRate"].isNumeric())
            settings.sampleRate = std::clamp(json["sampleRate"].asUInt(), 0u, 192000u);
        settings.compress = !(json["compress"].isBool() && !json["compress"].asBool());
        return settings;
    }

    bool ReadMetaSoundImport(const fs::path& metaPath, SoundImportSettings& settings, std::string& error)
    {
        Json::Value import;
        const bool read = ReadMetaImportJson(metaPath, import, error);
        settings = SoundImportFromJson(import);
        return read;
    }

    bool WriteMetaSoundImport(const fs::path& metaPath, const SoundImportSettings& settings, bool& changed, std::string& error)
    {
        changed = false;
        SoundImportSettings current;
        std::string readError;
        if (ReadMetaSoundImport(metaPath, current, readError) && current == settings)
            return true;
        if (!WriteMetaImportJson(metaPath, SoundImportJson(settings), error))
            return false;
        changed = true;
        return true;
    }

    bool ReadMetaTextureImport(const fs::path& metaPath, TextureImportSettings& settings, std::string& error)
    {
        settings = TextureImportSettings();
        std::string text;
        if (!ReadTextFile(metaPath, text))
        {
            error = "couldn't read " + ToUtf8(metaPath.filename());
            return false;
        }
        Json::Value root;
        std::string parseError;
        if (!ParseJson(text, root, parseError) || !root.isObject())
        {
            error = ToUtf8(metaPath.filename()) + " is not valid JSON (an unresolved git merge conflict?)";
            return false;
        }
        settings = TextureImportFromJson(root["import"]);
        return true;
    }

    bool WriteMetaTextureImport(const fs::path& metaPath, const TextureImportSettings& settings, bool& changed, std::string& error)
    {
        changed = false;
        TextureImportSettings current;
        std::string readError;
        if (ReadMetaTextureImport(metaPath, current, readError) && current == settings)
            return true;
        std::string text;
        Json::Value root(Json::objectValue);
        if (ReadTextFile(metaPath, text))
        {
            Json::Value parsed;
            std::string parseError;
            if (!ParseJson(text, parsed, parseError) || !parsed.isObject())
            {
                error = ToUtf8(metaPath.filename()) + " is not valid JSON; not overwriting it";
                return false;
            }
            root = parsed;
        }
        if (settings.IsDefault())
            root.removeMember("import");
        else
            root["import"] = TextureImportJson(settings);
        if (!WriteTextFile(metaPath, FormatJson(root)))
        {
            error = "couldn't write " + ToUtf8(metaPath.filename());
            return false;
        }
        changed = true;
        return true;
    }

    bool ReadMetaMeshImport(const fs::path& metaPath, MeshImportSettings& settings, std::string& error)
    {
        settings = MeshImportSettings();
        std::string text;
        if (!ReadTextFile(metaPath, text))
        {
            error = "couldn't read " + ToUtf8(metaPath.filename());
            return false;
        }
        Json::Value root;
        std::string parseError;
        if (!ParseJson(text, root, parseError) || !root.isObject())
        {
            error = ToUtf8(metaPath.filename()) + " is not valid JSON (an unresolved git merge conflict?)";
            return false;
        }
        const Json::Value& import = root["import"];
        settings.pivotBottomCentre = import.isObject() && import["pivot"].isString() && import["pivot"].asString() == "bottomCentre";
        settings.splitObjects = import.isObject() && import["splitObjects"].asBool();
        return true;
    }

    bool WriteMetaMeshImport(const fs::path& metaPath, const MeshImportSettings& settings, bool& changed, std::string& error)
    {
        changed = false;
        MeshImportSettings current;
        std::string readError;
        if (ReadMetaMeshImport(metaPath, current, readError) && current == settings)
            return true;
        std::string text;
        Json::Value root(Json::objectValue);
        if (ReadTextFile(metaPath, text))
        {
            Json::Value parsed;
            std::string parseError;
            if (!ParseJson(text, parsed, parseError) || !parsed.isObject())
            {
                error = ToUtf8(metaPath.filename()) + " is not valid JSON; not overwriting it";
                return false;
            }
            root = parsed;
        }
        if (settings.IsDefault())
            root.removeMember("import");
        else
        {
            root["import"] = Json::Value(Json::objectValue);
            if (settings.pivotBottomCentre)
                root["import"]["pivot"] = "bottomCentre";
            if (settings.splitObjects)
                root["import"]["splitObjects"] = true;
        }
        if (!WriteTextFile(metaPath, FormatJson(root)))
        {
            error = "couldn't write " + ToUtf8(metaPath.filename());
            return false;
        }
        changed = true;
        return true;
    }

    bool WriteMetaEvents(const fs::path& metaPath, const MetaEvents& events, bool& changed, std::string& error)
    {
        changed = false;
        MetaEvents current;
        std::string readError;
        if (ReadMetaEvents(metaPath, current, readError) && current == events)
            return true;
        std::string text;
        Json::Value root(Json::objectValue);
        if (ReadTextFile(metaPath, text))
        {
            Json::Value parsed;
            std::string parseError;
            if (!ParseJson(text, parsed, parseError) || !parsed.isObject())
            {
                error = ToUtf8(metaPath.filename()) + " is not valid JSON; not overwriting it";
                return false;
            }
            root = parsed;
        }
        Json::Value listed(Json::objectValue);
        for (const auto& [clip, list] : events.clips)
        {
            if (list.empty())
                continue;
            Json::Value items(Json::arrayValue);
            for (const MetaEvent& event : list)
            {
                Json::Value item(Json::objectValue);
                item["name"] = event.name;
                item["time"] = double(event.time);
                items.append(item);
            }
            listed[clip] = items;
        }
        if (listed.empty())
            root.removeMember("events");
        else
            root["events"] = listed;
        if (!WriteTextFile(metaPath, FormatJson(root)))
        {
            error = "couldn't write " + ToUtf8(metaPath);
            return false;
        }
        changed = true;
        return true;
    }
}
