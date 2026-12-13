// RayEngine - pack files (game builds GB4, docs/plans/game-build.md): a game's data in one file,
// not loose copies of the project's: faster to open (one file, read in large pieces) and not edited
// by hand. Each file is compressed with zstd where that makes it smaller (since version 2; the author,
// 2026-10-27: a 500 MB game), with a hash of its bytes checked when it's read (a damaged or edited
// file is refused, not used). No GPU, tested.
//
// Layout (little-endian): "RAYPACK" and a zero byte; a uint32 version (2); a uint32 count; a uint64
// offset of the table; the files' bytes one after another; the table: per file a uint32 path length,
// the path (UTF-8, '/' separators, relative to the game's root: "Assets/Scenes/Forest.scene"), a
// uint64 offset, a uint64 size (as read), a uint64 hash (FNV-1a of the bytes as read), and (version
// 2) a uint64 stored size and a uint32 method (0 as they are, 1 zstd). Version 1 packs (no
// compression) are still read.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace ray
{
    inline constexpr uint32_t kPackVersion = 2;

    uint64_t PackHash(const void* data, size_t size, uint64_t hash = 1469598103934665603ull);

    // Writes a pack, a file at a time (streamed: a game's data needn't fit in memory).
    class PackWriter
    {
    public:
        bool Open(const std::filesystem::path& file, std::string& error);
        // How hard each file is compressed (zstd's level: 1 fast to 19 small; 0 none). Set before adding.
        // Decompressing is as fast whatever the level. A file is stored compressed only if that saves
        // a twentieth or more.
        void SetCompression(int level) { m_level = level; }
        [[nodiscard]] int Compression() const { return m_level; }
        // Adds `bytes` as `path`. A path added twice keeps the first.
        bool Add(const std::string& path, const void* bytes, size_t size, std::string& error);
        // Adds the file on disk at `source` as `path`.
        bool AddFile(const std::string& path, const std::filesystem::path& source, std::string& error);
        // Writes the table and closes the file.
        bool Finish(std::string& error);
        [[nodiscard]] size_t Count() const { return m_entries.size(); }
        [[nodiscard]] uint64_t Bytes() const { return m_offset; }   // as stored
        [[nodiscard]] uint64_t BytesBefore() const { return m_before; }   // before compression

    private:
        struct Entry
        {
            std::string path;
            uint64_t offset = 0, size = 0, hash = 0, stored = 0;
            uint32_t method = 0;
        };
        int m_level = 9;
        uint64_t m_before = 0;
        std::ofstream m_out;
        std::filesystem::path m_file;
        std::vector<Entry> m_entries;
        std::map<std::string, size_t> m_byPath;
        uint64_t m_offset = 0;
    };

    // Reads a pack. Reads open the file anew, so any thread may read at once.
    class PackReader
    {
    public:
        bool Open(const std::filesystem::path& file, std::string& error);
        [[nodiscard]] bool Has(const std::string& path) const { return m_entries.count(path) != 0; }
        // Whether any file is inside the folder `path` ("" the root).
        [[nodiscard]] bool HasFolder(const std::string& path) const;
        // A file's bytes; false if it isn't there, or its bytes don't match their hash (`error` says).
        bool Read(const std::string& path, std::vector<uint8_t>& bytes, std::string* error = nullptr) const;
        [[nodiscard]] uint64_t Size(const std::string& path) const;
        // Where a file stored as it is (not compressed) lies in the pack: read a part at a time (a
        // streamed sound). False for a compressed one, or one that isn't there. Not checked against its
        // hash (Read checks).
        bool Span(const std::string& path, uint64_t& offset, uint64_t& size) const;
        // Every file's path inside the folder `path` ("" the root), at any depth, relative to it.
        [[nodiscard]] std::vector<std::string> List(const std::string& path) const;
        [[nodiscard]] size_t Count() const { return m_entries.size(); }
        [[nodiscard]] const std::filesystem::path& File() const { return m_file; }

    private:
        struct Entry
        {
            uint64_t offset = 0, size = 0, hash = 0, stored = 0;
            uint32_t method = 0;
        };
        std::filesystem::path m_file;
        std::map<std::string, Entry> m_entries;
    };
}
