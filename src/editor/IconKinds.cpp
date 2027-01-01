// RayEngine - which icon each kind of asset has.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/IconKinds.h"

#include "scene/ComponentReflection.h"

#include <algorithm>
#include <cctype>
#include <unordered_map>

namespace ray
{
    Icon IconFor(AssetType type, const std::string& path, bool animated)
    {
        switch (type)
        {
        case AssetType::Scene: return Icon::Scene;
        case AssetType::Prefab: return Icon::Prefab;
        case AssetType::Material: return Icon::Material;
        case AssetType::Texture: return Icon::Texture;
        case AssetType::Mesh: return animated ? Icon::AnimatedMesh : Icon::Mesh;
        case AssetType::Sound: return Icon::Sound;
        case AssetType::Shader: return Icon::Shader;
        case AssetType::Theme: return Icon::Theme;
        case AssetType::Code: return Icon::Script;
        case AssetType::Font: return Icon::Font;
        case AssetType::Lookup: return Icon::Texture;   // (a colour lookup: a picture of colours, of a kind)
        case AssetType::Other: break;
        }
        std::string extension;
        if (const size_t dot = path.find_last_of('.'); dot != std::string::npos && path.find('/', dot) == std::string::npos)
            extension = path.substr(dot + 1);
        std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (extension == "cpp" || extension == "h" || extension == "hpp" || extension == "cc" || extension == "hlsl" || extension == "hlsli")
            return Icon::Script;
        if (extension == "txt" || extension == "md" || extension == "json" || extension.empty())
            return Icon::Text;
        return Icon::None;
    }

    Icon ComponentIcon(const std::string& type)
    {
        static const std::unordered_map<std::string, Icon> icons = {
            { "StaticMesh", Icon::Mesh }, { "Camera", Icon::Camera }, { "CameraPath", Icon::Camera }, { "CameraKey", Icon::Camera },
            { "DirectionalLight", Icon::Sun }, { "PointLight", Icon::Lightbulb }, { "SpotLight", Icon::Flashlight },
            { "Water", Icon::Water }, { "Terrain", Icon::Terrain },
            { "ParticleEmitter", Icon::Particles }, { "Decal", Icon::Decal }, { "Volume", Icon::Sky }, { "MaterialPreview", Icon::Material },
            { "SoundSource", Icon::Sound }, { "SoundListener", Icon::Listener },
            { "Character", Icon::Character }, { "NavAgent", Icon::Character },
            { "Animator", Icon::Animator }, { "Socket", Icon::Socket }, { "BlendShapes", Icon::Character },
            { "ComputePass", Icon::Shader },   // (GPU work of the project's own: its shader's icon)
        };
        const auto found = icons.find(type);
        if (found != icons.end())
            return found->second;
        const std::string group = AddComponentGroupOf(type);
        if (group == "Atmosphere")
            return Icon::Sky;   // (Sky, Clouds, Fog, Wind: one object holds them all; a cloud, 2026-11-18)
        if (group == "Post Processing")
            return Icon::PostProcessing;
        if (group == "UI")
            return Icon::Ui;
        if (group == "Physics" || type == "MaterialSlots")
            return Icon::None;   // (Collider, Rigidbody, Materials: never alone, what's with them shows)
        if (group == "Project")
            return Icon::Script;
        return Icon::None;
    }

    Icon FirstComponentIcon(const std::vector<Icon>& icons)
    {
        // (A Sun with a day-and-night component of the project's is still a sun.)
        for (const bool projects : { false, true })
            for (const Icon icon : icons)
                if (icon != Icon::None && (icon == Icon::Script) == projects)
                    return icon;
        return Icon::None;
    }

    Icon ObjectIcon(const std::vector<std::string>& componentTypes, bool prefab, bool hasChildren)
    {
        // A Material Preview shows the material icon, whatever comes first (2026-11-22: "show the material icon
        // in the hierarchy").
        for (const std::string& type : componentTypes)
            if (type == "MaterialPreview")
                return Icon::Material;
        std::vector<Icon> icons;
        for (const std::string& type : componentTypes)
            if (!(prefab && type == "StaticMesh"))
                icons.push_back(ComponentIcon(type));
        if (const Icon icon = FirstComponentIcon(icons); icon != Icon::None)
            return icon;
        if (prefab)
            return Icon::Prefab;
        return hasChildren ? Icon::Group : Icon::Marker;
    }

    const std::vector<Icon>& SearchKinds()
    {
        static const std::vector<Icon> kinds = { Icon::Scene, Icon::Prefab, Icon::Material, Icon::Texture, Icon::Mesh, Icon::Sound,
            Icon::Script, Icon::Text, Icon::Shader, Icon::Theme, Icon::Font };
        return kinds;
    }

    const char* SearchKindName(Icon kind)
    {
        switch (kind)
        {
        case Icon::Scene: return "Scenes";
        case Icon::Prefab: return "Prefabs";
        case Icon::Material: return "Materials";
        case Icon::Texture: return "Textures";
        case Icon::Mesh: return "Meshes";
        case Icon::Sound: return "Sounds";
        case Icon::Script: return "Scripts";
        case Icon::Text: return "Text";
        case Icon::Shader: return "Shaders";
        case Icon::Theme: return "Themes";
        case Icon::Font: return "Fonts";
        default: return "All Types";
        }
    }

    bool AssetMatchesSearch(const std::string& path, AssetType type, const std::string& text, Icon kind)
    {
        auto lower = [](std::string s) {
            std::transform(s.begin(), s.end(), s.begin(), [](char c) { return char(std::tolower(uint8_t(c))); });
            return s;
        };
        // Words: "t:kind" picks the kind; the rest must all be in the path.
        std::vector<std::string> words;
        std::string word;
        for (const char c : lower(text) + ' ')
            if (c == ' ')
            {
                if (!word.empty())
                    words.push_back(word);
                word.clear();
            }
            else
                word += c;
        const std::string lowerPath = lower(path);
        for (const std::string& w : words)
        {
            if (w.rfind("t:", 0) == 0 && w.size() > 2)
            {
                std::string name = w.substr(2);
                Icon named = Icon::None;
                for (const Icon k : SearchKinds())
                {
                    const std::string plural = lower(SearchKindName(k));
                    const std::string single = plural == "meshes" ? "mesh" : plural.back() == 's' ? plural.substr(0, plural.size() - 1) : plural;
                    if (name == plural || name == single || (k == Icon::Script && name == "code") || (k == Icon::Mesh && name == "model"))
                        named = k;
                }
                if (named == Icon::None)
                    return false;   // (a kind it doesn't know: nothing, as a word nothing contains)
                kind = named;
                continue;
            }
            if (lowerPath.find(w) == std::string::npos)
                return false;
        }
        if (kind == Icon::None)
            return true;
        const Icon icon = IconFor(type, path);
        return icon == kind || (kind == Icon::Mesh && icon == Icon::AnimatedMesh);
    }

    const char* IconName(Icon icon)
    {
        static const char* const kNames[] = { "Scene", "Prefab", "Material", "Texture", "Mesh", "AnimatedMesh", "Sound", "Script", "Text",
            "Shader", "Folder", "FolderFull", "Theme", "Font",
            "Camera", "Sun", "Lightbulb", "Flashlight", "Sky", "Water", "Terrain", "Particles", "Decal", "Listener", "PostProcessing", "Character", "Animator", "Socket", "Ui", "Group", "Marker" };
        return icon == Icon::None ? "None" : kNames[int(icon)];
    }
}
