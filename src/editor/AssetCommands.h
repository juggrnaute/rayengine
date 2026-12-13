// RayEngine - commands that edit asset files from the Inspector (Milestone 1, step 8b): a
// material's values and textures, and a mesh's material assignments (its sidecar). Each writes the
// file at once (as prefab mode's Auto Save does), so the scene's instances update through the usual
// asset watch; undo writes the earlier version back. They don't change the scene file, so they
// never mark the scene unsaved.
//
// Assets are named by GUID and written through a callback that finds their current path, so a
// step still applies after the asset was renamed or moved. No window or GPU: covered by tests.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/MaterialAsset.h"
#include "editor/Commands.h"
#include "project/AssetMeta.h"
#include "scene/Theme.h"

#include <functional>

namespace ray
{
    [[nodiscard]] bool SameMaterial(const MaterialAsset& a, const MaterialAsset& b);

    // Material colours are stored linear (the glTF rule: what the shader multiplies by) but picked
    // as they look on screen (sRGB), as Unity's colour fields do; a mid grey picked as 128 is
    // stored as about 0.216.
    [[nodiscard]] donut::math::float3 LinearToDisplay(const donut::math::float3& linear);
    [[nodiscard]] donut::math::float3 DisplayToLinear(const donut::math::float3& display);

    // Sets a material's values (one field, or a whole version: a revert). A drag of one field is
    // one undo step (the same non-zero gesture key).
    class SetMaterialCommand : public Command
    {
    public:
        // Writes a version to the material's file. False if it couldn't (the Console says why).
        using Write = std::function<bool(const Guid& material, const MaterialAsset& data)>;

        // `what`: the field, for the Edit menu ("Roughness"); `asset`: the material's name.
        SetMaterialCommand(Guid material, std::string asset, MaterialAsset before, MaterialAsset after, std::string what, uint64_t gesture,
            Write write)
            : m_material(material), m_asset(std::move(asset)), m_before(before), m_after(after), m_what(std::move(what)), m_gesture(gesture),
              m_write(std::move(write)) {}

        std::string Name() const override { return "Edit " + m_what + " of " + m_asset; }
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;
        bool ChangesScene() const override { return false; }
        uint64_t MergeKey() const override { return m_gesture; }
        bool Absorb(const Command& newer) override;

        [[nodiscard]] const MaterialAsset& After() const { return m_after; }

    private:
        Guid m_material;
        std::string m_asset;
        MaterialAsset m_before;
        MaterialAsset m_after;
        std::string m_what;
        uint64_t m_gesture;
        Write m_write;
    };

    // Sets a Theme's values (game UI U4b): one value changed, added, renamed or removed. A drag of one
    // value is one undo step (the same non-zero gesture key).
    class SetThemeCommand : public Command
    {
    public:
        using Write = std::function<bool(const Guid& theme, const ThemeData& data)>;

        SetThemeCommand(Guid theme, std::string asset, ThemeData before, ThemeData after, std::string what, uint64_t gesture, Write write)
            : m_theme(theme), m_asset(std::move(asset)), m_before(std::move(before)), m_after(std::move(after)), m_what(std::move(what)),
              m_gesture(gesture), m_write(std::move(write)) {}

        std::string Name() const override { return m_what + " in " + m_asset; }
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;
        bool ChangesScene() const override { return false; }
        uint64_t MergeKey() const override { return m_gesture; }
        bool Absorb(const Command& newer) override;

    private:
        Guid m_theme;
        std::string m_asset;
        ThemeData m_before;
        ThemeData m_after;
        std::string m_what;
        uint64_t m_gesture;
        Write m_write;
    };

    // Sets which material asset a mesh's slots use by default (its sidecar's "materials").
    class SetMeshMaterialsCommand : public Command
    {
    public:
        using Write = std::function<bool(const Guid& mesh, const MetaMaterials& assignments)>;

        SetMeshMaterialsCommand(Guid mesh, std::string asset, MetaMaterials before, MetaMaterials after, std::string what, Write write)
            : m_mesh(mesh), m_asset(std::move(asset)), m_before(std::move(before)), m_after(std::move(after)), m_what(std::move(what)),
              m_write(std::move(write)) {}

        std::string Name() const override { return m_what + " of " + m_asset; }
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;
        bool ChangesScene() const override { return false; }

    private:
        Guid m_mesh;
        std::string m_asset;
        MetaMaterials m_before;
        MetaMaterials m_after;
        std::string m_what;
        Write m_write;
    };

    // A mesh file's import settings (Pivot), in its sidecar.
    class SetMeshImportCommand : public Command
    {
    public:
        using Write = std::function<bool(const Guid& mesh, const MeshImportSettings& settings)>;

        SetMeshImportCommand(Guid mesh, std::string asset, MeshImportSettings before, MeshImportSettings after, Write write)
            : m_mesh(mesh), m_asset(std::move(asset)), m_before(before), m_after(after), m_write(std::move(write)) {}

        std::string Name() const override { return "Set Pivot of " + m_asset; }
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;
        bool ChangesScene() const override { return false; }

    private:
        Guid m_mesh;
        std::string m_asset;
        MeshImportSettings m_before;
        MeshImportSettings m_after;
        Write m_write;
    };

    // Animation A5: sets which bone is each body part of a mesh file, where picked by hand (its
    // sidecar's "humanoid").
    class SetMeshHumanoidCommand : public Command
    {
    public:
        using Write = std::function<bool(const Guid& mesh, const MetaHumanoid& choices)>;

        SetMeshHumanoidCommand(Guid mesh, std::string asset, MetaHumanoid before, MetaHumanoid after, std::string what, Write write)
            : m_mesh(mesh), m_asset(std::move(asset)), m_before(std::move(before)), m_after(std::move(after)), m_what(std::move(what)),
              m_write(std::move(write)) {}

        std::string Name() const override { return m_what + " of " + m_asset; }
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;
        bool ChangesScene() const override { return false; }

    private:
        Guid m_mesh;
        std::string m_asset;
        MetaHumanoid m_before;
        MetaHumanoid m_after;
        std::string m_what;
        Write m_write;
    };

    // A sound's import settings (Loading: its sidecar's "import", S4a).
    class SetSoundImportCommand : public Command
    {
    public:
        using Write = std::function<bool(const Guid& sound, const SoundImportSettings& settings)>;

        SetSoundImportCommand(Guid sound, std::string asset, SoundImportSettings before, SoundImportSettings after, Write write)
            : m_sound(sound), m_asset(std::move(asset)), m_before(before), m_after(after), m_write(std::move(write)) {}

        std::string Name() const override { return "Loading of " + m_asset; }
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;
        bool ChangesScene() const override { return false; }

    private:
        Guid m_sound;
        std::string m_asset;
        SoundImportSettings m_before;
        SoundImportSettings m_after;
        Write m_write;
    };

    // A texture's import settings (Flip Green, Max Size: its sidecar's "import", 2026-11-18).
    class SetTextureImportCommand : public Command
    {
    public:
        using Write = std::function<bool(const Guid& texture, const TextureImportSettings& settings)>;

        SetTextureImportCommand(Guid texture, std::string asset, TextureImportSettings before, TextureImportSettings after, Write write)
            : m_texture(texture), m_asset(std::move(asset)), m_before(before), m_after(after), m_write(std::move(write)) {}

        std::string Name() const override { return "Import Settings of " + m_asset; }
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;
        bool ChangesScene() const override { return false; }

    private:
        Guid m_texture;
        std::string m_asset;
        TextureImportSettings m_before;
        TextureImportSettings m_after;
        Write m_write;
    };

    // Animation A6b: sets a mesh file's clips' events (its sidecar's "events").
    class SetMeshEventsCommand : public Command
    {
    public:
        using Write = std::function<bool(const Guid& mesh, const MetaEvents& events)>;

        SetMeshEventsCommand(Guid mesh, std::string asset, MetaEvents before, MetaEvents after, std::string what, Write write)
            : m_mesh(mesh), m_asset(std::move(asset)), m_before(std::move(before)), m_after(std::move(after)), m_what(std::move(what)),
              m_write(std::move(write)) {}

        std::string Name() const override { return m_what + " of " + m_asset; }
        Json::Value Describe() const override;
        bool Do(EditorScene& scene) override;
        void Undo(EditorScene& scene) override;
        bool ChangesScene() const override { return false; }

    private:
        Guid m_mesh;
        std::string m_asset;
        MetaEvents m_before;
        MetaEvents m_after;
        std::string m_what;
        Write m_write;
    };
}
