// RayEngine - polling file watcher.
// Copyright (c) 2026 RayEngine contributors.

#include "project/FileWatcher.h"
#include "project/AssetMeta.h"

#include <algorithm>
#include <system_error>

namespace fs = std::filesystem;

namespace ray
{
    static bool EndsWith(const std::string& text, const std::string& suffix)
    {
        return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
    }

    bool IsIgnoredName(const std::string& name)
    {
        return name.empty() || name[0] == '.' || name.back() == '~' || EndsWith(name, kMetaExtension)
            || EndsWith(name, ".tmp")
            || EndsWith(name, ".terrain");   // (a scene's terrain data folder: the engine's own, decision 0007)
    }

    FileWatcher::FileWatcher(fs::path folder, bool includeSidecars)
        : m_folder(std::move(folder))
        , m_includeSidecars(includeSidecars)
    {
    }

    FileWatcher::Listing FileWatcher::ScanFolder(const fs::path& folder, bool includeSidecars)
    {
        const fs::path& m_folder = folder;   // (as it read when it was a member)
        const bool m_includeSidecars = includeSidecars;
        std::unordered_map<std::string, FileState> files;
        std::error_code ec;
        // Files can vanish while we list them (an exporter swapping a temp file into place), so
        // every filesystem call takes an error code and a failure just skips that entry.
        fs::recursive_directory_iterator it(m_folder, fs::directory_options::skip_permission_denied, ec);
        const fs::recursive_directory_iterator end;
        for (; !ec && it != end; it.increment(ec))
        {
            const std::string name = ToUtf8(it->path().filename());
            std::error_code entryEc;
            if (it->is_directory(entryEc))
            {
                if (IsIgnoredName(name))
                    it.disable_recursion_pending();
                continue;
            }
            const bool sidecar = m_includeSidecars && EndsWith(name, kMetaExtension) && name[0] != '.';
            if ((IsIgnoredName(name) && !sidecar) || !it->is_regular_file(entryEc))
                continue;

            FileState state;
            state.size = it->file_size(entryEc);
            if (entryEc)
                continue;
            state.modified = int64_t(it->last_write_time(entryEc).time_since_epoch().count());
            if (entryEc)
                continue;
            files[ToUtf8(fs::relative(it->path(), m_folder, entryEc))] = state;
        }
        return files;
    }

    // `path` is `trusted`, inside it, or its sidecar.
    static bool IsTrusted(const std::string& path, const std::vector<std::string>& trusted)
    {
        for (const std::string& root : trusted)
            if (!root.empty() && path.compare(0, root.size(), root) == 0
                && (path.size() == root.size() || path[root.size()] == '/' || path.compare(root.size(), std::string::npos, ".meta") == 0))
                return true;
        return false;
    }

    std::vector<FileChange> FileWatcher::Poll(const std::vector<std::string>& trusted)
    {
        return PollListed(Scan(), trusted);
    }

    std::vector<FileChange> FileWatcher::PollListed(Listing current, const std::vector<std::string>& trusted)
    {
        ++m_polls;
        std::vector<FileChange> changes;

        if (m_first)
        {
            for (const auto& [path, state] : current)
                changes.push_back({ FileChange::Kind::Added, path, state });
            m_reported = current;
            m_first = false;
        }
        else
        {
            // Added or modified, once it looks the same as on the previous poll.
            for (const auto& [path, state] : current)
            {
                auto reported = m_reported.find(path);
                if (reported != m_reported.end() && reported->second == state)
                    continue;
                auto previous = m_lastScan.find(path);
                if ((previous == m_lastScan.end() || !(previous->second == state)) && !IsTrusted(path, trusted))
                    continue;   // still changing (or just appeared): wait a poll
                changes.push_back({ reported == m_reported.end() ? FileChange::Kind::Added : FileChange::Kind::Modified, path, state });
                m_reported[path] = state;
            }
            // Removed, once it has been gone for two polls (a rename shows up as a removal and an
            // addition; waiting the same time for both lets the caller pair them up).
            for (auto it = m_reported.begin(); it != m_reported.end();)
            {
                if (!current.count(it->first) && (!m_lastScan.count(it->first) || IsTrusted(it->first, trusted)))
                {
                    changes.push_back({ FileChange::Kind::Removed, it->first, it->second });
                    it = m_reported.erase(it);
                }
                else
                    ++it;
            }
        }

        m_lastScan = std::move(current);
        std::sort(changes.begin(), changes.end(), [](const FileChange& a, const FileChange& b) { return a.path < b.path; });
        return changes;
    }
}
