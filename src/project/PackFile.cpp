// RayEngine - pack files.
// Copyright (c) 2026 RayEngine contributors.

#include "project/PackFile.h"

#include <algorithm>
#include <cstring>

#include <zstd.h>

namespace ray
{
    namespace
    {
        constexpr char kMagic[8] = { 'R', 'A', 'Y', 'P', 'A', 'C', 'K', '\0' };
        constexpr uint64_t kHeaderBytes = 8 + 4 + 4 + 8;

        template <typename T> void Put(std::ofstream& out, T value)
        {
            out.write(reinterpret_cast<const char*>(&value), sizeof value);
        }
        template <typename T> bool Get(std::ifstream& in, T& value)
        {
            return bool(in.read(reinterpret_cast<char*>(&value), sizeof value));
        }
    }

    uint64_t PackHash(const void* data, size_t size, uint64_t hash)
    {
        const auto* bytes = static_cast<const uint8_t*>(data);
        for (size_t i = 0; i < size; ++i)
        {
            hash ^= bytes[i];
            hash *= 1099511628211ull;
        }
        return hash;
    }

    bool PackWriter::Open(const std::filesystem::path& file, std::string& error)
    {
        m_file = file;
        std::error_code ec;
        if (file.has_parent_path())
            std::filesystem::create_directories(file.parent_path(), ec);
        m_out.open(file, std::ios::binary | std::ios::trunc);
        if (!m_out)
        {
            error = "couldn't write " + file.string();
            return false;
        }
        m_out.write(kMagic, sizeof kMagic);
        Put<uint32_t>(m_out, kPackVersion);
        Put<uint32_t>(m_out, 0);   // (the count and the table's place: Finish fills them in)
        Put<uint64_t>(m_out, 0);
        m_offset = kHeaderBytes;
        return bool(m_out);
    }

    bool PackWriter::Add(const std::string& path, const void* bytes, size_t size, std::string& error)
    {
        if (m_byPath.count(path))
            return true;
        Entry entry;
        entry.path = path;
        entry.offset = m_offset;
        entry.size = size;
        entry.hash = PackHash(bytes, size);
        entry.stored = size;
        const char* data = static_cast<const char*>(bytes);
        std::vector<char> compressed;
        if (m_level > 0 && size >= 64)
        {
            compressed.resize(ZSTD_compressBound(size));
            const size_t made = ZSTD_compress(compressed.data(), compressed.size(), bytes, size, m_level);
            if (!ZSTD_isError(made) && made < size - size / 20)
            {
                entry.method = 1;
                entry.stored = made;
                data = compressed.data();
            }
        }
        m_out.write(data, std::streamsize(entry.stored));
        if (!m_out)
        {
            error = "couldn't write " + m_file.string() + " (the disk full?)";
            return false;
        }
        m_offset += entry.stored;
        m_before += size;
        m_byPath[path] = m_entries.size();
        m_entries.push_back(std::move(entry));
        return true;
    }

    bool PackWriter::AddFile(const std::string& path, const std::filesystem::path& source, std::string& error)
    {
        std::ifstream in(source, std::ios::binary | std::ios::ate);
        if (!in)
        {
            error = "couldn't read " + source.string();
            return false;
        }
        const std::streamsize size = in.tellg();
        in.seekg(0);
        std::vector<char> bytes(size_t(std::max<std::streamsize>(size, 0)));
        if (size > 0 && !in.read(bytes.data(), size))
        {
            error = "couldn't read " + source.string();
            return false;
        }
        return Add(path, bytes.data(), bytes.size(), error);
    }

    bool PackWriter::Finish(std::string& error)
    {
        const uint64_t table = m_offset;
        for (const Entry& entry : m_entries)
        {
            Put<uint32_t>(m_out, uint32_t(entry.path.size()));
            m_out.write(entry.path.data(), std::streamsize(entry.path.size()));
            Put<uint64_t>(m_out, entry.offset);
            Put<uint64_t>(m_out, entry.size);
            Put<uint64_t>(m_out, entry.hash);
            Put<uint64_t>(m_out, entry.stored);
            Put<uint32_t>(m_out, entry.method);
        }
        m_out.seekp(8 + 4);
        Put<uint32_t>(m_out, uint32_t(m_entries.size()));
        Put<uint64_t>(m_out, table);
        m_out.close();
        if (m_out.fail())
        {
            error = "couldn't finish " + m_file.string();
            return false;
        }
        return true;
    }

    bool PackReader::Open(const std::filesystem::path& file, std::string& error)
    {
        m_file = file;
        m_entries.clear();
        std::ifstream in(file, std::ios::binary);
        char magic[8] = {};
        uint32_t version = 0, count = 0;
        uint64_t table = 0;
        if (!in || !in.read(magic, sizeof magic) || std::memcmp(magic, kMagic, sizeof magic) != 0)
        {
            error = file.string() + " isn't a game's pack file";
            return false;
        }
        if (!Get(in, version) || version < 1 || version > kPackVersion)
        {
            error = file.string() + " was made by another version of the engine (pack version " + std::to_string(version) + ")";
            return false;
        }
        if (!Get(in, count) || !Get(in, table) || !in.seekg(std::streamoff(table)))
        {
            error = file.string() + " is damaged (its table is missing)";
            return false;
        }
        for (uint32_t i = 0; i < count; ++i)
        {
            uint32_t length = 0;
            Entry entry;
            std::string path;
            if (!Get(in, length) || length > 4096)
            {
                error = file.string() + " is damaged (its table)";
                return false;
            }
            path.resize(length);
            if (!in.read(path.data(), length) || !Get(in, entry.offset) || !Get(in, entry.size) || !Get(in, entry.hash))
            {
                error = file.string() + " is damaged (its table)";
                return false;
            }
            entry.stored = entry.size;
            if (version >= 2 && (!Get(in, entry.stored) || !Get(in, entry.method) || entry.method > 1))
            {
                error = file.string() + " is damaged (its table)";
                return false;
            }
            m_entries[path] = entry;
        }
        return true;
    }

    bool PackReader::HasFolder(const std::string& path) const
    {
        if (path.empty())
            return !m_entries.empty();
        const std::string prefix = path.back() == '/' ? path : path + "/";
        const auto it = m_entries.lower_bound(prefix);
        return it != m_entries.end() && it->first.compare(0, prefix.size(), prefix) == 0;
    }

    bool PackReader::Read(const std::string& path, std::vector<uint8_t>& bytes, std::string* error) const
    {
        const auto it = m_entries.find(path);
        if (it == m_entries.end())
            return false;
        std::ifstream in(m_file, std::ios::binary);
        std::vector<uint8_t> stored(size_t(it->second.stored));
        if (!in || !in.seekg(std::streamoff(it->second.offset))
            || (!stored.empty() && !in.read(reinterpret_cast<char*>(stored.data()), std::streamsize(stored.size()))))
        {
            if (error)
                *error = "couldn't read " + path + " from " + m_file.string();
            return false;
        }
        bool damaged = false;
        if (it->second.method == 1)
        {
            bytes.resize(size_t(it->second.size));
            const size_t made = ZSTD_decompress(bytes.data(), bytes.size(), stored.data(), stored.size());
            damaged = ZSTD_isError(made) || made != bytes.size();
        }
        else
            bytes = std::move(stored);
        if (damaged || PackHash(bytes.data(), bytes.size()) != it->second.hash)
        {
            if (error)
                *error = path + " in " + m_file.string() + " has been changed or damaged";
            bytes.clear();
            return false;
        }
        return true;
    }

    bool PackReader::Span(const std::string& path, uint64_t& offset, uint64_t& size) const
    {
        const auto it = m_entries.find(path);
        if (it == m_entries.end() || it->second.method != 0)
            return false;
        offset = it->second.offset;
        size = it->second.size;
        return true;
    }

    uint64_t PackReader::Size(const std::string& path) const
    {
        const auto it = m_entries.find(path);
        return it == m_entries.end() ? 0 : it->second.size;
    }

    std::vector<std::string> PackReader::List(const std::string& path) const
    {
        std::vector<std::string> out;
        const std::string prefix = path.empty() ? std::string() : (path.back() == '/' ? path : path + "/");
        for (auto it = m_entries.lower_bound(prefix); it != m_entries.end() && it->first.compare(0, prefix.size(), prefix) == 0; ++it)
            out.push_back(it->first.substr(prefix.size()));
        return out;
    }
}
