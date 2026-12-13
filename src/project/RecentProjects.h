// RayEngine - the projects opened lately, newest first (File > Open Recent, the start screen), kept
// in the user's own settings folder (not in any project).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <filesystem>
#include <vector>

namespace ray
{
    // The user's settings for the engine itself: Windows %LOCALAPPDATA%\RayEngine, elsewhere
    // $XDG_CONFIG_HOME/rayengine or ~/.config/rayengine. Empty if none of those is known.
    std::filesystem::path UserSettingsFolder();

    class RecentProjects
    {
    public:
        static constexpr size_t kMaxEntries = 10;

        // One project folder per line. A missing file is an empty list.
        void Load(const std::filesystem::path& file);
        bool Save(const std::filesystem::path& file) const;

        // `folder` to the top (moved there if listed).
        void Add(const std::filesystem::path& folder);
        void Remove(const std::filesystem::path& folder);
        [[nodiscard]] const std::vector<std::filesystem::path>& List() const { return m_folders; }

    private:
        std::vector<std::filesystem::path> m_folders;
    };
}
