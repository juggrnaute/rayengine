// RayEngine - a game project: a folder of its own, separate from the engine's source, as a Unity
// project is separate from the Unity install.
//
//   MyGame/
//     Project.json   project settings (readable, versioned)
//     Assets/        source files: meshes, textures, materials, later scenes and prefabs.
//                    Versioned in the project's own git repository.
//     Cache/         GPU-ready data derived from Assets. Rebuilt automatically, never edited,
//                    git-ignored (Unity's Library folder).
//     .gitignore     ignores Cache/
//
// Format and rules: docs/assets.md.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "navigation/NavAgentType.h"
#include "project/Guid.h"
#include "project/GameAudio.h"
#include "project/GameGraphics.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ray
{
    inline constexpr const char* kProjectFileName = "Project.json";
    inline constexpr const char* kAssetsFolderName = "Assets";
    inline constexpr const char* kCacheFolderName = "Cache";
    inline constexpr int kProjectVersion = 1;

    class Project
    {
    public:
        // Opens an existing project folder. On failure returns nullopt with an error that says
        // what to do about it.
        static std::optional<Project> Open(const std::filesystem::path& folder, std::string& error);

        // Makes a new project in an empty (or not yet existing) folder: Project.json, Assets/,
        // Cache/ and a .gitignore. Refuses a folder that already has files in it.
        static std::optional<Project> Create(const std::filesystem::path& folder, std::string& error);

        [[nodiscard]] const std::string& Name() const { return m_name; }
        [[nodiscard]] const std::filesystem::path& Root() const { return m_root; }
        [[nodiscard]] std::filesystem::path AssetsFolder() const { return m_root / kAssetsFolderName; }
        [[nodiscard]] std::filesystem::path CacheFolder() const { return m_root / kCacheFolderName; }

        // The game's scenes (game builds GB1, File > Build Settings): by GUID, in order, the first the
        // one the game opens on. "scenes" in Project.json; none listed: every scene of the project
        // counts while playing in the editor (docs/assets.md, "The game's scenes").
        [[nodiscard]] const std::vector<Guid>& GameScenes() const { return m_gameScenes; }
        void SetGameScenes(std::vector<Guid> scenes) { m_gameScenes = std::move(scenes); }
        // Always-loaded prefabs (File > Build Settings): made when the game starts and kept through
        // every scene load, the project's singletons (game managers). "alwaysLoaded" in Project.json.
        [[nodiscard]] const std::vector<Guid>& AlwaysLoaded() const { return m_alwaysLoaded; }
        void SetAlwaysLoaded(std::vector<Guid> prefabs) { m_alwaysLoaded = std::move(prefabs); }
        // The built game's name (File > Build Settings, game builds GB4): its program's file name and
        // its window's title. "gameName" in Project.json; empty: the project's name.
        [[nodiscard]] const std::string& GameName() const { return m_gameName.empty() ? m_name : m_gameName; }
        [[nodiscard]] const std::string& GameNameSetting() const { return m_gameName; }
        void SetGameName(std::string name) { m_gameName = std::move(name); }
        // The built game's icon: a texture asset of the project (PNG, JPG, TGA or BMP), turned into
        // the program's icon. "gameIcon" in Project.json; null: the engine's icon.
        [[nodiscard]] const Guid& GameIcon() const { return m_gameIcon; }
        // The built game's credits (File > Build Settings, project/LicenseReport.h): only the assets whose
        // license asks for attribution, instead of every one with a license (the default). "credits":
        // "attribution" in Project.json.
        [[nodiscard]] bool CreditsAttributionOnly() const { return m_creditsAttributionOnly; }
        void SetCreditsAttributionOnly(bool only) { m_creditsAttributionOnly = only; }
        // The built game's splash shows an installed denoiser plugin's line (render/DenoiserPlugin.h), the default; off:
        // the game's developer shows what the plugin's maker asks for in their own way (2026-12-08).
        // "pluginSplashLine": false in Project.json.
        [[nodiscard]] bool PluginSplashLine() const { return m_pluginSplashLine; }
        void SetPluginSplashLine(bool show) { m_pluginSplashLine = show; }
        void SetGameIcon(Guid icon) { m_gameIcon = icon; }
        // The game's graphics settings the first time a player starts it (File > Build Settings >
        // Graphics; game builds GB5): "graphics" in Project.json. After that, the player's own.
        [[nodiscard]] const GameGraphics& GraphicsDefaults() const { return m_graphics; }
        void SetGraphicsDefaults(const GameGraphics& settings) { m_graphics = settings.Clamped(); }
        // The game's mixing (File > Build Settings > Audio; sound S3b): its own buses, compressors,
        // ducking, the limiter. "audio" in Project.json.
        [[nodiscard]] const GameAudio& Audio() const { return m_audio; }
        void SetAudio(const GameAudio& settings) { m_audio = settings.Clamped(); }
        // Writes Project.json again with the settings above (anything else in it kept as it was).
        // Decision 0017: whether its scenes and prefabs were made (or turned) for objects facing +Z.
        // A project from before (Project.json without "front": "+Z") has its cameras and lights
        // turned once when opened (ProjectContent::TurnToFrontPlusZ), then this is set and saved.
        [[nodiscard]] bool FrontIsPlusZ() const { return m_frontPlusZ; }

        // The sizes of things that walk (AI navigation N1, docs/plans/navigation.md): each gets a
        // navigation mesh. "navigationAgents" in Project.json; none listed: DefaultNavAgentTypes().
        [[nodiscard]] std::vector<NavAgentType> NavAgentTypes() const { return m_navAgents.empty() ? DefaultNavAgentTypes() : m_navAgents; }
        void SetNavAgentTypes(std::vector<NavAgentType> types) { m_navAgents = std::move(types); }
        // Whether the game builds navigation meshes ("navigation": true in Project.json). Off unless a
        // project turns it on (2026-11-23: "is there a way to disable it and avoid the overhead,
        // if a project doesnt need it?"): a game without walking agents spends nothing on it.
        [[nodiscard]] bool NavigationEnabled() const { return m_navigation; }
        void SetNavigationEnabled(bool on) { m_navigation = on; }
        void SetFrontIsPlusZ() { m_frontPlusZ = true; }

        bool Save(std::string& error);

    private:
        std::string m_name;
        std::filesystem::path m_root;
        std::vector<Guid> m_gameScenes;
        std::vector<Guid> m_alwaysLoaded;
        std::string m_gameName;
        Guid m_gameIcon;
        bool m_creditsAttributionOnly = false;
        bool m_pluginSplashLine = true;
        GameGraphics m_graphics;
        GameAudio m_audio;
        bool m_frontPlusZ = false;
        std::vector<NavAgentType> m_navAgents;
        bool m_navigation = false;
        std::string m_fileText;   // (Project.json as read: its other settings kept on Save)
    };
}
