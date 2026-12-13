// RayEngine - the assets a game uses.
// Copyright (c) 2026 RayEngine contributors.

#include "project/GameAssets.h"

#include "TerrainEdits.h"
#include "project/AssetMeta.h"
#include "project/ContentFiles.h"

#include <json/json.h>

#include <algorithm>
#include <cctype>
#include <deque>
#include <memory>

namespace fs = std::filesystem;

namespace ray
{
    namespace
    {
        bool IsHex(char c)
        {
            return std::isxdigit(static_cast<unsigned char>(c)) != 0;
        }

        TextureUse NameSays(std::string name)
        {
            std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            for (const char* word : { "color", "colour", "albedo", "diffuse", "emissi", "translucen" })
                if (name.find(word) != std::string::npos)
                    return TextureUse::Color;
            return name.find("normal") != std::string::npos ? TextureUse::Normal : TextureUse::Data;
        }

        // Which of two uses a texture's copy is made for: colour, then a normal map, then data.
        TextureUse Stronger(TextureUse a, TextureUse b)
        {
            auto rank = [](TextureUse use) { return use == TextureUse::Color ? 2 : use == TextureUse::Normal ? 1 : 0; };
            return rank(a) >= rank(b) ? a : b;
        }
    }

    std::vector<Guid> GuidsInText(std::string_view text)
    {
        std::vector<Guid> found;
        size_t i = 0;
        while (i < text.size())
        {
            if (!IsHex(text[i]))
            {
                ++i;
                continue;
            }
            size_t end = i;
            while (end < text.size() && IsHex(text[end]))
                ++end;
            if (end - i == 32)
                if (const std::optional<Guid> guid = Guid::Parse(text.substr(i, 32)))
                    found.push_back(*guid);
            i = end;
        }
        return found;
    }

    namespace
    {
    // `scene`: one scene's assets only (no other scene it names, no shader, no code read), for the editor's
    // loading; null: the whole game's.
    GameAssetUse FindAssets(const Project& project, const AssetDatabase& assets, const TexturePropertyUse& useOf, const Guid* scene)
    {
        GameAssetUse use;
        std::deque<Guid> queue;
        // Animation clips (A2, A3): a clip's GUID is its own, listed in its file's sidecar, so a scene's
        // Animator names the clip, not the file: the file is found through the sidecars. (2026-10-28,
        // "animations dont happen in build": a file of animations was left out of the pack.)
        std::unordered_map<Guid, Guid> clipFiles;
        // Game code plays clips by name too ("Run", "Moves.fbx#Run"): a file whose clip is named in
        // quotes in the project's code is packed (2026-10-28: only what's used, not every
        // animation in Assets/).
        std::string code;
        if (!scene)
        {
            std::error_code ec;
            const fs::path codeFolder = project.Root() / "Code";
            for (fs::recursive_directory_iterator it(codeFolder, ec), end; !ec && it != end; it.increment(ec))
            {
                if (it->is_directory(ec) && it->path().filename() == "build")
                {
                    it.disable_recursion_pending();
                    continue;
                }
                const std::string ext = it->path().extension().string();
                if (!it->is_regular_file(ec) || !(ext == ".h" || ext == ".hpp" || ext == ".cpp" || ext == ".cc" || ext == ".inl")
                    || it->file_size(ec) > 4u * 1024 * 1024)
                    continue;
                std::string text;
                if (ReadTextFile(it->path(), text))
                    code += text;
            }
        }
        std::vector<Guid> namedInCode;
        for (const auto& [path, guid] : assets.Paths())
        {
            if (AssetTypeFromPath(path) != AssetType::Mesh)
                continue;
            const fs::path meta = MetaPathFor(project.AssetsFolder() / FromUtf8(path));
            MetaClips clips;
            std::string error;
            if (!ReadMetaClips(meta, clips, error) || clips.clips.empty())
                continue;
            // (A file's own name plays its first clip: "Anim_Run_01".)
            bool named = !code.empty() && code.find("\"" + ToUtf8(fs::path(FromUtf8(path)).stem()) + "\"") != std::string::npos;
            for (const auto& [name, clip] : clips.clips)
            {
                clipFiles[clip] = guid;
                named = named || (!code.empty() && (code.find("\"" + name + "\"") != std::string::npos || code.find("#" + name + "\"") != std::string::npos));
            }
            if (named && !scene)
                namedInCode.push_back(guid);
        }
        auto add = [&](const Guid& named) {
            Guid guid = named;
            if (!guid.IsNull() && !assets.Find(guid))
                if (const auto clip = clipFiles.find(guid); clip != clipFiles.end())
                    guid = clip->second;
            if (!guid.IsNull() && assets.Find(guid) && use.assets.insert(guid).second)
            {
                queue.push_back(guid);
                // (An object of a mesh file: the file comes too.)
                if (const AssetRecord* object = assets.Find(guid); object && !object->parent.IsNull() && use.assets.insert(object->parent).second)
                    queue.push_back(object->parent);
            }
        };
        auto propertyUse = [&](const std::string& member) {
            // ("shader.BaseColorMap" in a component's settings: the property is the last part.)
            const size_t dot = member.find_last_of('.');
            const std::string name = dot == std::string::npos ? member : member.substr(dot + 1);
            if (useOf)
                if (const std::optional<TextureUse> answer = useOf(name))
                    return *answer;
            return NameSays(name);
        };
        // A JSON value: every string that's a GUID, a texture's noted with the member it's under.
        bool sceneOrPrefab = false;   // (the file being read)
        std::function<void(const Json::Value&, const std::string&)> walk = [&](const Json::Value& value, const std::string& member) {
            if (value.isString())
            {
                const std::string text = value.asString();
                for (const Guid& guid : GuidsInText(text))
                {
                    add(guid);
                    if (const AssetRecord* record = assets.Find(guid); record && record->type == AssetType::Texture)
                    {
                        const TextureUse found = propertyUse(member);
                        const auto known = use.textureUse.find(guid);
                        use.textureUse[guid] = known == use.textureUse.end() ? found : Stronger(known->second, found);
                        // (Named by a scene or prefab itself, not as a shader's setting: read on the CPU.)
                        if (sceneOrPrefab && member.rfind("shader.", 0) != 0 && !(useOf && useOf(member)))
                            use.pictures.insert(guid);
                    }
                }
            }
            else if (value.isArray())
            {
                for (const Json::Value& item : value)
                    walk(item, member);
            }
            else if (value.isObject())
            {
                for (const std::string& name : value.getMemberNames())
                    walk(value[name], name);
            }
        };
        auto scanFile = [&](const fs::path& file) {
            std::string text;
            if (!ReadTextFile(file, text))
                return;
            Json::Value root;
            std::string error;
            Json::CharReaderBuilder builder;
            std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
            if (reader->parse(text.data(), text.data() + text.size(), &root, &error))
                walk(root, "");
            else
                for (const Guid& guid : GuidsInText(text))
                    add(guid);
        };

        // Where the game starts: its scenes, its singletons, and every shader. (One scene: it alone.)
        if (scene)
            add(*scene);
        else if (project.GameScenes().empty())
        {
            for (const auto& [path, guid] : assets.Paths())
                if (AssetTypeFromPath(path) == AssetType::Scene)
                    add(guid);
        }
        if (!scene)
        {
            for (const Guid& start : project.GameScenes())
                add(start);
            for (const Guid& prefab : project.AlwaysLoaded())
                add(prefab);
            for (const auto& [path, guid] : assets.Paths())
                if (AssetTypeFromPath(path) == AssetType::Shader)
                    add(guid);
        }
        for (const Guid& file : namedInCode)
            add(file);

        while (!queue.empty())
        {
            const Guid guid = queue.front();
            queue.pop_front();
            const AssetRecord* record = assets.Find(guid);
            if (!record)
                continue;
            const fs::path file = AssetFile(project.AssetsFolder(), *record);
            switch (record->type)
            {
            case AssetType::Scene:
            {
                if (scene && guid != *scene)
                    break;   // (a scene it names, loaded later by the game: not now)
                sceneOrPrefab = true;
                scanFile(file);
                sceneOrPrefab = false;
                // Its terrain data (trees and grass placed by hand name their prefabs).
                std::error_code ec;
                for (const auto& entry : fs::directory_iterator(TerrainDataFolder(file), ec))
                {
                    std::vector<uint8_t> bytes;
                    if (ContentFiles::ReadBytes(entry.path(), bytes))
                        for (const Guid& found : GuidsInText(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size())))
                            add(found);
                }
                break;
            }
            case AssetType::Prefab:
                sceneOrPrefab = true;
                scanFile(file);
                sceneOrPrefab = false;
                break;
            case AssetType::Material:
                scanFile(file);
                break;
            case AssetType::Mesh:
                scanFile(MetaPathFor(file));   // (its materials, by slot)
                break;
            default:
                break;
            }
        }
        return use;
    }
    }

    GameAssetUse FindGameAssets(const Project& project, const AssetDatabase& assets, const TexturePropertyUse& useOf)
    {
        return FindAssets(project, assets, useOf, nullptr);
    }

    GameAssetUse FindSceneAssets(const Project& project, const AssetDatabase& assets, const Guid& scene, const TexturePropertyUse& useOf)
    {
        return FindAssets(project, assets, useOf, &scene);
    }
}
