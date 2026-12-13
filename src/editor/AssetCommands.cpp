// RayEngine - commands that edit asset files.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/AssetCommands.h"

#include <sstream>

#include <algorithm>
#include <cmath>

namespace ray
{
    bool SameMaterial(const MaterialAsset& a, const MaterialAsset& b)
    {
        return a.shader == b.shader && a.surface == b.surface && a.alphaClip == b.alphaClip && a.copies == b.copies && a.perInstance == b.perInstance
            && a.ignoreSurfaceEffect == b.ignoreSurfaceEffect && a.values == b.values;
    }

    static float ToDisplay(float v)
    {
        v = std::clamp(v, 0.f, 1.f);
        return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.f / 2.4f) - 0.055f;
    }

    static float ToLinear(float v)
    {
        v = std::clamp(v, 0.f, 1.f);
        return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
    }

    donut::math::float3 LinearToDisplay(const donut::math::float3& linear)
    {
        return { ToDisplay(linear.x), ToDisplay(linear.y), ToDisplay(linear.z) };
    }

    donut::math::float3 DisplayToLinear(const donut::math::float3& display)
    {
        return { ToLinear(display.x), ToLinear(display.y), ToLinear(display.z) };
    }

    static Json::Value MaterialJson(const MaterialAsset& material)
    {
        Json::Value value;
        value["shader"] = material.shader.ToString();
        value["surface"] = SurfaceTypeName(material.surface);
        value["alphaClip"] = material.alphaClip;
        value["copies"] = material.copies;
        value["perInstance"] = material.perInstance;
        value["ignoreSurfaceEffect"] = material.ignoreSurfaceEffect;
        value["properties"] = MaterialValuesJson(material.values);
        return value;
    }

    Json::Value SetMaterialCommand::Describe() const
    {
        Json::Value value;
        value["command"] = "setMaterial";
        value["material"] = m_material.ToString();
        value["values"] = MaterialJson(m_after);
        return value;
    }

    bool SetMaterialCommand::Do(EditorScene& scene)
    {
        (void)scene;
        if (SameMaterial(m_before, m_after))
            return false;
        return m_write && m_write(m_material, m_after);
    }

    void SetMaterialCommand::Undo(EditorScene& scene)
    {
        (void)scene;
        if (m_write)
            m_write(m_material, m_before);
    }

    bool SetMaterialCommand::Absorb(const Command& newer)
    {
        const auto* other = dynamic_cast<const SetMaterialCommand*>(&newer);
        if (!other || other->m_material != m_material)
            return false;
        m_after = other->m_after;
        return true;
    }

    Json::Value SetThemeCommand::Describe() const
    {
        Json::Value value;
        value["command"] = "setTheme";
        value["theme"] = m_theme.ToString();
        std::string error;
        Json::Value values;
        Json::CharReaderBuilder builder;
        std::istringstream in(FormatTheme(m_after));
        if (Json::parseFromStream(builder, in, &values, &error))
            value["values"] = values["values"];
        return value;
    }

    bool SetThemeCommand::Do(EditorScene& scene)
    {
        (void)scene;
        if (FormatTheme(m_before) == FormatTheme(m_after))
            return false;
        return m_write && m_write(m_theme, m_after);
    }

    void SetThemeCommand::Undo(EditorScene& scene)
    {
        (void)scene;
        if (m_write)
            m_write(m_theme, m_before);
    }

    bool SetThemeCommand::Absorb(const Command& newer)
    {
        const auto* other = dynamic_cast<const SetThemeCommand*>(&newer);
        if (!other || other->m_theme != m_theme)
            return false;
        m_after = other->m_after;
        return true;
    }

    Json::Value SetMeshMaterialsCommand::Describe() const
    {
        Json::Value value;
        value["command"] = "setMeshMaterials";
        value["mesh"] = m_mesh.ToString();
        Json::Value slots(Json::objectValue);
        for (const auto& [slot, guid] : m_after.slots)
            slots[slot] = guid.IsNull() ? std::string() : guid.ToString();
        value["materials"] = slots;
        return value;
    }

    bool SetMeshMaterialsCommand::Do(EditorScene& scene)
    {
        (void)scene;
        if (m_before == m_after)
            return false;
        return m_write && m_write(m_mesh, m_after);
    }

    void SetMeshMaterialsCommand::Undo(EditorScene& scene)
    {
        (void)scene;
        if (m_write)
            m_write(m_mesh, m_before);
    }

    Json::Value SetMeshImportCommand::Describe() const
    {
        Json::Value value;
        value["command"] = "setMeshImport";
        value["mesh"] = m_mesh.ToString();
        value["pivot"] = m_after.pivotBottomCentre ? "bottomCentre" : "asAuthored";
        return value;
    }

    bool SetMeshImportCommand::Do(EditorScene& scene)
    {
        (void)scene;
        return !(m_before == m_after) && m_write && m_write(m_mesh, m_after);
    }

    void SetMeshImportCommand::Undo(EditorScene& scene)
    {
        (void)scene;
        if (m_write)
            m_write(m_mesh, m_before);
    }

    Json::Value SetMeshHumanoidCommand::Describe() const
    {
        Json::Value value;
        value["command"] = "setMeshHumanoid";
        value["mesh"] = m_mesh.ToString();
        Json::Value parts(Json::objectValue);
        for (const auto& [part, bone] : m_after.parts)
            parts[part] = bone;
        value["humanoid"] = parts;
        return value;
    }

    bool SetMeshHumanoidCommand::Do(EditorScene& scene)
    {
        (void)scene;
        if (m_before == m_after)
            return false;
        return m_write && m_write(m_mesh, m_after);
    }

    void SetMeshHumanoidCommand::Undo(EditorScene& scene)
    {
        (void)scene;
        if (m_write)
            m_write(m_mesh, m_before);
    }

    Json::Value SetMeshEventsCommand::Describe() const
    {
        Json::Value value;
        value["command"] = "setMeshEvents";
        value["mesh"] = m_mesh.ToString();
        Json::Value clips(Json::objectValue);
        for (const auto& [clip, list] : m_after.clips)
        {
            Json::Value items(Json::arrayValue);
            for (const MetaEvent& event : list)
            {
                Json::Value item(Json::objectValue);
                item["name"] = event.name;
                item["time"] = double(event.time);
                items.append(item);
            }
            clips[clip] = items;
        }
        value["events"] = clips;
        return value;
    }

    bool SetMeshEventsCommand::Do(EditorScene& scene)
    {
        (void)scene;
        if (m_before == m_after)
            return false;
        return m_write && m_write(m_mesh, m_after);
    }

    void SetMeshEventsCommand::Undo(EditorScene& scene)
    {
        (void)scene;
        if (m_write)
            m_write(m_mesh, m_before);
    }

    Json::Value SetTextureImportCommand::Describe() const
    {
        Json::Value value;
        value["command"] = "setTextureImport";
        value["texture"] = m_texture.ToString();
        value["import"] = TextureImportJson(m_after);
        return value;
    }

    bool SetTextureImportCommand::Do(EditorScene& scene)
    {
        (void)scene;
        if (m_before == m_after)
            return false;
        return m_write && m_write(m_texture, m_after);
    }

    void SetTextureImportCommand::Undo(EditorScene& scene)
    {
        (void)scene;
        if (m_write)
            m_write(m_texture, m_before);
    }

    Json::Value SetSoundImportCommand::Describe() const
    {
        Json::Value value;
        value["command"] = "setSoundImport";
        value["sound"] = m_sound.ToString();
        value["import"] = SoundImportJson(m_after);
        return value;
    }

    bool SetSoundImportCommand::Do(EditorScene& scene)
    {
        (void)scene;
        if (m_before == m_after)
            return false;
        return m_write && m_write(m_sound, m_after);
    }

    void SetSoundImportCommand::Undo(EditorScene& scene)
    {
        (void)scene;
        if (m_write)
            m_write(m_sound, m_before);
    }
}
