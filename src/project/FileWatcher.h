// RayEngine - notices files added, changed or removed under a folder, by polling.
//
// Polling (re-listing the folder a couple of times a second) is simple, works the same on every
// OS and can't miss events; if it gets slow on big projects, Windows' change notifications can
// replace it behind the same interface.
//
// Changes are reported once a file has settled: its size and modification time must be the same
// on two polls in a row. Exporters write large files in pieces, and importing half a file
// would fail or, worse, look right and be wrong.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace ray
{
    struct FileState
    {
        uint64_t size = 0;
        int64_t modified = 0;   // last write time, in the file clock's ticks

        friend bool operator==(const FileState&, const FileState&) = default;
    };

    struct FileChange
    {
        enum class Kind { Added, Modified, Removed };
        Kind kind = Kind::Added;
        std::string path;   // relative to the watched folder, with '/' separators
        FileState state;    // the new state (the last known one for Removed)
    };

    // Files the watcher (and so the asset database) never looks at: sidecars, hidden files
    // (".git", ".DS_Store"), temporary and backup files ("~" or ".tmp" endings), and anything
    // inside a folder that is hidden or ends in "~" (Unity's convention for excluded folders) or
    // ".terrain" (a scene's terrain data, the engine's own: decision 0007).
    bool IsIgnoredName(const std::string& name);

    class FileWatcher
    {
    public:
        // includeSidecars: also report .meta files (the asset database watches them for hand
        // edits); otherwise they are ignored like the other names IsIgnoredName lists.
        explicit FileWatcher(std::filesystem::path folder, bool includeSidecars = false);

        // Lists the folder and returns what changed since the last call. The first call reports
        // every file as Added straight away (nothing to wait for at startup); after that, a
        // change is reported once it has settled for one poll. Results are sorted by path.
        //
        // `trusted`: paths (files or folders, relative to the watched folder) the caller has just
        // finished writing itself (the editor's rename, move, copy, delete). Changes under them are
        // reported in this poll without waiting to settle, since nothing is still writing them.
        std::vector<FileChange> Poll(const std::vector<std::string>& trusted = {});

        // The same with a listing made beforehand (on another thread: ScanFolder), so the listing,
        // the slow part on a big project, doesn't hold up a frame (the author's laptop: 33 ms twice a second).
        using Listing = std::unordered_map<std::string, FileState>;
        std::vector<FileChange> PollListed(Listing listing, const std::vector<std::string>& trusted = {});
        // Lists `folder` as Poll does (safe on any thread: it touches nothing of a watcher's).
        static Listing ScanFolder(const std::filesystem::path& folder, bool includeSidecars);
        [[nodiscard]] bool IncludesSidecars() const { return m_includeSidecars; }
        // Polls so far (a listing made before the last one is stale: callers compare).
        [[nodiscard]] uint64_t Polls() const { return m_polls; }

        [[nodiscard]] const std::filesystem::path& Folder() const { return m_folder; }

    private:
        std::unordered_map<std::string, FileState> Scan() const { return ScanFolder(m_folder, m_includeSidecars); }
        uint64_t m_polls = 0;

        std::filesystem::path m_folder;
        std::unordered_map<std::string, FileState> m_reported;   // what callers have been told
        std::unordered_map<std::string, FileState> m_lastScan;   // what the previous poll saw
        bool m_first = true;
        bool m_includeSidecars = false;
    };
}
