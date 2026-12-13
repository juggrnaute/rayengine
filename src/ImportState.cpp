// RayEngine - an Import Assistant run left half way.
// Copyright (c) 2026 RayEngine contributors.

#include "ImportState.h"
#include "project/AssetMeta.h"

#include <json/json.h>

#include <algorithm>
#include <memory>

namespace fs = std::filesystem;

namespace ray
{
    namespace
    {
        Json::Value Strings(const std::set<std::string>& set)
        {
            Json::Value out(Json::arrayValue);
            for (const std::string& s : set)
                out.append(s);
            return out;
        }

        std::set<std::string> StringsFrom(const Json::Value& json)
        {
            std::set<std::string> out;
            if (json.isArray())
                for (const Json::Value& v : json)
                    if (v.isString())
                        out.insert(v.asString());
            return out;
        }

        std::string Text(const Json::Value& json, const char* key)
        {
            return json[key].isString() ? json[key].asString() : std::string();
        }
    }

    bool WriteImportState(const fs::path& assetsFolder, const std::string& folder, const ImportState& s, std::string& error)
    {
        Json::Value root(Json::objectValue);
        root["source"] = AssetSourceJson(s.source);
        root["inherited"] = s.inherited;
        root["copiedIn"] = s.copiedIn;
        root["materialPrefix"] = s.materialPrefix;
        root["prefabPrefix"] = s.prefabPrefix;
        root["layout"] = s.layout;
        Json::Value drafts(Json::arrayValue);
        for (const Draft& d : s.drafts)
        {
            Json::Value draft(Json::objectValue);
            draft["kind"] = d.kind == DraftKind::Prefab ? "Prefab" : "Material";
            draft["name"] = d.name;
            draft["path"] = d.path;
            draft["guid"] = d.guid.ToString();
            drafts.append(draft);
        }
        root["drafts"] = drafts;
        Json::Value sidecars(Json::objectValue);
        for (const auto& [path, text] : s.sidecarsBefore)
            sidecars[path] = text;
        root["sidecarsBefore"] = sidecars;
        root["showroom"] = s.showroom;
        root["previousScene"] = s.previousScene;
        root["reviewed"] = Strings(s.reviewed);
        root["leftOut"] = Strings(s.leftOut);
        Json::Value pivots(Json::objectValue), tidy(Json::objectValue);
        for (const auto& [name, bottom] : s.pivots)
            pivots[name] = bottom;
        for (const auto& [path, ticked] : s.tidy)
            tidy[path] = ticked;
        root["pivots"] = pivots;
        root["tidy"] = tidy;
        root["setTexelDensity"] = s.setTexelDensity;
        root["texelTarget"] = s.texelTarget;
        root["resizeFiles"] = s.resizeFiles;
        root["convertToPng"] = s.convertToPng;
        root["splitChosen"] = Strings(s.splitChosen);
        root["joinChosen"] = Strings(s.joinChosen);
        root["partsChosen"] = Strings(s.partsChosen);
        root["edited"] = Strings(s.edited);
        Json::Value sizes(Json::objectValue);
        for (const auto& [path, size] : s.textureSizes)
            sizes[path] = size;
        root["textureSizes"] = sizes;

        Json::StreamWriterBuilder builder;
        builder["indentation"] = "  ";
        if (!WriteTextFile(assetsFolder / FromUtf8(folder) / kImportStateFileName, Json::writeString(builder, root) + "\n"))
        {
            error = "couldn't write " + folder + "/" + kImportStateFileName;
            return false;
        }
        return true;
    }

    bool ReadImportState(const fs::path& assetsFolder, const std::string& folder, ImportState& s, std::string& error)
    {
        std::string text;
        if (!ReadTextFile(assetsFolder / FromUtf8(folder) / kImportStateFileName, text))
        {
            error = "no import left half way in " + folder;
            return false;
        }
        Json::Value root;
        Json::CharReaderBuilder builder;
        std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
        if (!reader->parse(text.data(), text.data() + text.size(), &root, &error) || !root.isObject())
        {
            error = folder + "/" + kImportStateFileName + " couldn't be read";
            return false;
        }
        s = {};
        s.source = AssetSourceFromJson(root["source"]);
        s.inherited = root["inherited"].asBool();
        s.copiedIn = root["copiedIn"].asBool();
        s.materialPrefix = Text(root, "materialPrefix");
        s.prefabPrefix = Text(root, "prefabPrefix");
        s.layout = root.isMember("layout") ? root["layout"].asBool() : true;
        for (const Json::Value& d : root["drafts"])
        {
            const std::optional<Guid> guid = Guid::Parse(Text(d, "guid"));
            if (!guid)
                continue;
            s.drafts.push_back({ Text(d, "kind") == "Prefab" ? DraftKind::Prefab : DraftKind::Material, Text(d, "name"),
                Text(d, "path"), *guid });
        }
        const Json::Value& sidecars = root["sidecarsBefore"];
        if (sidecars.isObject())
            for (const std::string& path : sidecars.getMemberNames())
                s.sidecarsBefore[path] = sidecars[path].asString();
        s.showroom = Text(root, "showroom");
        s.previousScene = Text(root, "previousScene");
        s.reviewed = StringsFrom(root["reviewed"]);
        s.leftOut = StringsFrom(root["leftOut"]);
        for (const char* key : { "pivots", "tidy" })
        {
            const Json::Value& map = root[key];
            if (!map.isObject())
                continue;
            for (const std::string& name : map.getMemberNames())
                (std::string(key) == "pivots" ? s.pivots : s.tidy)[name] = map[name].asBool();
        }
        s.setTexelDensity = root["setTexelDensity"].asBool();
        if (root["texelTarget"].isNumeric())
            s.texelTarget = root["texelTarget"].asFloat();
        s.resizeFiles = root["resizeFiles"].asBool();
        s.convertToPng = root["convertToPng"].asBool();
        s.splitChosen = StringsFrom(root["splitChosen"]);
        s.joinChosen = StringsFrom(root["joinChosen"]);
        s.partsChosen = StringsFrom(root["partsChosen"]);
        s.edited = StringsFrom(root["edited"]);
        const Json::Value& sizes = root["textureSizes"];
        if (sizes.isObject())
            for (const std::string& path : sizes.getMemberNames())
                s.textureSizes[path] = sizes[path].asUInt();
        return true;
    }

    void RemoveImportState(const fs::path& assetsFolder, const std::string& folder)
    {
        std::error_code ec;
        fs::remove(assetsFolder / FromUtf8(folder) / kImportStateFileName, ec);
    }

    std::vector<std::string> FindImportStates(const fs::path& assetsFolder)
    {
        std::vector<std::string> folders;
        std::error_code ec;
        for (auto it = fs::recursive_directory_iterator(assetsFolder, fs::directory_options::skip_permission_denied, ec);
             it != fs::recursive_directory_iterator(); it.increment(ec))
        {
            if (ec)
                break;
            if (it->path().filename() == kImportStateFileName && it->is_regular_file(ec))
                folders.push_back(ToUtf8(fs::relative(it->path().parent_path(), assetsFolder, ec)));
        }
        std::sort(folders.begin(), folders.end());
        return folders;
    }
}
