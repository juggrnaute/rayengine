// RayEngine - where a game's files are read from.
// Copyright (c) 2026 RayEngine contributors.

#include "project/ContentFiles.h"

#include <donut/core/vfs/VFS.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <set>
#include <sstream>

namespace fs = std::filesystem;

namespace ray::ContentFiles
{
    namespace
    {
        std::mutex g_mutex;
        fs::path g_root;
        std::shared_ptr<const PackReader> g_pack;

        // The path inside the pack ("" with `inside` false when it isn't under the root).
        std::string Relative(const fs::path& path, bool& inside, std::shared_ptr<const PackReader>& pack)
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            pack = g_pack;
            inside = false;
            if (!pack)
                return {};
            const fs::path relative = path.lexically_normal().lexically_relative(g_root);
            if (relative.empty() || *relative.begin() == "..")
                return {};
            inside = true;
            const std::u8string text = relative.generic_u8string();
            std::string out(text.begin(), text.end());
            return out == "." ? std::string() : out;
        }

        class PackSystem : public donut::vfs::IFileSystem
        {
        public:
            PackSystem(std::shared_ptr<const PackReader> pack, std::string base) : m_pack(std::move(pack)), m_base(std::move(base)) {}

            bool folderExists(const fs::path& name) override { return m_pack->HasFolder(Inside(name)); }
            bool fileExists(const fs::path& name) override { return m_pack->Has(Inside(name)); }
            std::shared_ptr<donut::vfs::IBlob> readFile(const fs::path& name) override
            {
                std::vector<uint8_t> bytes;
                if (!m_pack->Read(Inside(name), bytes))
                    return nullptr;
                void* data = std::malloc(std::max<size_t>(bytes.size(), 1));
                if (!data)
                    return nullptr;
                if (!bytes.empty())
                    std::memcpy(data, bytes.data(), bytes.size());
                return std::make_shared<donut::vfs::Blob>(data, bytes.size());
            }
            bool writeFile(const fs::path&, const void*, size_t) override { return false; }
            int enumerateFiles(const fs::path& path, const std::vector<std::string>& extensions, donut::vfs::enumerate_callback_t callback,
                bool) override
            {
                int found = 0;
                for (const std::string& file : m_pack->List(Inside(path)))
                {
                    if (file.find('/') != std::string::npos)
                        continue;   // (this folder's own files only)
                    bool wanted = extensions.empty();
                    for (const std::string& extension : extensions)
                        wanted = wanted || (file.size() >= extension.size() && file.compare(file.size() - extension.size(), extension.size(), extension) == 0);
                    if (wanted)
                    {
                        callback(file);
                        ++found;
                    }
                }
                return found;
            }
            int enumerateDirectories(const fs::path& path, donut::vfs::enumerate_callback_t callback, bool) override
            {
                std::set<std::string> folders;
                for (const std::string& file : m_pack->List(Inside(path)))
                    if (const size_t slash = file.find('/'); slash != std::string::npos)
                        folders.insert(file.substr(0, slash));
                for (const std::string& folder : folders)
                    callback(folder);
                return int(folders.size());
            }

        private:
            std::string Inside(const fs::path& name) const
            {
                std::string path = name.generic_string();
                while (!path.empty() && path.front() == '/')
                    path.erase(path.begin());
                return m_base.empty() ? path : path.empty() ? m_base : m_base + "/" + path;
            }
            std::shared_ptr<const PackReader> m_pack;
            std::string m_base;
        };
    }

    void Mount(const fs::path& root, std::shared_ptr<const PackReader> pack)
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_root = root.lexically_normal();
        g_pack = std::move(pack);
    }

    void Unmount()
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_root.clear();
        g_pack.reset();
    }

    std::shared_ptr<const PackReader> Mounted()
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        return g_pack;
    }

    bool InPack(const fs::path& path)
    {
        bool inside = false;
        std::shared_ptr<const PackReader> pack;
        Relative(path, inside, pack);
        return inside;
    }

    bool Locate(const fs::path& path, fs::path& file, uint64_t& offset, uint64_t& size)
    {
        bool inside = false;
        std::shared_ptr<const PackReader> pack;
        const std::string relative = Relative(path, inside, pack);
        if (inside)
        {
            if (!pack->Span(relative, offset, size))
                return false;
            file = pack->File();
            return true;
        }
        std::error_code ec;
        size = fs::file_size(path, ec);
        if (ec)
            return false;
        file = path;
        offset = 0;
        return true;
    }

    bool ReadBytes(const fs::path& path, std::vector<uint8_t>& bytes)
    {
        bool inside = false;
        std::shared_ptr<const PackReader> pack;
        const std::string relative = Relative(path, inside, pack);
        if (inside)
            return pack->Read(relative, bytes);
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        if (!file)
            return false;
        const std::streamsize size = file.tellg();
        file.seekg(0);
        bytes.resize(size_t(size > 0 ? size : 0));
        return bytes.empty() || bool(file.read(reinterpret_cast<char*>(bytes.data()), size));
    }

    bool ReadText(const fs::path& path, std::string& text)
    {
        std::vector<uint8_t> bytes;
        if (!ReadBytes(path, bytes))
            return false;
        text.assign(bytes.begin(), bytes.end());
        return true;
    }

    bool Exists(const fs::path& path)
    {
        bool inside = false;
        std::shared_ptr<const PackReader> pack;
        const std::string relative = Relative(path, inside, pack);
        if (inside)
            return pack->Has(relative) || pack->HasFolder(relative);
        std::error_code ec;
        return fs::exists(path, ec);
    }

    bool IsFolder(const fs::path& path)
    {
        bool inside = false;
        std::shared_ptr<const PackReader> pack;
        const std::string relative = Relative(path, inside, pack);
        if (inside)
            return pack->HasFolder(relative);
        std::error_code ec;
        return fs::is_directory(path, ec);
    }

    std::vector<std::string> ListFiles(const fs::path& folder)
    {
        bool inside = false;
        std::shared_ptr<const PackReader> pack;
        const std::string relative = Relative(folder, inside, pack);
        if (inside)
            return pack->List(relative);
        std::vector<std::string> files;
        std::error_code ec;
        for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
            if (it->is_regular_file(ec))
            {
                const std::u8string text = fs::relative(it->path(), folder, ec).generic_u8string();
                files.emplace_back(text.begin(), text.end());
            }
        return files;
    }

    std::shared_ptr<donut::vfs::IFileSystem> PackFileSystem(const fs::path& folder)
    {
        bool inside = false;
        std::shared_ptr<const PackReader> pack;
        const std::string relative = Relative(folder, inside, pack);
        if (!inside)
            return nullptr;
        return std::make_shared<PackSystem>(pack, relative);
    }
}
