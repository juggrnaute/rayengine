// RayEngine - the projects opened lately.
// Copyright (c) 2026 RayEngine contributors.

#include "project/RecentProjects.h"
#include "project/AssetMeta.h"

#include <algorithm>
#include <cstdlib>
#include <sstream>

namespace ray
{
    namespace fs = std::filesystem;

    fs::path UserSettingsFolder()
    {
#ifdef _WIN32
        if (const wchar_t* local = _wgetenv(L"LOCALAPPDATA"); local && *local)
            return fs::path(local) / "RayEngine";
#else
        if (const char* config = std::getenv("XDG_CONFIG_HOME"); config && *config)
            return fs::path(config) / "rayengine";
        if (const char* home = std::getenv("HOME"); home && *home)
            return fs::path(home) / ".config" / "rayengine";
#endif
        return {};
    }

    static bool Same(const fs::path& a, const fs::path& b)
    {
        return a.lexically_normal().generic_string() == b.lexically_normal().generic_string();
    }

    void RecentProjects::Load(const fs::path& file)
    {
        m_folders.clear();
        std::string text;
        if (!ReadTextFile(file, text))
            return;
        std::istringstream lines(text);
        std::string line;
        while (std::getline(lines, line) && m_folders.size() < kMaxEntries)
        {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
                line.pop_back();
            if (!line.empty())
                m_folders.push_back(FromUtf8(line));
        }
    }

    bool RecentProjects::Save(const fs::path& file) const
    {
        std::error_code ec;
        fs::create_directories(file.parent_path(), ec);
        std::string text;
        for (const fs::path& folder : m_folders)
            text += ToUtf8(folder) + "\n";
        return WriteTextFile(file, text);
    }

    void RecentProjects::Add(const fs::path& folder)
    {
        Remove(folder);
        m_folders.insert(m_folders.begin(), folder.lexically_normal());
        if (m_folders.size() > kMaxEntries)
            m_folders.resize(kMaxEntries);
    }

    void RecentProjects::Remove(const fs::path& folder)
    {
        m_folders.erase(std::remove_if(m_folders.begin(), m_folders.end(), [&](const fs::path& f) { return Same(f, folder); }),
            m_folders.end());
    }
}
