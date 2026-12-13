// RayEngine - material asset files.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/MaterialAsset.h"
#include "project/AssetMeta.h"

#include <json/json.h>
#include <algorithm>
#include <cctype>
#include <memory>

using namespace donut::math;

namespace ray
{
    const std::vector<LegacyMaterialKey>& LegacyMaterialKeys()
    {
        static const std::vector<LegacyMaterialKey> keys = {
            { "baseColor", "BaseColor", ShaderPropertyType::Color },
            { "roughness", "Roughness", ShaderPropertyType::Float },
            { "metallic", "Metallic", ShaderPropertyType::Float },
            { "emissive", "Emission", ShaderPropertyType::Color },
            { "emissiveStrength", "EmissionStrength", ShaderPropertyType::Float },
            { "baseColorTexture", "BaseColorMap", ShaderPropertyType::Texture },
            { "normalTexture", "NormalMap", ShaderPropertyType::Texture },
            { "emissiveTexture", "EmissionMap", ShaderPropertyType::Texture },
        };
        return keys;
    }

    const char* SurfaceTypeName(SurfaceType type)
    {
        return type == SurfaceType::Cutout ? "Cutout" : "Opaque";
    }

    static bool ParseJson(const std::string& text, Json::Value& root, std::string& error)
    {
        Json::CharReaderBuilder builder;
        std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
        return reader->parse(text.data(), text.data() + text.size(), &root, &error);
    }

    // A channel's letter in a file ("R", "G", "B", "A"), and back (-1 for anything else).
    static const char* kChannelLetters[] = { "R", "G", "B", "A" };
    static int ChannelFromLetter(const std::string& letter)
    {
        for (int i = 0; i < 4; ++i)
            if (letter == kChannelLetters[i] || (letter.size() == 1 && std::tolower(static_cast<unsigned char>(letter[0])) == std::tolower(kChannelLetters[i][0])))
                return i;
        return -1;
    }

    // One value, its type from its JSON: a number, true/false, [r, g, b], a texture's GUID ("" none),
    // or a texture with the channel it's read from: { "texture": GUID, "channel": "A", "invert": true }.
    static bool ReadValue(const std::string& name, const Json::Value& json, MaterialValue& value, std::string& error)
    {
        if (json.isBool())
            value = MaterialValue::MakeToggle(json.asBool());
        else if (json.isNumeric())
            value = MaterialValue::MakeFloat(json.asFloat());
        else if (json.isArray() && json.size() == 3 && json[0].isNumeric() && json[1].isNumeric() && json[2].isNumeric())
            value = MaterialValue::MakeColor(float3(json[0].asFloat(), json[1].asFloat(), json[2].asFloat()));
        else if (json.isString())
        {
            const std::string text = json.asString();
            const std::optional<Guid> guid = text.empty() ? std::optional<Guid>(Guid()) : Guid::Parse(text);
            if (!guid)
            {
                error = "\"" + name + "\" should be a texture's GUID (32 hex characters from its .meta file) or \"\"";
                return false;
            }
            value = MaterialValue::MakeTexture(*guid);
        }
        else if (json.isObject() && json["texture"].isString())
        {
            const std::string text = json["texture"].asString();
            const std::optional<Guid> guid = text.empty() ? std::optional<Guid>(Guid()) : Guid::Parse(text);
            const int channel = json.isMember("channel") ? (json["channel"].isString() ? ChannelFromLetter(json["channel"].asString()) : -1) : 0;
            if (!guid || channel < 0 || (json.isMember("invert") && !json["invert"].isBool()))
            {
                error = "\"" + name + "\" should be { \"texture\": a texture's GUID, \"channel\": \"R\", \"G\", \"B\" or \"A\", "
                        "\"invert\": true or false }";
                return false;
            }
            value = MaterialValue::MakeTexture(*guid, uint8_t(channel), json["invert"].asBool());
        }
        else
        {
            error = "\"" + name + "\" should be a number, true or false, a colour like [1, 1, 1], or a texture's GUID";
            return false;
        }
        return true;
    }

    static Json::Value ValueJson(const MaterialValue& value)
    {
        switch (value.type)
        {
        case ShaderPropertyType::Toggle:
            return Json::Value(value.number.x != 0.f);
        case ShaderPropertyType::Color:
        {
            Json::Value color(Json::arrayValue);
            color.append(value.number.x);
            color.append(value.number.y);
            color.append(value.number.z);
            return color;
        }
        case ShaderPropertyType::Texture:
        {
            const Json::Value guid(value.texture.IsNull() ? std::string() : value.texture.ToString());
            if (value.texture.IsNull() || (value.channel == 0 && !value.invert))
                return guid;   // (the short form: a plain texture, red)
            Json::Value texture(Json::objectValue);
            texture["texture"] = guid;
            texture["channel"] = kChannelLetters[value.channel & 3u];
            if (value.invert)
                texture["invert"] = true;
            return texture;
        }
        case ShaderPropertyType::Float:
        default:
            return Json::Value(value.number.x);
        }
    }

    Json::Value MaterialValuesJson(const MaterialValues& values)
    {
        Json::Value properties(Json::objectValue);
        for (const auto& [name, value] : values)
            properties[name] = ValueJson(value);
        return properties;
    }

    bool ReadMaterialValues(const Json::Value& properties, MaterialValues& values, std::string& error)
    {
        if (!properties.isObject())
        {
            error = "\"properties\" should be an object: { \"Roughness\": 0.5, ... }";
            return false;
        }
        for (const std::string& name : properties.getMemberNames())
        {
            MaterialValue value;
            if (!ReadValue(name, properties[name], value, error))
                return false;
            values[name] = value;
        }
        return true;
    }

    bool ReadMaterialFile(const std::filesystem::path& path, MaterialAsset& material, std::string& error)
    {
        std::string text;
        if (!ReadTextFile(path, text))
        {
            error = "couldn't read the file";
            return false;
        }
        Json::Value root;
        std::string parseError;
        if (!ParseJson(text, root, parseError) || !root.isObject())
        {
            error = "not valid JSON (an unresolved git merge conflict?)";
            return false;
        }
        const int version = root["version"].isInt() ? root["version"].asInt() : 1;
        if (version > kMaterialVersion)
        {
            error = "made by a newer engine version (" + std::to_string(version) + ")";
            return false;
        }

        MaterialAsset result;
        const Json::Value& shader = root["shader"];
        if (shader.isString() && !shader.asString().empty() && shader.asString() != "standard")
        {
            const std::optional<Guid> guid = Guid::Parse(shader.asString());
            if (!guid)
            {
                error = "\"shader\" should be a shader's GUID (32 hex characters)";
                return false;
            }
            result.shader = *guid;
        }

        if (root.isMember("surface"))
        {
            const std::string surface = root["surface"].isString() ? root["surface"].asString() : std::string();
            if (surface == "Cutout")
                result.surface = SurfaceType::Cutout;
            else if (surface != "Opaque")
            {
                error = "\"surface\" should be \"Opaque\" or \"Cutout\"";
                return false;
            }
        }
        if (root.isMember("alphaClip"))
        {
            if (!root["alphaClip"].isNumeric())
            {
                error = "\"alphaClip\" should be a number (0 to 1)";
                return false;
            }
            result.alphaClip = std::clamp(root["alphaClip"].asFloat(), 0.f, 1.f);
        }
        if (root.isMember("copies"))
        {
            if (!root["copies"].isNumeric())
            {
                error = "\"copies\" should be a whole number (1 to " + std::to_string(kMaxDeformCopies) + ")";
                return false;
            }
            result.copies = std::clamp(root["copies"].asInt(), 1, kMaxDeformCopies);
        }
        if (root.isMember("perInstance"))
        {
            if (!root["perInstance"].isBool())
            {
                error = "\"perInstance\" should be true or false";
                return false;
            }
            result.perInstance = root["perInstance"].asBool();
        }
        if (root.isMember("ignoreSurfaceEffect"))
        {
            if (!root["ignoreSurfaceEffect"].isBool())
            {
                error = "\"ignoreSurfaceEffect\" should be true or false";
                return false;
            }
            result.ignoreSurfaceEffect = root["ignoreSurfaceEffect"].asBool();
        }

        if (version < 2)
        {
            // Version 1: the Standard material's own keys, each of the type it always had.
            for (const LegacyMaterialKey& key : LegacyMaterialKeys())
            {
                if (!root.isMember(key.key))
                    continue;
                MaterialValue value;
                if (!ReadValue(key.key, root[key.key], value, error))
                    return false;
                const bool number = key.type == ShaderPropertyType::Float && value.type == ShaderPropertyType::Float;
                if (!number && value.type != key.type)
                {
                    error = std::string("\"") + key.key + (key.type == ShaderPropertyType::Color ? "\" should be three numbers, like [1, 1, 1]"
                        : key.type == ShaderPropertyType::Float ? "\" should be a number" : "\" should be a texture's GUID or \"\"");
                    return false;
                }
                if (key.type == ShaderPropertyType::Texture && value.texture.IsNull())
                    continue;
                result.values[key.property] = value;
            }
        }
        else if (root.isMember("properties") && !ReadMaterialValues(root["properties"], result.values, error))
            return false;

        material = result;
        return true;
    }

    bool WriteMaterialFile(const std::filesystem::path& path, const MaterialAsset& material, std::string& error)
    {
        Json::Value root(Json::objectValue);
        std::string existing;
        if (ReadTextFile(path, existing))
        {
            Json::Value parsed;
            std::string parseError;
            if (ParseJson(existing, parsed, parseError) && parsed.isObject())
                root = parsed;
        }
        for (const LegacyMaterialKey& key : LegacyMaterialKeys())
            root.removeMember(key.key);
        root["version"] = kMaterialVersion;
        root["shader"] = material.shader.ToString();
        root["surface"] = SurfaceTypeName(material.surface);
        root["alphaClip"] = material.alphaClip;
        root["copies"] = material.copies;
        if (material.perInstance)
            root["perInstance"] = true;
        else
            root.removeMember("perInstance");
        if (material.ignoreSurfaceEffect)
            root["ignoreSurfaceEffect"] = true;
        else
            root.removeMember("ignoreSurfaceEffect");
        root["properties"] = MaterialValuesJson(material.values);

        Json::StreamWriterBuilder builder;
        builder["indentation"] = "  ";
        builder["precision"] = 6;   // 0.1, not 0.10000000149011612
        if (!WriteTextFile(path, Json::writeString(builder, root) + "\n"))
        {
            error = "couldn't write " + ToUtf8(path);
            return false;
        }
        return true;
    }
}
