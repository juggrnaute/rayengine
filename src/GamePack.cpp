// RayEngine - a project's game data written into a pack file.
// Copyright (c) 2026 RayEngine contributors.

#include "GamePack.h"
#include "project/LicenseReport.h"
#include "project/ThirdParty.h"

#include "audio/Loudness.h"
#include "audio/SoundPrepare.h"

#include "assets/MeshCache.h"
#include "assets/MeshImport.h"
#include "TerrainEdits.h"
#include "assets/TextureCompress.h"
#include "project/AssetDatabase.h"
#include "project/AssetMeta.h"
#include "project/PackFile.h"
#include "project/Project.h"
#include "render/ShaderBuild.h"

#include <json/json.h>
#include <cstdio>
#include <iterator>
#include <algorithm>
#include <functional>
#include <fstream>
#include <map>
#include <set>
#include <vector>

namespace fs = std::filesystem;

namespace ray
{
    std::string PackBreakdown(const std::map<std::string, std::pair<uint64_t, uint64_t>>& sizes)
    {
        auto megabytes = [](uint64_t bytes) {
            const double mb = double(bytes) / (1024.0 * 1024.0);
            char text[32];
            std::snprintf(text, sizeof text, mb < 10.0 ? "%.1f MB" : "%.0f MB", mb);
            return std::string(text);
        };
        std::string line;
        // (The usual biggest first; a part with nothing in it isn't named.)
        const char* order[] = { "textures", "meshes", "sounds", "shaders", "terrain", "micromaps", "the rest" };
        for (const char* name : order)
        {
            const auto found = sizes.find(name);
            if (found == sizes.end() || found->second.second == 0)
                continue;
            line += (line.empty() ? "" : ", ") + std::string(name) + " " + megabytes(found->second.first);
            if (found->second.second > found->second.first)
                line += " (" + megabytes(found->second.second) + " before)";
        }
        return line.empty() ? "nothing" : line;
    }

    bool WriteGamePack(const fs::path& projectFolder, const fs::path& packFile, std::ostream& out, std::string& error,
        const GamePackOptions& options)
    {
        std::optional<Project> project = Project::Open(projectFolder, error);
        if (!project)
            return false;
        AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
        assets.Refresh();
        for (const std::string& warning : assets.TakeWarnings())
            out << "Assets: " << warning << "\n";

        PackWriter pack;
        if (!pack.Open(packFile, error))
            return false;
        const fs::path root = project->Root();
        auto relative = [&](const fs::path& file) {
            const std::u8string text = file.lexically_relative(root).generic_u8string();
            return std::string(text.begin(), text.end());
        };
        // Each file counted under what it is (the summary's breakdown: where a game's size goes).
        const char* part = "the rest";
        std::map<std::string, std::pair<uint64_t, uint64_t>> sizes;   // stored, before compression
        auto add = [&](const fs::path& file) {
            const uint64_t stored = pack.Bytes(), before = pack.BytesBefore();
            const bool ok = pack.AddFile(relative(file), file, error);
            std::pair<uint64_t, uint64_t>& size = sizes[part];
            size.first += pack.Bytes() - stored;
            size.second += pack.BytesBefore() - before;
            return ok;
        };
        std::error_code ec;

        if (!add(root / kProjectFileName))
            return false;
        // What the game uses, and the textures still to compress (made now, before packing).
        const GameAssetUse use = FindGameAssets(*project, assets, options.useOf);
        std::vector<AssetRecord> packed;
        for (const AssetRecord& record : assets.Records())
            if ((!options.usedOnly && record.file.empty() && record.type != AssetType::Code) || use.assets.count(record.guid))   // (the engine's own: only if used)
                packed.push_back(record);
        // Each texture's copy for how the game uses it (made now where missing).
        auto useOf = [&](const Guid& guid) {
            const auto found = use.textureUse.find(guid);
            return found == use.textureUse.end() ? TextureUse::Color : found->second;
        };
        // Packed single-value maps (texture packing B and C): each material's, and each terrain layer's in
        // the scenes and prefabs, made now where missing; the game reads them as the editor does
        // (Viewer::PackedTextures). A texture the game uses only through packed maps is left out: its
        // own copy is never loaded (2026-11-18; game code can't load a texture by name).
        std::set<Guid> onlyPacked;
        size_t packedTextures = 0;
        if (options.compressTextures && options.packsOf)
        {
            std::set<std::string> made;
            std::set<Guid> packedSources, otherUses;
            auto makePack = [&](const TexturePack& texturePack, const std::string& owner) {
                const std::string name = texturePack.FileName();
                const fs::path file = project->CacheFolder() / "Textures" / name;
                if (made.count(name))
                    return true;
                if (!fs::exists(file, ec))
                {
                    std::string why;
                    if (!PackTextureFile(texturePack, project->AssetsFolder(), file, why))
                    {
                        out << "Textures: " << owner << "'s maps not packed (" << why << "); it reads them one by one.\n";
                        return false;
                    }
                }
                made.insert(name);
                for (const TexturePackSource& source : texturePack.sources)
                    packedSources.insert(source.guid);
                return true;
            };
            auto find = [&](const Guid& guid) { return assets.Find(guid); };
            // Every texture named outside a packed map (a terrain layer's packed fields skipped).
            std::function<void(const Json::Value&, const std::string&)> walk = [&](const Json::Value& value, const std::string& owner) {
                if (value.isString())
                {
                    if (const std::optional<Guid> guid = Guid::Parse(value.asString()))
                        otherUses.insert(*guid);
                }
                else if (value.isArray())
                    for (const Json::Value& item : value)
                        walk(item, owner);
                else if (value.isObject())
                {
                    TexturePack layerPack;
                    const bool layer = value.isMember("tiling") && PlanTerrainLayerPack(value, find, layerPack) && makePack(layerPack, owner);
                    for (const std::string& name : value.getMemberNames())
                        if (!layer || std::find(std::begin(kTerrainLayerPackedFields), std::end(kTerrainLayerPackedFields), name)
                                          == std::end(kTerrainLayerPackedFields))
                            walk(value[name], owner);
                }
            };
            auto readJson = [&](const fs::path& file, Json::Value& root) {
                std::ifstream in(file, std::ios::binary);
                Json::CharReaderBuilder builder;
                std::string parseError;
                return in && Json::parseFromStream(builder, in, &root, &parseError);
            };
            Json::Value projectFile;
            if (readJson(root / kProjectFileName, projectFile))
                walk(projectFile, "the project");
            for (const AssetRecord& record : packed)
            {
                if (record.type != AssetType::Material && record.type != AssetType::Prefab && record.type != AssetType::Scene
                    && record.type != AssetType::Theme)
                    continue;
                const fs::path file = AssetFile(project->AssetsFolder(), record);
                Json::Value json;
                if (!readJson(file, json))
                    continue;
                if (record.type == AssetType::Material)
                    for (const TexturePack& texturePack : options.packsOf(file, assets))
                        if (makePack(texturePack, record.path) && json["properties"].isObject())
                            for (const TexturePackSource& source : texturePack.sources)
                                json["properties"].removeMember(source.property);   // (packed: not a use of its own)
                walk(json, record.path);
            }
            for (const Guid& guid : packedSources)
                if (!otherUses.count(guid))
                    onlyPacked.insert(guid);
            part = "textures";
            for (const std::string& name : made)
            {
                const fs::path packedFile = project->CacheFolder() / "Textures" / name;
                if (!add(packedFile) || (fs::exists(TexturePackLayoutPath(packedFile), ec) && !add(TexturePackLayoutPath(packedFile))))
                    return false;
            }
            packedTextures = made.size();
            if (packedTextures > 0)
                out << "Packed " << packedTextures << " textures of roughness, metallic and height maps (one a material or terrain layer)"
                    << (onlyPacked.empty() ? std::string() : "; " + std::to_string(onlyPacked.size()) + " textures used only in them left out")
                    << ".\n";
        }
        std::vector<const AssetRecord*> toCompress;
        for (const AssetRecord& record : packed)
            if (options.compressTextures && record.type == AssetType::Texture && CanCompressTexture(record.path) && record.contentHash != 0
                && !onlyPacked.count(record.guid)
                && !fs::exists(CompressedTexturePath(project->CacheFolder(), record.guid, record.TextureHash(), useOf(record.guid)), ec))
                toCompress.push_back(&record);
        if (!toCompress.empty())
        {
            out << "Compressing " << toCompress.size() << " textures (BC7; kept in Cache/Textures for next time)...\n";
            out.flush();
            size_t done = 0;
            for (const AssetRecord* record : toCompress)
            {
                std::string why;
                if (!CompressTextureFile(project->AssetsFolder() / FromUtf8(record->path), useOf(record->guid),
                        CompressedTexturePath(project->CacheFolder(), record->guid, record->TextureHash(), useOf(record->guid)), why, 0, record->textureImport))
                    out << "Textures: " << why << " (packed as the picture).\n";
                if (++done % 10 == 0 || done == toCompress.size())
                {
                    out << "  " << done << " of " << toCompress.size() << "\n";
                    out.flush();
                }
            }
        }
        size_t meshes = 0, imported = 0, textures = 0, soundsCompressed = 0;
        for (const AssetRecord& record : packed)
        {
            if (!record.object.empty())
                continue;   // (an object of a mesh file: its file is packed as that file's record; the table lists it)
            const fs::path file = AssetFile(project->AssetsFolder(), record);
            const fs::path meta = MetaPathFor(file);
            part = "the rest";
            if (record.type != AssetType::Mesh && fs::exists(meta, ec) && !add(meta))   // (a mesh's below: its clips listed first)
                return false;
            part = record.type == AssetType::Texture ? "textures" : record.type == AssetType::Mesh ? "meshes"
                : record.type == AssetType::Sound ? "sounds" : "the rest";
            // A texture used only through packed maps: not shipped (its record stays in the asset table,
            // which the game's packing works out the packed textures' names from).
            if (record.type == AssetType::Texture && onlyPacked.count(record.guid))
                continue;
            // A picture: its compressed copy instead, where there is one.
            if (record.type == AssetType::Texture && options.compressTextures && record.contentHash != 0)
            {
                // (The copy for how it's used; and a copy the editor made for another use, which the game
                // may read where a scene uses it that way too.)
                bool any = false;
                for (const TextureUse kind : { TextureUse::Color, TextureUse::Normal, TextureUse::Data })
                {
                    const fs::path compressed = CompressedTexturePath(project->CacheFolder(), record.guid, record.TextureHash(), kind);
                    if (!fs::exists(compressed, ec))
                        continue;
                    if (!add(compressed))
                        return false;
                    any = true;
                }
                if (any)
                {
                    ++textures;
                    // (Read on the CPU too, a terrain's heightmap: the picture as well.)
                    if (use.pictures.count(record.guid) && !add(file))
                        return false;
                    continue;
                }
            }
            if (record.type != AssetType::Mesh)
            {
                // A sound: as prepared (S4c: its import settings worked out; made now if the editor hasn't),
                // compressed to Ogg Vorbis where Compress is on (encoded once a version, in the cache), stored
                // under the sound's own name. Not packed again (zstd barely shrinks audio), so a long one
                // can be streamed from the pack a part at a time (S4a).
                if (record.type == AssetType::Sound)
                {
                    const uint64_t hash = PreparedSoundHash(record.contentHash, record.soundImport);
                    const fs::path prepared = PreparedSoundPath(project->CacheFolder(), record.guid.ToString(), hash);
                    fs::path stored = prepared;
                    std::string why;
                    if (!fs::exists(prepared, ec) && !PrepareSoundFile(file, PrepareOf(record.soundImport), prepared, why))
                    {
                        out << "Sound " << record.path << ": couldn't be prepared (" << why << "); packed as recorded.\n";
                        stored = file;
                    }
                    else if (record.soundImport.compress)
                    {
                        const int quality = project->Audio().compressionQuality;
                        const fs::path ogg = CompressedSoundPath(project->CacheFolder(), record.guid.ToString(), hash, quality);
                        if (fs::exists(ogg, ec) || CompressSoundFile(prepared, quality, ogg, why))
                        {
                            stored = ogg;
                            ++soundsCompressed;
                        }
                        else
                            out << "Sound " << record.path << ": couldn't be compressed (" << why << "); packed uncompressed.\n";
                    }
                    const int level = pack.Compression();
                    pack.SetCompression(0);
                    const uint64_t storedBefore = pack.Bytes(), before = pack.BytesBefore();
                    const bool added = pack.AddFile(relative(file), stored, error);
                    std::pair<uint64_t, uint64_t>& size = sizes[part];
                    size.first += pack.Bytes() - storedBefore;
                    // ("before": the 16-bit WAV it was compressed from, the summary's "(120 MB before)")
                    size.second += stored == prepared || stored == file ? pack.BytesBefore() - before : uint64_t(fs::file_size(prepared, ec));
                    pack.SetCompression(level);
                    if (!added)
                        return false;
                    // Normalize (S4b): its measured loudness beside it (measured now if the editor hasn't).
                    if (record.soundImport.normalize)
                    {
                        const fs::path loudness = project->CacheFolder() / "Sounds" / LoudnessFileName(record.guid.ToString(), hash);
                        if (!fs::exists(loudness, ec) && !MeasureLoudnessFile(stored == file ? file : prepared, loudness, why))
                            out << "Sound " << record.path << ": its loudness couldn't be measured (" << why << "); it plays as recorded.\n";
                        else if (!add(loudness))
                            return false;
                    }
                    continue;
                }
                if (!add(file))
                    return false;
                continue;
            }
            // A source mesh: its imported form instead (made now if the editor never imported it).
            const MeshCacheKey key{ record.contentHash, record.state.size, kMeshImporterVersion };
            const fs::path cached = MeshCachePath(project->CacheFolder(), record.guid);
            MeshData mesh;
            if (!ReadMeshCache(cached, key, mesh))
            {
                std::string importError;
                std::vector<std::string> warnings;
                bool fromCache = false;
                if (key.sourceHash == 0 || !LoadMeshAsset(file, cached, key, mesh, importError, warnings, fromCache) || !fs::exists(cached, ec))
                {
                    out << "Meshes: " << record.path << " left out (" << (importError.empty() ? "couldn't be imported" : importError) << ").\n";
                    continue;
                }
                ++imported;
            }
            // Its clips in its sidecar, each with a GUID (animation A3: game code plays them by name, found
            // through the sidecars), as the editor lists them when it imports the file.
            if (!mesh.clips.empty())
            {
                MetaClips clips;
                std::string metaError;
                if (ReadMetaClips(meta, clips, metaError))
                {
                    MetaClips listed = clips;
                    for (const AnimationClip& clip : mesh.clips)
                        if (!listed.clips.count(clip.name))
                            listed.clips[clip.name] = Guid::Generate();
                    bool changed = false;
                    if (!(listed == clips) && !WriteMetaClips(meta, listed, changed, metaError))
                        out << "Meshes: " << record.path << ": its clips couldn't be listed in its .meta (" << metaError << ").\n";
                }
            }
            part = "the rest";
            if (fs::exists(meta, ec) && !add(meta))
                return false;
            part = "meshes";
            if (!add(cached))
                return false;
            ++meshes;
        }
        // The scenes' terrain data (sculpting, paint, trees: Scenes/Forest.scene.terrain/*.bin), which
        // the asset database doesn't list (decision 0007: the engine's own files, not assets).
        // (2026-10-27: a built game's terrain had none of his sculpting, trees standing in the lake.)
        size_t terrainFiles = 0;
        part = "terrain";
        for (const AssetRecord& record : assets.Records())
        {
            if (record.type != AssetType::Scene)
                continue;
            const fs::path folder = TerrainDataFolder(project->AssetsFolder() / FromUtf8(record.path));
            for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
                if (it->is_regular_file(ec))
                {
                    if (!add(it->path()))
                        return false;
                    ++terrainFiles;
                }
            ec.clear();
        }
        // Compiled shaders: each API with a finished compile.
        part = "shaders";
        int apis = 0;
        for (const char* api : { "dxil", "spirv" })
        {
            const fs::path folder = project->CacheFolder() / "Shaders" / api;
            if (!fs::exists(folder / "compiled.txt", ec))
                continue;
            ++apis;
            for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
            {
                // (The reference path tracer's passes: a game has none, 2026-10-27 and 2026-11-01.)
                std::error_code relativeError;
                if (IsEditorOnlyPass(fs::relative(it->path(), folder, relativeError)))
                    continue;
                if (it->is_regular_file(ec) && !add(it->path()))
                    return false;
            }
        }
        if (apis == 0)
            out << "Shaders: none compiled; the project's own shaders will draw as Standard (RayEngine --compile-shaders first).\n";
        part = "micromaps";
        const fs::path micromaps = project->CacheFolder() / "Micromaps";
        for (fs::recursive_directory_iterator it(micromaps, ec), end; !ec && it != end; it.increment(ec))
            if (it->is_regular_file(ec) && !add(it->path()))
                return false;
        part = "the rest";
        // The credits (project/LicenseReport.h): the sources of the assets the game uses, NVIDIA's, the
        // software it's built on. In the pack (the Credits component shows them) and beside it, always.
        {
            const LicenseReport report = MakeLicenseReport(project->AssetsFolder(), assets, &use.assets);
            CreditsOptions credits;
            credits.attributionOnly = project->CreditsAttributionOnly();
            credits.pluginNotice = options.pluginNotice;
            const std::string text = CreditsText(project->GameName(), report, credits);
            if (!pack.Add(std::string("Cache/") + kCreditsFileName, text.data(), text.size(), error))
                return false;
            std::ofstream beside(packFile.parent_path() / kCreditsFileName, std::ios::binary | std::ios::trunc);
            beside << text;
            out << "Credits: " << report.groups.size() << " source" << (report.groups.size() == 1 ? "" : "s") << " of the assets used";
            if (!report.unrecorded.empty())
                out << "; " << report.unrecorded.size() << " used file" << (report.unrecorded.size() == 1 ? " has" : "s have")
                    << " no source recorded, so can't be credited (File > License Report lists them)";
            if (report.notSure)
                out << "; " << report.notSure << " with the license \"Not sure\"";
            out << ".\n";
        }
        const std::string table = FormatAssetTable(packed);
        if (!pack.Add("Cache/AssetTable.json", table.data(), table.size(), error) || !pack.Finish(error))
            return false;
        out << "Packed " << pack.Count() << " files (" << (pack.Bytes() + 512 * 1024) / (1024 * 1024) << " MB, "
            << (pack.BytesBefore() + 512 * 1024) / (1024 * 1024) << " MB before compression): " << packed.size()
            << " assets" << (packed.size() < assets.Count() ? " (of " + std::to_string(assets.Count()) + "; the rest the game doesn't use)" : "")
            << ", " << textures << " textures compressed, " << meshes << " meshes" << (imported ? " (" + std::to_string(imported) + " imported now)" : "")
            << (soundsCompressed ? ", " + std::to_string(soundsCompressed) + " sounds as Ogg Vorbis" : std::string())
            << (terrainFiles ? ", " + std::to_string(terrainFiles) + " terrain data files" : std::string()) << ", shaders for "
            << apis << " graphics API" << (apis == 1 ? "" : "s") << ".\n";
        out << "Of it: " << PackBreakdown(sizes) << ".\n";
        return true;
    }
}
