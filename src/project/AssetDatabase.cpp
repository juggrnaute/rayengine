// RayEngine - the asset database.
// Copyright (c) 2026 RayEngine contributors.

#include "project/AssetDatabase.h"
#include "project/AssetSource.h"
#include "project/AssetMeta.h"

#include <json/json.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <set>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

namespace ray
{
    const char* AssetTypeName(AssetType type)
    {
        switch (type)
        {
        case AssetType::Mesh: return "mesh";
        case AssetType::Texture: return "texture";
        case AssetType::Material: return "material";
        case AssetType::Prefab: return "prefab";
        case AssetType::Scene: return "scene";
        case AssetType::Shader: return "shader";
        case AssetType::Lookup: return "colour lookup";
        case AssetType::Font: return "font";
        case AssetType::Theme: return "theme";
        case AssetType::Code: return "code";
        case AssetType::Sound: return "sound";
        default: return "other";
        }
    }

    static std::string LowerExtension(const std::string& path)
    {
        std::string ext = ToUtf8(FromUtf8(path).extension());
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        return ext;
    }

    AssetType AssetTypeFromPath(const std::string& path)
    {
        // An object of a mesh file ("Props.fbx>Barrel"): a mesh.
        if (const size_t object = path.rfind(kObjectSeparator); object != std::string::npos)
            return AssetTypeFromPath(path.substr(0, object));
        const std::string ext = LowerExtension(path);
        if (ext == ".fbx" || ext == ".gltf" || ext == ".glb" || ext == ".hair")
            return AssetType::Mesh;
        if (ext == ".png" || ext == ".tga" || ext == ".jpg" || ext == ".jpeg" || ext == ".exr" || ext == ".dds")
            return AssetType::Texture;
        if (ext == ".material")
            return AssetType::Material;
        if (ext == ".prefab")
            return AssetType::Prefab;
        if (ext == ".scene")
            return AssetType::Scene;
        if (ext == ".cube")
            return AssetType::Lookup;
        if (ext == ".ttf" || ext == ".otf")
            return AssetType::Font;
        if (ext == ".cpp" || ext == ".h" || ext == ".hpp" || ext == ".inl")
            return AssetType::Code;
        if (ext == ".theme")
            return AssetType::Theme;
        if (ext == ".wav" || ext == ".ogg" || ext == ".flac" || ext == ".mp3")
            return AssetType::Sound;
        if (ext == ".hlsl")
        {
            std::string lower = path;
            for (char& c : lower)
                c = char(std::tolower(static_cast<unsigned char>(c)));
            if (lower.size() >= 13 && lower.compare(lower.size() - 13, 13, ".surface.hlsl") == 0)
                return AssetType::Shader;
        }
        return AssetType::Other;
    }

    bool IsCodeSource(const std::string& path) { return LowerExtension(path) == ".cpp"; }

    const char* AssetEventName(AssetEvent::Kind kind)
    {
        switch (kind)
        {
        case AssetEvent::Kind::Added: return "added";
        case AssetEvent::Kind::Changed: return "changed";
        case AssetEvent::Kind::Renamed: return "renamed";
        case AssetEvent::Kind::SidecarChanged: return "sidecar changed";
        default: return "removed";
        }
    }

    // 64-bit FNV-1a over the file's bytes. Only used to recognise the same file under a new
    // name, not for security, so a simple hash is enough.
    static uint64_t HashFile(const fs::path& path, bool& ok)
    {
        std::ifstream file(path, std::ios::binary);
        ok = bool(file);
        uint64_t hash = 0xcbf29ce484222325ull;
        std::vector<char> buffer(1 << 20);
        while (file)
        {
            file.read(buffer.data(), std::streamsize(buffer.size()));
            const std::streamsize count = file.gcount();
            for (std::streamsize i = 0; i < count; ++i)
            {
                hash ^= uint8_t(buffer[size_t(i)]);
                hash *= 0x100000001b3ull;
            }
        }
        ok = ok && !file.bad();
        return hash;
    }

    namespace
    {
        fs::path& EngineFolder()
        {
            static fs::path folder;
            return folder;
        }
    }

    const std::vector<EngineAsset>& EngineAssets()
    {
        static const std::vector<EngineAsset> assets = {
            { "meshes/Cube.fbx", EngineCubeMesh() },
            { "meshes/Sphere.fbx", EngineSphereMesh() },
            { "meshes/Plane.fbx", EnginePlaneMesh() },
        };
        return assets;
    }

    Guid EngineCubeMesh() { return Guid::Parse("e1e1ca5e00c0be0000000000000c0be1").value(); }
    Guid EngineSphereMesh() { return Guid::Parse("e1e1ca5e005be0e000000000005be0e1").value(); }
    Guid EnginePlaneMesh() { return Guid::Parse("e1e1ca5e00b1a0e00000000000b1a0e1").value(); }

    void SetEngineAssetsFolder(const fs::path& folder) { EngineFolder() = folder; }
    const fs::path& EngineAssetsFolder() { return EngineFolder(); }

    fs::path AssetFile(const fs::path& assetsFolder, const AssetRecord& record)
    {
        if (!record.file.empty())
            return record.file;
        // (An object of a mesh file: the file's.)
        const size_t object = record.object.empty() ? std::string::npos : record.path.rfind(kObjectSeparator);
        return assetsFolder / FromUtf8(object == std::string::npos ? record.path : record.path.substr(0, object));
    }

    std::string ObjectAssetPath(const std::string& file, const std::string& object)
    {
        return file + kObjectSeparator + object;
    }

    void AssetDatabase::SyncObjects(const Guid& mesh)
    {
        for (auto it = m_records.begin(); it != m_records.end();)
        {
            if (it->second.parent == mesh && !it->second.object.empty())
            {
                m_byPath.erase(it->second.path);
                it = m_records.erase(it);
            }
            else
                ++it;
        }
        const auto file = m_records.find(mesh);
        if (file == m_records.end() || file->second.type != AssetType::Mesh || !file->second.object.empty() || !file->second.file.empty())
            return;
        const fs::path meta = MetaPathFor(Absolute(file->second.path));
        MeshImportSettings settings;
        MetaObjects objects;
        std::string error;
        if (!ReadMetaMeshImport(meta, settings, error) || !settings.splitObjects || !ReadMetaObjects(meta, objects, error))
            return;
        const AssetRecord parent = file->second;
        for (const auto& [name, guid] : objects.objects)
        {
            if (m_records.count(guid))
                continue;   // (taken: a copied sidecar's; its objects get theirs when it's listed again)
            AssetRecord record = parent;
            record.guid = guid;
            record.path = ObjectAssetPath(parent.path, name);
            record.parent = parent.guid;
            record.object = name;
            m_byPath[record.path] = guid;
            m_records[guid] = std::move(record);
        }
    }

    AssetDatabase::AssetDatabase(fs::path assetsFolder, fs::path hashCacheFile)
        : m_folder(std::move(assetsFolder))
        , m_hashCacheFile(std::move(hashCacheFile))
        , m_watcher(m_folder, true)
    {
        AddEngineAssets();
    }

    void AssetDatabase::AddEngineAssets()
    {
        // Listed once (they don't change while the engine runs), not watched.
        if (EngineAssetsFolder().empty())
            return;
        for (const EngineAsset& asset : EngineAssets())
        {
            const fs::path file = EngineAssetsFolder() / asset.file;
            std::error_code ec;
            if (!fs::exists(file, ec))
                continue;
            AssetRecord record;
            record.guid = asset.guid;
            record.path = std::string(kEngineAssetPrefix) + fs::path(asset.file).filename().string();
            record.type = AssetTypeFromPath(record.path);
            record.file = file;
            record.state.size = uint64_t(fs::file_size(file, ec));
            bool ok = false;
            record.contentHash = HashFile(file, ok);
            m_records[record.guid] = record;
            m_byPath[record.path] = record.guid;
            ++m_engineCount;
        }
    }

    const AssetRecord* AssetDatabase::Find(const Guid& guid) const
    {
        auto it = m_records.find(guid);
        return it != m_records.end() ? &it->second : nullptr;
    }

    const AssetRecord* AssetDatabase::FindByPath(const std::string& path) const
    {
        auto it = m_byPath.find(path);
        return it != m_byPath.end() ? Find(it->second) : nullptr;
    }

    fs::path AssetDatabase::Absolute(const std::string& path) const
    {
        return m_folder / FromUtf8(path);
    }

    std::vector<std::string> AssetDatabase::TakeWarnings()
    {
        return std::exchange(m_warnings, {});
    }

    uint64_t AssetDatabase::HashOf(const std::string& path, const FileState& state)
    {
        auto cached = m_hashCache.find(path);
        if (cached != m_hashCache.end() && cached->second.state == state)
            return cached->second.hash;
        bool ok = false;
        const uint64_t hash = HashFile(Absolute(path), ok);
        return ok ? hash : 0;
    }

    void AssetDatabase::LoadHashCache()
    {
        std::string text;
        if (!ReadTextFile(m_hashCacheFile, text))
            return;
        Json::Value root;
        std::string error;
        Json::CharReaderBuilder builder;
        std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
        if (!reader->parse(text.data(), text.data() + text.size(), &root, &error) || !root["files"].isArray())
            return;   // derived data: if it's unreadable, it just gets rebuilt
        for (const Json::Value& file : root["files"])
        {
            if (!file["path"].isString() || !file["hash"].isString())
                continue;
            CachedHash entry;
            entry.state.size = file["size"].asUInt64();
            entry.state.modified = file["modified"].asInt64();
            entry.hash = std::strtoull(file["hash"].asCString(), nullptr, 16);
            m_hashCache[file["path"].asString()] = entry;
            if (const auto guid = Guid::Parse(file["guid"].asString()))
                m_cachedHashByGuid[*guid] = entry.hash;
        }
    }

    void AssetDatabase::SaveHashCache() const
    {
        Json::Value root(Json::objectValue);
        root["version"] = 1;
        root["note"] = "Derived by RayEngine; safe to delete.";
        Json::Value& files = root["files"] = Json::Value(Json::arrayValue);
        for (const auto& [path, guid] : m_byPath)
        {
            const AssetRecord& record = m_records.at(guid);
            Json::Value file(Json::objectValue);
            file["path"] = path;
            file["guid"] = guid.ToString();
            file["size"] = Json::UInt64(record.state.size);
            file["modified"] = Json::Int64(record.state.modified);
            char hash[17];
            std::snprintf(hash, sizeof(hash), "%016llx", (unsigned long long)record.contentHash);
            file["hash"] = hash;
            files.append(file);
        }
        std::error_code ec;
        fs::create_directories(m_hashCacheFile.parent_path(), ec);
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "";
        WriteTextFile(m_hashCacheFile, Json::writeString(builder, root));
    }

    void AssetDatabase::FindOrphansAtStartup()
    {
        std::error_code ec;
        fs::recursive_directory_iterator it(m_folder, fs::directory_options::skip_permission_denied, ec);
        const fs::recursive_directory_iterator end;
        for (; !ec && it != end; it.increment(ec))
        {
            std::error_code entryEc;
            const std::string name = ToUtf8(it->path().filename());
            if (it->is_directory(entryEc))
            {
                if (IsIgnoredName(name))
                    it.disable_recursion_pending();
                continue;
            }
            if (it->path().extension() != kMetaExtension || name[0] == '.')
                continue;

            fs::path assetPath = it->path();
            assetPath.replace_extension();   // SM_Rock.fbx.meta -> SM_Rock.fbx
            if (fs::exists(assetPath, entryEc))
                continue;

            Guid guid;
            std::string error;
            if (ReadMetaGuid(it->path(), guid, error) != MetaReadResult::Ok)
                continue;
            Orphan orphan;
            orphan.guid = guid;
            orphan.path = ToUtf8(fs::relative(assetPath, m_folder, entryEc));
            auto hash = m_cachedHashByGuid.find(guid);
            orphan.contentHash = hash != m_cachedHashByGuid.end() ? hash->second : 0;
            auto cached = m_hashCache.find(orphan.path);
            orphan.size = cached != m_hashCache.end() ? cached->second.state.size : 0;
            m_orphans.push_back(orphan);
        }
    }

    std::optional<AssetDatabase::Orphan> AssetDatabase::TakeMatchingOrphan(const std::string& path, uint64_t hash, uint64_t size)
    {
        if (hash == 0)
            return std::nullopt;
        const std::string ext = LowerExtension(path);
        for (auto it = m_orphans.begin(); it != m_orphans.end(); ++it)
        {
            if (it->contentHash == hash && it->size == size && LowerExtension(it->path) == ext)
            {
                Orphan orphan = *it;
                m_orphans.erase(it);
                return orphan;
            }
        }
        return std::nullopt;
    }

    // Registers a file the watcher reported as added. Returns false if it had to be skipped
    // (unreadable sidecar), so the caller can retry it later.
    bool AssetDatabase::AddAsset(const FileChange& change, std::vector<AssetEvent>& events)
    {
        const fs::path metaPath = MetaPathFor(Absolute(change.path));
        AssetRecord record;
        record.path = change.path;
        record.type = AssetTypeFromPath(change.path);
        record.state = change.state;

        AssetEvent event;
        event.kind = AssetEvent::Kind::Added;
        event.path = change.path;

        std::string error;
        // A pack made for another engine: its sidecar set aside (kept for the Import Assistant), its
        // own files under our extensions registered as plain files.
        if (IsOtherEngineSidecar(metaPath) && !SetAsideOtherEngineSidecar(metaPath, error))
        {
            Warn("Skipped " + change.path + ": its sidecar was made by another engine and couldn't be set aside (" + error + ").");
            return false;
        }
        if (record.type == AssetType::Prefab && IsOtherEngineFile(Absolute(change.path)))
            record.type = AssetType::Other;
        Guid guid;
        switch (ReadMetaGuid(metaPath, guid, error))
        {
        case MetaReadResult::Invalid:
            Warn("Skipped " + change.path + ": its sidecar " + change.path + kMetaExtension + " is " + error
                + ". Fix or delete the sidecar (deleting gives the asset a new GUID, which breaks references to it).");
            return false;

        case MetaReadResult::Ok:
            if (m_records.count(guid))
            {
                // A copy made together with its sidecar: the original keeps the GUID.
                const std::string original = m_records.at(guid).path;
                guid = Guid::Generate();
                if (!WriteMetaGuid(metaPath, guid, error))
                {
                    Warn("Skipped " + change.path + ": " + error);
                    return false;
                }
                NoteSelfWritten(change.path);
                Warn(change.path + " had the same GUID as " + original + " (copied with its sidecar?); it now has a new GUID.");
            }
            else
            {
                // Sidecar travelled with the file (git mv, renamed by hand): a rename if the
                // GUID was last seen elsewhere.
                auto orphan = std::find_if(m_orphans.begin(), m_orphans.end(), [&](const Orphan& o) { return o.guid == guid; });
                if (orphan != m_orphans.end())
                {
                    // Moved or renamed as it was (the same size and time): its content is the same, so
                    // its hash isn't read again (a folder of big meshes and textures moved in the
                    // Explorer held the editor for a second or two; 2026-10-27).
                    if (orphan->size == change.state.size && orphan->modified == change.state.modified && orphan->modified != 0)
                        record.contentHash = orphan->contentHash;
                    // Same path: the file was restored (Added, with its old GUID).
                    if (orphan->path != change.path)
                    {
                        event.kind = AssetEvent::Kind::Renamed;
                        event.oldPath = orphan->path;
                    }
                    m_orphans.erase(orphan);
                }
            }
            break;

        case MetaReadResult::Missing:
            record.contentHash = HashOf(change.path, change.state);   // (matched against the removed files' hashes)
            if (std::optional<Orphan> orphan = TakeMatchingOrphan(change.path, record.contentHash, change.state.size))
            {
                // Renamed without its sidecar (Explorer): move the sidecar over.
                std::error_code ec;
                NoteSelfWritten(change.path);
                fs::rename(MetaPathFor(Absolute(orphan->path)), metaPath, ec);
                if (ec && !WriteMetaGuid(metaPath, orphan->guid, error))
                {
                    Warn("Skipped " + change.path + ": " + error);
                    return false;
                }
                guid = orphan->guid;
                event.kind = AssetEvent::Kind::Renamed;
                event.oldPath = orphan->path;
            }
            else
            {
                guid = Guid::Generate();
                if (!WriteMetaGuid(metaPath, guid, error))
                {
                    Warn("Skipped " + change.path + ": " + error);
                    return false;
                }
                NoteSelfWritten(change.path);
            }
            break;
        }

        if (record.contentHash == 0)
            record.contentHash = HashOf(change.path, change.state);
        record.guid = guid;
        {
            AssetSource source;
            record.hasSource = ReadMetaSource(metaPath, source);
        }
        if (record.type == AssetType::Texture)
        {
            std::string importError;
            ReadMetaTextureImport(metaPath, record.textureImport, importError);   // (none: the defaults)
        }
        else if (record.type == AssetType::Sound)
        {
            std::string importError;
            ReadMetaSoundImport(metaPath, record.soundImport, importError);
        }
        event.guid = guid;
        m_byPath[record.path] = guid;
        const bool mesh = record.type == AssetType::Mesh;
        m_records[guid] = std::move(record);
        events.push_back(std::move(event));
        if (mesh)
            SyncObjects(guid);   // (its objects, if it's split)
        return true;
    }

    void AssetDatabase::SetFrozen(const std::vector<AssetRecord>& records)
    {
        m_frozen = true;
        m_started = true;
        m_records.clear();
        m_byPath.clear();
        m_engineCount = 0;
        // (The engine's assets are in the table too, if the game uses them: from the pack, as its own.)
        for (const AssetRecord& record : records)
        {
            m_records[record.guid] = record;
            m_byPath[record.path] = record.guid;
        }
    }

    std::vector<AssetRecord> AssetDatabase::Records() const
    {
        std::vector<AssetRecord> out;
        for (const auto& [path, guid] : m_byPath)
            if (const auto it = m_records.find(guid); it != m_records.end())
                out.push_back(it->second);
        return out;
    }

    std::string FormatAssetTable(const std::vector<AssetRecord>& records)
    {
        Json::Value root(Json::arrayValue);
        for (const AssetRecord& record : records)
        {
            Json::Value item(Json::objectValue);
            item["path"] = record.path;
            item["guid"] = record.guid.ToString();
            item["hash"] = Json::UInt64(record.contentHash);
            item["size"] = Json::UInt64(record.state.size);
            if (!record.textureImport.IsDefault())
                item["import"] = TextureImportJson(record.textureImport);   // (the game names its textures' copies by them)
            if (!record.soundImport.IsDefault())
                item["import"] = SoundImportJson(record.soundImport);   // (the game streams by it)
            root.append(item);
        }
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "";
        return Json::writeString(builder, root);
    }

    bool ParseAssetTable(const std::string& text, std::vector<AssetRecord>& records, std::string& error)
    {
        Json::Value root;
        Json::CharReaderBuilder builder;
        std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
        std::string parseError;
        if (!reader->parse(text.data(), text.data() + text.size(), &root, &parseError) || !root.isArray())
        {
            error = "the asset table isn't readable: " + parseError;
            return false;
        }
        records.clear();
        for (const Json::Value& item : root)
        {
            AssetRecord record;
            const std::optional<Guid> guid = item["guid"].isString() ? Guid::Parse(item["guid"].asString()) : std::nullopt;
            if (!guid || !item["path"].isString())
                continue;
            record.guid = *guid;
            record.path = item["path"].asString();
            record.type = AssetTypeFromPath(record.path);
            record.contentHash = item["hash"].isUInt64() ? item["hash"].asUInt64() : 0;
            record.state.size = item["size"].isUInt64() ? item["size"].asUInt64() : 0;
            record.textureImport = TextureImportFromJson(item["import"]);
            record.soundImport = SoundImportFromJson(item["import"]);
            records.push_back(record);
        }
        // Objects of mesh files: their file's GUID, by its path.
        std::map<std::string, Guid> byPath;
        for (const AssetRecord& record : records)
            byPath[record.path] = record.guid;
        for (AssetRecord& record : records)
            if (const size_t object = record.path.rfind(kObjectSeparator); object != std::string::npos)
                if (const auto file = byPath.find(record.path.substr(0, object)); file != byPath.end())
                {
                    record.parent = file->second;
                    record.object = record.path.substr(object + 1);
                }
        return true;
    }

    void AssetDatabase::SetTextureImport(const Guid& guid, const TextureImportSettings& settings)
    {
        if (auto it = m_records.find(guid); it != m_records.end())
            it->second.textureImport = settings;
    }

    void AssetDatabase::SetHasSource(const std::string& path, bool hasSource)
    {
        if (auto it = m_byPath.find(path); it != m_byPath.end())
            m_records.at(it->second).hasSource = hasSource;
    }

    void AssetDatabase::SetSoundImport(const Guid& guid, const SoundImportSettings& settings)
    {
        if (auto it = m_records.find(guid); it != m_records.end())
            it->second.soundImport = settings;
    }

    std::function<AssetDatabase::Listing()> AssetDatabase::ScanForRefresh() const
    {
        const std::filesystem::path folder = m_watcher.Folder();
        const bool sidecars = m_watcher.IncludesSidecars();
        const uint64_t polls = m_watcher.Polls();
        return [folder, sidecars, polls]() { return Listing{ FileWatcher::ScanFolder(folder, sidecars), polls, folder }; };
    }

    std::optional<std::vector<AssetEvent>> AssetDatabase::Refresh(Listing listing)
    {
        if (m_frozen)
            return std::vector<AssetEvent>{};
        if (!m_started || listing.polls != m_watcher.Polls() || listing.folder != m_watcher.Folder())
            return std::nullopt;   // (the first is read in full on this thread; another came between: stale)
        return RefreshWith(&listing.files, {});
    }

    std::vector<AssetEvent> AssetDatabase::Refresh(const std::vector<std::string>& trusted)
    {
        return RefreshWith(nullptr, trusted);
    }

    std::vector<AssetEvent> AssetDatabase::RefreshWith(FileWatcher::Listing* listing, const std::vector<std::string>& trusted)
    {
        if (m_frozen)
            return {};
        const bool first = !m_started;
        if (first)
        {
            LoadHashCache();
            FindOrphansAtStartup();
            m_started = true;
        }

        std::vector<FileChange> changes = listing ? m_watcher.PollListed(std::move(*listing), trusted) : m_watcher.Poll(trusted);
        std::vector<AssetEvent> events;

        // Sidecar changes are handled after the assets (they only matter for assets we know).
        std::vector<FileChange> sidecarChanges;
        std::erase_if(changes, [&](const FileChange& change) {
            if (fs::path(change.path).extension() != kMetaExtension)
                return false;
            sidecarChanges.push_back(change);
            return true;
        });

        // Removals first, so a file renamed in this same poll can find its old GUID.
        std::vector<Orphan> removedThisPoll;
        for (const FileChange& change : changes)
        {
            if (change.kind != FileChange::Kind::Removed)
                continue;
            auto byPath = m_byPath.find(change.path);
            if (byPath == m_byPath.end())
                continue;   // was skipped (bad sidecar)
            const AssetRecord record = m_records.at(byPath->second);
            m_records.erase(record.guid);
            m_byPath.erase(byPath);
            if (record.type == AssetType::Mesh)
                SyncObjects(record.guid);   // (its objects' records go with it)

            Orphan orphan{ record.guid, record.path, record.contentHash, record.state.size, record.state.modified };
            m_orphans.push_back(orphan);
            removedThisPoll.push_back(orphan);
        }

        for (const FileChange& change : changes)
        {
            if (change.kind == FileChange::Kind::Modified)
            {
                auto byPath = m_byPath.find(change.path);
                if (byPath == m_byPath.end())
                    continue;
                // A file deleted and written again between two polls, with a new sidecar (the Import Assistant
                // making a draft again under the same name): a new asset, not an edit, or the path keeps
                // answering to the old GUID and whatever names the new one finds it missing.
                {
                    Guid now;
                    std::string error;
                    if (ReadMetaGuid(MetaPathFor(Absolute(change.path)), now, error) == MetaReadResult::Ok && now != byPath->second
                        && !m_records.count(now))
                    {
                        const AssetRecord old = m_records.at(byPath->second);
                        m_records.erase(old.guid);
                        m_byPath.erase(byPath);
                        if (old.type == AssetType::Mesh)
                            SyncObjects(old.guid);
                        events.push_back({ AssetEvent::Kind::Removed, old.guid, old.path, {} });
                        if (!AddAsset(change, events))
                            m_blocked.push_back(change);
                        continue;
                    }
                }
                AssetRecord& record = m_records.at(byPath->second);
                record.state = change.state;
                record.contentHash = HashOf(change.path, change.state);
                events.push_back({ AssetEvent::Kind::Changed, record.guid, record.path, {} });
                if (record.type == AssetType::Mesh)
                    SyncObjects(record.guid);
            }
            else if (change.kind == FileChange::Kind::Added)
            {
                if (!AddAsset(change, events))
                    m_blocked.push_back(change);
            }
        }

        // Files skipped for an unreadable sidecar: try again (sidecar edits aren't watched).
        if (!first)
        {
            std::vector<FileChange> blocked = std::exchange(m_blocked, {});
            for (const FileChange& change : blocked)
            {
                std::error_code ec;
                if (!fs::exists(Absolute(change.path), ec) || m_byPath.count(change.path))
                    continue;
                std::vector<std::string> before = m_warnings;
                if (!AddAsset(change, events))
                {
                    m_warnings = std::move(before);   // already warned about this one
                    m_blocked.push_back(change);
                }
            }
        }

        // Removed files that didn't turn out to be renames.
        for (const Orphan& removed : removedThisPoll)
        {
            const bool stillOrphan = std::any_of(m_orphans.begin(), m_orphans.end(), [&](const Orphan& o) { return o.guid == removed.guid; });
            if (!stillOrphan)
                continue;
            events.push_back({ AssetEvent::Kind::Removed, removed.guid, removed.path, {} });
            std::error_code ec;
            if (!fs::exists(MetaPathFor(Absolute(removed.path)), ec))
                std::erase_if(m_orphans, [&](const Orphan& o) { return o.guid == removed.guid; });
            else
                Warn(removed.path + " was removed; its sidecar is kept so the GUID comes back if the file is restored.");
        }

        // Hand edits to sidecars of known assets. Not at startup (every sidecar is "new" then),
        // not for the engine's own writes, and not for assets already reported this poll.
        std::unordered_set<std::string> reported;
        for (const AssetEvent& event : events)
            reported.insert(event.path);
        for (const FileChange& change : sidecarChanges)
        {
            if (m_selfWrittenMetas.erase(change.path) || first || change.kind == FileChange::Kind::Removed)
                continue;
            const std::string assetPath = change.path.substr(0, change.path.size() - std::strlen(kMetaExtension));
            auto byPath = m_byPath.find(assetPath);
            if (byPath != m_byPath.end() && !reported.count(assetPath))
            {
                events.push_back({ AssetEvent::Kind::SidecarChanged, byPath->second, assetPath, {} });
                AssetSource source;
                m_records.at(byPath->second).hasSource = ReadMetaSource(Absolute(change.path), source);
                SyncObjects(byPath->second);   // (Split objects turned on or off, or its objects listed)
            }
        }

        if (first)
        {
            for (const Orphan& orphan : m_orphans)
                Warn("Sidecar " + orphan.path + kMetaExtension + " has no asset next to it. It's kept so the GUID comes back"
                    " if the file is restored; delete it if the asset is gone for good.");
        }

        if (first || !events.empty())
            SaveHashCache();
        return events;
    }
}
