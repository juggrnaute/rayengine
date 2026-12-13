// RayEngine - where assets came from.
// Copyright (c) 2026 RayEngine contributors.

#include "project/AssetSource.h"
#include "project/AssetMeta.h"
#include "project/Guid.h"

#include <json/json.h>

#include <algorithm>
#include <memory>

namespace fs = std::filesystem;

namespace ray
{
    namespace
    {
        bool Parse(const std::string& text, Json::Value& root)
        {
            Json::CharReaderBuilder builder;
            std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
            std::string error;
            return reader->parse(text.data(), text.data() + text.size(), &root, &error) && root.isObject();
        }

        std::string Format(const Json::Value& root)
        {
            Json::StreamWriterBuilder builder;
            builder["indentation"] = "  ";
            return Json::writeString(builder, root) + "\n";
        }

        std::string Text(const Json::Value& json, const char* key)
        {
            return json[key].isString() ? json[key].asString() : std::string();
        }

        // `path` inside `root` (or equal to it).
        bool Inside(const fs::path& root, const fs::path& path)
        {
            const fs::path r = root.lexically_normal(), p = path.lexically_normal();
            auto ri = r.begin(), pi = p.begin();
            for (; ri != r.end(); ++ri, ++pi)
            {
                if (ri->empty())
                    continue;
                if (pi == p.end() || *ri != *pi)
                    return false;
            }
            return true;
        }
    }

    const char* GenerativeAiName(GenerativeAi ai)
    {
        switch (ai)
        {
        case GenerativeAi::No: return "No";
        case GenerativeAi::Yes: return "Yes";
        case GenerativeAi::Unknown: return "Unknown";
        default: return "";
        }
    }

    void MakeOwnWork(AssetSource& source)
    {
        source.madeByMe = true;
        source.author = kOwnWork;
        source.license = kOwnWork;
        source.link.clear();
        source.attribution = false;
        source.attributionText.clear();
    }

    Json::Value AssetSourceJson(const AssetSource& s)
    {
        Json::Value json(Json::objectValue);
        auto put = [&](const char* key, const std::string& value) {
            if (!value.empty())
                json[key] = value;
        };
        put("assetName", s.assetName);
        put("author", s.author);
        if (s.madeByMe)
            json["madeByMe"] = true;
        put("link", s.link);
        put("license", s.license);
        if (s.attribution)
            json["attribution"] = true;
        put("attributionText", s.attributionText);
        put("generativeAi", GenerativeAiName(s.generativeAi));
        put("generativeAiTool", s.generativeAiTool);
        return json;
    }

    AssetSource AssetSourceFromJson(const Json::Value& json)
    {
        AssetSource s;
        if (!json.isObject())
            return s;
        s.assetName = Text(json, "assetName");
        s.author = Text(json, "author");
        s.madeByMe = json["madeByMe"].isBool() && json["madeByMe"].asBool();
        s.link = Text(json, "link");
        s.license = Text(json, "license");
        s.attribution = json["attribution"].isBool() && json["attribution"].asBool();
        s.attributionText = Text(json, "attributionText");
        const std::string ai = Text(json, "generativeAi");
        s.generativeAi = ai == "No" ? GenerativeAi::No : ai == "Yes" ? GenerativeAi::Yes : ai == "Unknown" ? GenerativeAi::Unknown : GenerativeAi::Unset;
        s.generativeAiTool = Text(json, "generativeAiTool");
        return s;
    }

    bool ReadFolderSource(const fs::path& folder, AssetSource& source, std::string& error)
    {
        std::error_code ec;
        const fs::path file = folder / kSourceFileName;
        if (!fs::is_regular_file(file, ec))
            return false;
        std::string text;
        Json::Value root;
        if (!ReadTextFile(file, text) || !Parse(text, root))
        {
            error = "couldn't read " + file.filename().string();
            return false;
        }
        source = AssetSourceFromJson(root);
        return true;
    }

    bool ReadMetaSource(const fs::path& metaPath, AssetSource& source)
    {
        std::string text;
        Json::Value root;
        if (!ReadTextFile(metaPath, text) || !Parse(text, root) || !root["source"].isObject())
            return false;
        source = AssetSourceFromJson(root["source"]);
        return !source.Empty();
    }

    bool WriteMetaSource(const fs::path& metaPath, const AssetSource& source, std::string& error)
    {
        std::string text;
        Json::Value root;
        if (!ReadTextFile(metaPath, text) || !Parse(text, root))
        {
            error = "couldn't read " + metaPath.filename().string();
            return false;
        }
        if (source.Empty())
            root.removeMember("source");
        else
            root["source"] = AssetSourceJson(source);
        if (!WriteTextFile(metaPath, Format(root)))
        {
            error = "couldn't write " + metaPath.filename().string();
            return false;
        }
        return true;
    }

    bool FindAssetSource(const fs::path& assetsFolder, const fs::path& asset, AssetSource& source)
    {
        const fs::path file = asset.is_absolute() ? asset : assetsFolder / asset;
        return ReadMetaSource(MetaPathFor(file), source);
    }

    std::vector<fs::path> AssetFilesUnder(const fs::path& folder, bool sidecarsOnly, bool recursive)
    {
        std::vector<fs::path> files;
        std::error_code ec;
        auto consider = [&](const fs::directory_entry& entry) {
            const fs::path& path = entry.path();
            const std::string name = ToUtf8(path.filename());
            if (!entry.is_regular_file(ec) || name.empty() || name.back() == '~' || name[0] == '.' || path.extension() == kMetaExtension)
                return;
            if (path.filename() == kSourceFileName)
                return;
            if (!sidecarsOnly || fs::exists(MetaPathFor(path), ec))
                files.push_back(path);
        };
        if (fs::is_regular_file(folder, ec))
            consider(fs::directory_entry(folder, ec));
        else if (recursive)
        {
            for (auto it = fs::recursive_directory_iterator(folder, fs::directory_options::skip_permission_denied, ec);
                 !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
                consider(*it);
        }
        else
        {
            for (auto it = fs::directory_iterator(folder, fs::directory_options::skip_permission_denied, ec);
                 !ec && it != fs::directory_iterator(); it.increment(ec))
                consider(*it);
        }
        std::sort(files.begin(), files.end());
        return files;
    }

    std::vector<fs::path> FilesWithSidecars(const fs::path& folder, bool recursive)
    {
        return AssetFilesUnder(folder, true, recursive);
    }

    FolderSources ReadFolderSources(const fs::path& assetsFolder, const fs::path& folder, bool recursive)
    {
        FolderSources out;
        const std::vector<fs::path> files = FilesWithSidecars(folder.is_absolute() ? folder : assetsFolder / folder, recursive);
        out.files = files.size();
        std::vector<AssetSource> seen;
        for (const fs::path& file : files)
        {
            AssetSource source;
            if (!ReadMetaSource(MetaPathFor(file), source))
                continue;
            ++out.recorded;
            if (std::find(seen.begin(), seen.end(), source) == seen.end())
                seen.push_back(source);
        }
        out.kinds = seen.size();
        if (seen.size() == 1)
            out.shared = seen.front();
        return out;
    }

    size_t WriteFilesSource(const std::vector<fs::path>& files, const AssetSource& source, std::vector<std::string>& problems)
    {
        size_t written = 0;
        for (const fs::path& file : files)
        {
            std::string error;
            std::error_code ec;
            // A file just copied in has no sidecar yet: it gets its GUID now (the asset database keeps it).
            if (!fs::exists(MetaPathFor(file), ec) && !WriteMetaGuid(MetaPathFor(file), Guid::Generate(), error))
            {
                problems.push_back(ToUtf8(file.filename()) + ": " + error);
                continue;
            }
            if (WriteMetaSource(MetaPathFor(file), source, error))
                ++written;
            else
                problems.push_back(ToUtf8(file.filename()) + ": " + error);
        }
        return written;
    }

    size_t ConvertSourceFiles(const fs::path& assetsFolder, std::vector<std::string>& problems)
    {
        // The deepest first, so a pack's Source.json wins over one above it, as it did.
        std::vector<fs::path> folders;
        std::error_code ec;
        for (auto it = fs::recursive_directory_iterator(assetsFolder, fs::directory_options::skip_permission_denied, ec);
             it != fs::recursive_directory_iterator(); it.increment(ec))
        {
            if (ec)
                break;
            if (it->path().filename() == kSourceFileName && it->is_regular_file(ec))
                folders.push_back(it->path().parent_path());
        }
        std::sort(folders.begin(), folders.end(), [](const fs::path& a, const fs::path& b) {
            return std::distance(a.begin(), a.end()) > std::distance(b.begin(), b.end());
        });
        size_t converted = 0;
        for (const fs::path& folder : folders)
        {
            AssetSource source;
            std::string error;
            if (!ReadFolderSource(folder, source, error))
            {
                problems.push_back(ToUtf8(folder.filename()) + "/" + kSourceFileName + ": " + error);
                continue;
            }
            std::vector<fs::path> without;
            for (const fs::path& file : FilesWithSidecars(folder))
            {
                AssetSource own;
                if (!ReadMetaSource(MetaPathFor(file), own))
                    without.push_back(file);
            }
            WriteFilesSource(without, source, problems);
            fs::remove(folder / kSourceFileName, ec);
            ++converted;
        }
        return converted;
    }
}
