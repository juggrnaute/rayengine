// RayEngine - Texture Quality's files (assets/ReducedTextureFiles.h).
// Copyright (c) 2026 RayEngine contributors.

#include "assets/ReducedTextureFiles.h"

#include "assets/TextureCompress.h"

#include <donut/core/vfs/VFS.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace ray
{
    namespace
    {
        class Reduced : public donut::vfs::IFileSystem
        {
        public:
            Reduced(donut::vfs::IFileSystem* files, std::filesystem::path folder, uint32_t quality)
                : m_files(files), m_folder(std::move(folder)), m_quality(quality) {}

            bool folderExists(const std::filesystem::path& name) override { return m_files->folderExists(Inside(name)); }
            bool fileExists(const std::filesystem::path& name) override { return m_files->fileExists(Inside(name)); }
            std::shared_ptr<donut::vfs::IBlob> readFile(const std::filesystem::path& name) override
            {
                std::shared_ptr<donut::vfs::IBlob> whole = m_files->readFile(Inside(name));
                if (!whole || whole->size() == 0)
                    return whole;
                const uint8_t* bytes = static_cast<const uint8_t*>(whole->data());
                // (Its header says what it is and how big: only then is it copied.)
                DdsInfo info;
                const std::vector<uint8_t> header(bytes, bytes + std::min<size_t>(whole->size(), 148));
                if (!ReadDdsInfo(header, info) || !info.bc7)
                    return whole;
                const uint32_t drop = TextureMipsToDrop(info.width, info.height, info.mips, m_quality);
                std::vector<uint8_t> file(bytes, bytes + whole->size());
                if (!DropDdsMips(file, drop))
                    return whole;
                void* data = std::malloc(file.size());
                if (!data)
                    return whole;
                std::memcpy(data, file.data(), file.size());
                return std::make_shared<donut::vfs::Blob>(data, file.size());
            }
            bool writeFile(const std::filesystem::path&, const void*, size_t) override { return false; }
            int enumerateFiles(const std::filesystem::path& path, const std::vector<std::string>& extensions,
                donut::vfs::enumerate_callback_t callback, bool allowDuplicates) override
            {
                return m_files->enumerateFiles(Inside(path), extensions, callback, allowDuplicates);
            }
            int enumerateDirectories(const std::filesystem::path& path, donut::vfs::enumerate_callback_t callback, bool allowDuplicates) override
            {
                return m_files->enumerateDirectories(Inside(path), callback, allowDuplicates);
            }

        private:
            std::filesystem::path Inside(const std::filesystem::path& name) const
            {
                std::string relative = name.generic_string();
                while (!relative.empty() && relative.front() == '/')
                    relative.erase(relative.begin());
                return relative.empty() ? m_folder : m_folder / relative;
            }
            donut::vfs::IFileSystem* m_files;
            std::filesystem::path m_folder;
            uint32_t m_quality;
        };
    }

    std::shared_ptr<donut::vfs::IFileSystem> ReducedTextureFiles(donut::vfs::IFileSystem* files, std::filesystem::path folder, uint32_t quality)
    {
        return std::make_shared<Reduced>(files, std::move(folder), quality);
    }

    const char* TextureQualityFolder(uint32_t quality)
    {
        return quality == 0 ? "/cache" : quality == 1 ? "/cache-half" : "/cache-quarter";
    }
}
