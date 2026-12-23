// RayEngine - the asset database: every file in a project's Assets folder, its GUID and type,
// kept in step with the folder as files are added, changed, renamed and removed.
//
// Rules (also in docs/assets.md):
// - A file without a sidecar gets one with a new GUID.
// - A file whose sidecar holds a GUID already in use (a copy pasted with its sidecar) gets a
//   new GUID; the original keeps its own.
// - Renames keep the GUID, whether the sidecar was renamed along with the file (git mv, or by
//   hand) or not (a rename in Explorer, even while the engine was closed). Unpaired files are
//   matched by content: same bytes, same extension, sidecar left behind.
// - A removed file's sidecar is left in place, never deleted by the engine, so restoring the
//   file (git checkout, undo in Explorer) brings back the same GUID. Leftover sidecars are
//   listed as warnings.
// - A sidecar the engine can't read (bad JSON, a merge conflict) is never overwritten: that
//   asset is skipped, with a warning naming the file, until it is fixed.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "project/AssetMeta.h"
#include "project/FileWatcher.h"
#include "project/Guid.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <functional>
#include <vector>

namespace ray
{
    enum class AssetType
    {
        Mesh,       // .fbx .gltf .glb
        Texture,    // .png .tga .jpg .jpeg .exr
        Material,   // .material
        Prefab,     // .prefab
        Scene,      // .scene
        Shader,     // .surface.hlsl: a surface shader (docs/shaders.md)
        Lookup,     // .cube: a colour lookup table (the Colour Lookup post effect)
        Font,       // .ttf .otf: a font (game UI's Text)
        Theme,      // .theme: the game UI's named values (scene/Theme.h)
        Sound,      // .wav .ogg .flac .mp3: a sound (audio/SoundSystem.h, docs/plans/sound.md)
        Code,       // .cpp .h .hpp .inl: the project's code, built into its library (play/CodeBuild)
        Other,      // anything else (a .gltf's .bin buffers, notes, ...): tracked, not imported
    };

    const char* AssetTypeName(AssetType type);
    AssetType AssetTypeFromPath(const std::string& path);
    // A file that is compiled by itself (a .cpp): a project with one has code to build.
    [[nodiscard]] bool IsCodeSource(const std::string& path);

    struct AssetRecord
    {
        Guid guid;
        std::string path;   // relative to Assets/, '/' separators; an engine asset's starts "Engine:/"
        AssetType type = AssetType::Other;
        FileState state;
        uint64_t contentHash = 0;
        std::filesystem::path file;   // an engine asset's file, in the engine's folder (empty: under Assets/)
        TextureImportSettings textureImport;   // a texture's (its sidecar's "import"; AssetMeta.h)
        SoundImportSettings soundImport;       // a sound's
        // One object of a mesh file whose Split objects is on (AssetMeta.h MetaObjects): its path is the
        // file's and the object's name, "Meshes/Props.fbx>Barrel" ('>' can't be in a Windows file name);
        // `parent` the file's GUID. Its state and hash are the file's.
        Guid parent;
        std::string object;
        // Where it came from is recorded in its sidecar ("source"; AssetSource.h). Read with the sidecar.
        bool hasSource = false;
        // A texture's hash as its compressed copies and packs name it (its settings mixed in).
        [[nodiscard]] uint64_t TextureHash() const { return TextureCacheHash(contentHash, textureImport); }
    };

    // The engine's own assets (2026-11-13: the cube and sphere meshes, "the fbx cube and sphere
    // live in the engine, not the project"): in the engine's assets/meshes folder, the same GUIDs in
    // every project, read-only. Each project's database lists them, under paths starting "Engine:/"
    // (a name no file in Assets can have), so a Static Mesh can name them like any mesh.
    inline constexpr const char* kEngineAssetPrefix = "Engine:/";
    struct EngineAsset
    {
        const char* file;   // in the engine's assets folder: "meshes/Cube.fbx"
        Guid guid;
    };
    const std::vector<EngineAsset>& EngineAssets();
    // The engine's cube (1 m, its pivot at the middle of its bottom face, one slot "Cube") and sphere
    // (1 m across, its pivot at its bottom, one slot "Sphere").
    Guid EngineCubeMesh();
    Guid EngineSphereMesh();
    Guid EnginePlaneMesh();
    // Where the engine's assets folder is (the editor sets it at start: next to the program, or the
    // repository's when developing). Unset: no engine assets.
    void SetEngineAssetsFolder(const std::filesystem::path& folder);
    [[nodiscard]] const std::filesystem::path& EngineAssetsFolder();
    [[nodiscard]] inline bool IsEngineAssetPath(const std::string& path) { return path.rfind(kEngineAssetPrefix, 0) == 0; }
    // An asset's file on disk: under `assetsFolder`, or an engine asset's own.
    [[nodiscard]] std::filesystem::path AssetFile(const std::filesystem::path& assetsFolder, const AssetRecord& record);
    // An object's path: "<file>><name>" (AssetRecord::object).
    inline constexpr char kObjectSeparator = '>';
    std::string ObjectAssetPath(const std::string& file, const std::string& object);

    struct AssetEvent
    {
        // SidecarChanged: someone edited the asset's .meta file by hand (a material assignment,
        // say). The engine's own sidecar writes don't count.
        enum class Kind { Added, Changed, Renamed, Removed, SidecarChanged };
        Kind kind = Kind::Added;
        Guid guid;
        std::string path;       // current path (the last path, for Removed)
        std::string oldPath;    // Renamed only
    };

    const char* AssetEventName(AssetEvent::Kind kind);

    class AssetDatabase
    {
    public:
        // assetsFolder: the project's Assets/. hashCacheFile: a derived file in Cache/ that
        // remembers file contents between runs, so renames made while the engine was closed
        // keep their GUIDs (and unchanged files aren't re-read at startup).
        AssetDatabase(std::filesystem::path assetsFolder, std::filesystem::path hashCacheFile);

        // Brings the database up to date with the folder and returns what happened. The first
        // call reads the whole folder; call it again a couple of times a second to pick up
        // changes (see FileWatcher for why changes show up one poll late).
        // `trusted`: Assets-relative paths the editor just wrote itself (see FileWatcher::Poll):
        // their changes are taken at once rather than after the usual settle time.
        std::vector<AssetEvent> Refresh(const std::vector<std::string>& trusted = {});
        // The same from a listing made on another thread (ScanForRefresh), so a frame doesn't wait for
        // the folder to be listed. Null if it's stale (another Refresh came between: it's dropped, and
        // the next listing picks up what it would have); else what happened.
        struct Listing
        {
            FileWatcher::Listing files;
            uint64_t polls = 0;               // the watcher's poll count when it was started
            std::filesystem::path folder;     // what was listed (another project's, opened meanwhile: dropped)
        };
        // What to list, and how: run `scan` on any thread, then hand its result to Refresh.
        [[nodiscard]] std::function<Listing()> ScanForRefresh() const;
        std::optional<std::vector<AssetEvent>> Refresh(Listing listing);

        // ---- A built game's (game builds GB4) ----
        // Its records as they were when it was built (its pack's asset table): nothing is scanned,
        // watched or written, and Refresh reports nothing.
        void SetFrozen(const std::vector<AssetRecord>& records);
        [[nodiscard]] bool Frozen() const { return m_frozen; }
        // Every record (to write a built game's asset table), by path.
        [[nodiscard]] std::vector<AssetRecord> Records() const;

        [[nodiscard]] const AssetRecord* Find(const Guid& guid) const;
        // A texture's import settings changed (the Inspector wrote its sidecar): kept on its record.
        void SetTextureImport(const Guid& guid, const TextureImportSettings& settings);
        // Its source recorded or removed by the editor (shown at once, before the sidecar's change is seen).
        void SetHasSource(const std::string& path, bool hasSource);
        void SetSoundImport(const Guid& guid, const SoundImportSettings& settings);
        [[nodiscard]] const AssetRecord* FindByPath(const std::string& path) const;
        // A mesh file's objects listed again from its sidecar (Split objects): each one's record added, or
        // all removed when it's off. Called after its sidecar's settings or list change.
        void SyncObjects(const Guid& mesh);
        // The project's assets (not the engine's own).
        [[nodiscard]] size_t Count() const { return m_records.size() - m_engineCount; }
        [[nodiscard]] const std::map<std::string, Guid>& Paths() const { return m_byPath; }

        // Tells the database the engine itself is about to write this asset's sidecar (adding
        // material slot names, say), so that write isn't reported as a hand edit.
        void IgnoreNextSidecarChange(const std::string& assetPath) { NoteSelfWritten(assetPath); }

        // Problems found since the last call, each naming the file and what to do.
        std::vector<std::string> TakeWarnings();

    private:
        struct Orphan   // a sidecar whose asset is gone, kept for rename matching
        {
            Guid guid;
            std::string path;   // the asset path it belonged to
            uint64_t contentHash = 0;
            uint64_t size = 0;
            int64_t modified = 0;   // (a file moved with its sidecar keeps its time: its hash is reused, not read again)
        };
        struct CachedHash { FileState state; uint64_t hash = 0; };

        void FindOrphansAtStartup();
        void AddEngineAssets();
        void LoadHashCache();
        void SaveHashCache() const;
        uint64_t HashOf(const std::string& path, const FileState& state);
        bool AddAsset(const FileChange& change, std::vector<AssetEvent>& events);
        std::optional<Orphan> TakeMatchingOrphan(const std::string& path, uint64_t hash, uint64_t size);
        std::filesystem::path Absolute(const std::string& path) const;
        void NoteSelfWritten(const std::string& assetPath) { m_selfWrittenMetas.insert(assetPath + ".meta"); }
        void Warn(std::string message) { m_warnings.push_back(std::move(message)); }

        std::filesystem::path m_folder;
        std::filesystem::path m_hashCacheFile;
        FileWatcher m_watcher;
        std::vector<AssetEvent> RefreshWith(FileWatcher::Listing* listing, const std::vector<std::string>& trusted);
        std::unordered_map<Guid, AssetRecord> m_records;
        std::map<std::string, Guid> m_byPath;
        std::vector<Orphan> m_orphans;
        std::vector<FileChange> m_blocked;                         // skipped for an unreadable sidecar
        std::unordered_set<std::string> m_selfWrittenMetas;        // sidecars we wrote, not to report as edits
        std::unordered_map<std::string, CachedHash> m_hashCache;   // by path, from the last run
        std::unordered_map<Guid, uint64_t> m_cachedHashByGuid;     // for matching startup orphans
        std::vector<std::string> m_warnings;
        bool m_started = false;
        bool m_frozen = false;
        size_t m_engineCount = 0;   // of m_records, the engine's own (AddEngineAssets)
    };

    // A built game's asset table (its pack's Cache/AssetTable.json): each record's path, GUID, type,
    // content hash and size (what the mesh cache's key needs; the source meshes aren't in the pack).
    std::string FormatAssetTable(const std::vector<AssetRecord>& records);
    bool ParseAssetTable(const std::string& text, std::vector<AssetRecord>& records, std::string& error);
}
