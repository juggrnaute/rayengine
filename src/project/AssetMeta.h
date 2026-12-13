// RayEngine - asset sidecar files. Every file in a project's Assets folder gets a small JSON
// file next to it, named after it plus ".meta" (SM_Rock.fbx -> SM_Rock.fbx.meta), as in Unity.
// It holds the asset's GUID, and later its import settings and optional provenance.
//
// The engine writes a sidecar only when one is missing or its GUID must change; it never
// rewrites fields it doesn't know, so people (and later steps) can add their own.
// Format: docs/assets.md.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "project/Guid.h"

#include <filesystem>
#include <json/json.h>
#include <map>
#include <string>
#include <vector>

namespace ray
{
    inline constexpr const char* kMetaExtension = ".meta";
    inline constexpr int kMetaVersion = 1;

    // SM_Rock.fbx -> SM_Rock.fbx.meta
    std::filesystem::path MetaPathFor(const std::filesystem::path& assetPath);

    // Packs bought for another engine come with that engine's sidecars, under the same ".meta" name
    // (a text file that starts "fileFormatVersion:"). The database sets each aside as "<file>.meta~"
    // (a name it ignores) and writes its own; the Import Assistant reads the set-aside ones to see which
    // textures the pack's materials use.
    inline constexpr const char* kSetAsideSidecarSuffix = "~";
    bool IsOtherEngineSidecar(const std::filesystem::path& metaPath);
    bool SetAsideOtherEngineSidecar(const std::filesystem::path& metaPath, std::string& error);
    // A file another engine wrote under one of this engine's extensions (a pack's ".prefab", which
    // starts "%YAML"): registered as a plain file, never opened as a prefab.
    bool IsOtherEngineFile(const std::filesystem::path& path);

    enum class MetaReadResult
    {
        Ok,
        Missing,    // no sidecar file
        Invalid,    // exists but isn't a readable sidecar (bad JSON, merge conflict, no GUID, newer version)
    };

    // Reads the GUID from a sidecar. On Invalid, `error` says why.
    MetaReadResult ReadMetaGuid(const std::filesystem::path& metaPath, Guid& guid, std::string& error);

    // Writes a new sidecar, or sets the GUID in an existing one keeping its other fields.
    // Returns false (with `error`) if the file couldn't be written.
    bool WriteMetaGuid(const std::filesystem::path& metaPath, const Guid& guid, std::string& error);

    // A mesh sidecar's material assignments: one entry per material slot of the mesh file, named
    // as in the file, holding a material asset's GUID (null = none: the file's own colours are
    // used). Stored under "materials" in the sidecar, e.g. "materials": { "Rock": "3f2a..." }.
    struct MetaMaterials
    {
        std::map<std::string, Guid> slots;

        friend bool operator==(const MetaMaterials&, const MetaMaterials&) = default;
    };

    // Reads the assignments (an absent "materials" field is fine: no assignments). On failure
    // `error` says what is wrong (a value that isn't a GUID, bad JSON).
    bool ReadMetaMaterials(const std::filesystem::path& metaPath, MetaMaterials& materials, std::string& error);

    // Writes the assignments into an existing sidecar, keeping its other fields. Writes nothing
    // (and sets `changed` false) when the file already says the same.
    bool WriteMetaMaterials(const std::filesystem::path& metaPath, const MetaMaterials& materials, bool& changed, std::string& error);

    // A mesh sidecar's animations (animation A1): each clip of the file, by its name in the file, with
    // a GUID of its own made the first time it's imported, so scenes and code can name a clip and keep
    // it when the file is moved or renamed. Stored under "clips", e.g. "clips": { "Run": "9b1c..." }.
    struct MetaClips
    {
        std::map<std::string, Guid> clips;

        friend bool operator==(const MetaClips&, const MetaClips&) = default;
    };
    bool ReadMetaClips(const std::filesystem::path& metaPath, MetaClips& clips, std::string& error);
    // Writes them into an existing sidecar, keeping its other fields (nothing written when unchanged).
    bool WriteMetaClips(const std::filesystem::path& metaPath, const MetaClips& clips, bool& changed, std::string& error);

    // A mesh file's objects when Split objects is on: "objects": { "Barrel": "GUID", ... }, each a mesh
    // asset of its own (the asset database lists them as "<file>#<name>"). Kept when Split objects is
    // turned off again, so turning it back on gives the same GUIDs.
    struct MetaObjects
    {
        std::map<std::string, Guid> objects;
        friend bool operator==(const MetaObjects&, const MetaObjects&) = default;
    };
    bool ReadMetaObjects(const std::filesystem::path& metaPath, MetaObjects& objects, std::string& error);
    bool WriteMetaObjects(const std::filesystem::path& metaPath, const MetaObjects& objects, bool& changed, std::string& error);

    // A mesh sidecar's humanoid choices (animation A5): the body parts whose bone was picked by hand
    // in the Inspector, part key to bone name ("" for none), over the guess from the bones' names.
    // Stored under "humanoid", e.g. "humanoid": { "LeftHand": "hand_l_new" }; absent when none.
    struct MetaHumanoid
    {
        std::map<std::string, std::string> parts;

        friend bool operator==(const MetaHumanoid&, const MetaHumanoid&) = default;
    };
    bool ReadMetaHumanoid(const std::filesystem::path& metaPath, MetaHumanoid& humanoid, std::string& error);
    // Writes them into an existing sidecar, keeping its other fields (nothing written when unchanged).
    bool WriteMetaHumanoid(const std::filesystem::path& metaPath, const MetaHumanoid& humanoid, bool& changed, std::string& error);

    // A mesh sidecar's animation events (animation A6b): per clip (by its name in the file), named
    // moments in it, seconds from its start, set in the file's Inspector. Game code asks whether one
    // fired (ray::Animator::Fired). Stored under "events", e.g.
    // "events": { "Run": [ { "name": "Footstep", "time": 0.4 }, { "name": "Footstep", "time": 0.8 } ] }.
    struct MetaEvent
    {
        std::string name;
        float time = 0.f;
        friend bool operator==(const MetaEvent&, const MetaEvent&) = default;
    };
    struct MetaEvents
    {
        std::map<std::string, std::vector<MetaEvent>> clips;   // (a clip without events isn't listed)
        friend bool operator==(const MetaEvents&, const MetaEvents&) = default;
    };
    bool ReadMetaEvents(const std::filesystem::path& metaPath, MetaEvents& events, std::string& error);
    // Writes them into an existing sidecar, keeping its other fields (nothing written when unchanged).
    bool WriteMetaEvents(const std::filesystem::path& metaPath, const MetaEvents& events, bool& changed, std::string& error);

    // A texture's import settings (2026-11-18: "Flip Green shouldnt be on the material, it should
    // be texture import setting ... a max size (set to not cap anything by default ...)"): applied when
    // its compressed copies and the packed textures it goes into are made, never to the file. Stored
    // under "import", e.g. "import": { "flipGreen": true, "maxSize": 2048 } (left out at the defaults).
    struct TextureImportSettings
    {
        bool flipGreen = false;     // green read the other way up: a normal map made green-down (DirectX style)
        uint32_t maxSize = 0;       // its longer side shrunk to at most this (halving); 0: as it is
        friend bool operator==(const TextureImportSettings&, const TextureImportSettings&) = default;
        [[nodiscard]] bool IsDefault() const { return !flipGreen && maxSize == 0; }
    };
    // A mesh's import settings (the Import Assistant, 2026-11-19): applied when the mesh is read, never
    // to the file. Stored under "import" as { "pivot": "bottomCentre" } (left out at the default).
    struct MeshImportSettings
    {
        // The pivot moved to the middle of the mesh's bottom, so it stands on what it's placed on and
        // scales from there ("As authored" by default, "game ready ones will have set it smartly").
        bool pivotBottomCentre = false;
        // Split objects (2026-11-20, "meshes containing multiple submeshes where each was intended to
        // be a different object"): each object in the file is a mesh asset of its own, listed in the
        // sidecar's "objects" with its GUID (MetaObjects), placed at its own origin.
        bool splitObjects = false;
        friend bool operator==(const MeshImportSettings&, const MeshImportSettings&) = default;
        [[nodiscard]] bool IsDefault() const { return !pivotBottomCentre && !splitObjects; }
    };
    bool ReadMetaMeshImport(const std::filesystem::path& metaPath, MeshImportSettings& settings, std::string& error);
    // Writes them into an existing sidecar, keeping its other fields (nothing written when unchanged).
    bool WriteMetaMeshImport(const std::filesystem::path& metaPath, const MeshImportSettings& settings, bool& changed,
        std::string& error);

    // The sizes Max Size offers (0: no cap).
    inline constexpr uint32_t kTextureMaxSizes[] = { 0, 16384, 8192, 4096, 2048, 1024, 512, 256 };
    bool ReadMetaTextureImport(const std::filesystem::path& metaPath, TextureImportSettings& settings, std::string& error);
    // Writes them into an existing sidecar, keeping its other fields (nothing written when unchanged).
    bool WriteMetaTextureImport(const std::filesystem::path& metaPath, const TextureImportSettings& settings, bool& changed,
        std::string& error);
    // The texture's hash as its compressed copies and packs name it: its content's, and its settings'
    // when they aren't the defaults (changing one makes them again; the defaults keep the names).
    uint64_t TextureCacheHash(uint64_t contentHash, const TextureImportSettings& settings);
    Json::Value TextureImportJson(const TextureImportSettings& settings);
    TextureImportSettings TextureImportFromJson(const Json::Value& json);

    // A sound's import settings (S4a, 2026-11-18: "I'd prefer an asset import per sound setting
    // ... no automatic behavior. it just sets one default universally"), under "import" too:
    // "import": { "loading": "Stream" } (left out at the default, Always Load).
    struct SoundImportSettings
    {
        // Stream: read a little at a time while it plays, never held (music, ambience, dialogue).
        // Always Load (false): read into memory when a scene that plays it loads (or first played) and
        // kept: it starts at once (effects, footsteps, the UI).
        bool stream = false;
        // Normalize (S4b): played at its bus's Loudness Target (Build Settings > Audio), its loudness
        // measured once in the background. Off: as recorded.
        bool normalize = false;
        // Loop points (seconds; S4b): a looping play goes from the start, then loops between these (an
        // intro played once). loopEnd 0: its end.
        // (With Trim Silence on, they count from where the trimmed sound starts.)
        double loopStart = 0.0, loopEnd = 0.0;
        // S4c, worked out once on the audio (audio/SoundPrepare), the source file untouched; the DC
        // offset is removed always. Trim Silence: dead air (under -60 dB) cut from the start and end, so a
        // one-shot starts at once. Force Mono: the channels averaged (a placed sound is one point
        // anyway): half the memory. Sample Rate: 0 as recorded, or lower (22050: half the memory of
        // 44100, the treble above 11 kHz gone: rumbles, engines).
        bool trimSilence = false;
        bool forceMono = false;
        uint32_t sampleRate = 0;
        // Compress (S4c): a game build packs it as Ogg Vorbis (about a tenth of the WAV's size, at the
        // project's Compression Quality), decoded as it plays; off: plain 16-bit PCM, nothing to decode
        // (a short sound played dozens of times at once). On for every sound (2026-11-18).
        bool compress = true;
        friend bool operator==(const SoundImportSettings&, const SoundImportSettings&) = default;
        [[nodiscard]] bool IsDefault() const
        {
            return !stream && !normalize && loopStart <= 0.0 && loopEnd <= 0.0 && !trimSilence && !forceMono && sampleRate == 0 && compress;
        }
    };
    bool ReadMetaSoundImport(const std::filesystem::path& metaPath, SoundImportSettings& settings, std::string& error);
    bool WriteMetaSoundImport(const std::filesystem::path& metaPath, const SoundImportSettings& settings, bool& changed,
        std::string& error);
    Json::Value SoundImportJson(const SoundImportSettings& settings);
    SoundImportSettings SoundImportFromJson(const Json::Value& json);

    // Paths as UTF-8 text and back. Asset paths are stored and compared as UTF-8 strings so
    // names like "T_Café_BC.png" work on Windows too (path::string() would throw there).
    std::string ToUtf8(const std::filesystem::path& path);           // generic: '/' separators
    std::filesystem::path FromUtf8(const std::string& text);

    // Small file helpers shared by the project code. WriteTextFile writes to a temporary file
    // first and renames it, so a crash never leaves a half-written file behind.
    bool ReadTextFile(const std::filesystem::path& path, std::string& text);
    bool WriteTextFile(const std::filesystem::path& path, const std::string& text);
}
