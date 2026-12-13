// RayEngine - helpers for tests that touch the file system: a fresh temporary folder per test,
// removed afterwards, and small file writers.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <chrono>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>

namespace ray::test
{
    class TempFolder
    {
    public:
        TempFolder()
        {
            std::random_device device;
            m_path = std::filesystem::temp_directory_path() / ("rayengine-test-" + std::to_string(device()) + std::to_string(device()));
            std::filesystem::create_directories(m_path);
        }
        ~TempFolder()
        {
            std::error_code ec;
            std::filesystem::remove_all(m_path, ec);
        }
        TempFolder(const TempFolder&) = delete;
        TempFolder& operator=(const TempFolder&) = delete;

        const std::filesystem::path& Path() const { return m_path; }
        std::filesystem::path operator/(const std::string& relative) const { return m_path / relative; }

    private:
        std::filesystem::path m_path;
    };

    // Writes a file (making its folder) and gives it an explicit modification time, so tests
    // don't depend on the clock moving between two writes.
    inline void WriteFile(const std::filesystem::path& path, const std::string& content, int secondsAfterBase = 0)
    {
        std::filesystem::create_directories(path.parent_path());
        {
            std::ofstream file(path, std::ios::binary | std::ios::trunc);
            file << content;
        }
        static const auto base = std::filesystem::file_time_type::clock::now() - std::chrono::hours(1);
        std::filesystem::last_write_time(path, base + std::chrono::seconds(secondsAfterBase));
    }

    inline std::string ReadFile(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(file), {});
    }
}
