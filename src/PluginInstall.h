// RayEngine - installing a denoiser plugin's files (render/DenoiserPlugin.h): what its maker publishes and the
// plugin needs beside itself, downloaded from its maker once the user accepts its maker's terms (Edit > Graphics
// Settings, Install). Each download is checked against the SHA-256 the plugin names before anything of it is
// kept; a zip archive has the named files taken out. In the background: the editor stays usable. No GPU; tested
// with the fetching and unpacking replaced.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "render/DenoiserPlugin.h"

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace ray
{
    struct PluginInstallTools
    {
        // Downloads `url` into `file`. False, and `error`: it didn't.
        std::function<bool(const std::string& url, const std::filesystem::path& file, std::string& error)> fetch;
        // Takes `entries` (paths inside it) out of the zip archive (elsewhere than on Windows a .tar.gz too) `archive` into `folder`, keeping their paths.
        std::function<bool(const std::filesystem::path& archive, const std::vector<std::string>& entries, const std::filesystem::path& folder,
            std::string& error)> unzip;
    };
    // Windows' own curl.exe and tar.exe (both part of Windows 10 and later). Elsewhere curl, and bsdtar or unzip for a zip
    // archive (the usual Linux tar can't read one, and is used for a .tar.gz); wget where there's no curl.
    [[nodiscard]] PluginInstallTools SystemInstallTools();

    // The downloads fetched, checked and put into `folder`, one after another. False, and `error` in plain words:
    // nothing is left half done in `folder` (files are moved in only once every download checked out).
    // `last`: the plugin's own last step, run on the checked files in a folder inside `folder`, made and removed (a program in it
    // has to run, which the system's folder for temporary files may not allow).
    // `working`: a scratch folder, made and removed. `step`: told what is happening, for a status line.
    bool InstallPluginFiles(const std::vector<PluginDownload>& downloads, const std::filesystem::path& folder,
        const std::filesystem::path& working, const PluginInstallTools& tools, const std::function<void(const std::string&)>& step,
        std::string& error, const PluginInstallStep& last = {});

    // The same, on a thread of its own.
    class PluginInstall
    {
    public:
        ~PluginInstall();
        void Start(const std::vector<PluginDownload>& downloads, const std::filesystem::path& folder, PluginInstallTools tools,
            PluginInstallStep last = {});
        [[nodiscard]] bool Running() const { return m_state->running.load(); }
        // Finished, and how: after Start, once not Running.
        [[nodiscard]] bool Started() const { return m_started; }
        [[nodiscard]] bool Succeeded() const { return m_state->succeeded.load(); }
        [[nodiscard]] std::string Status() const;   // what it is doing, or why it failed
        // How much of the download is there so far, megabytes (the status line's number).
        [[nodiscard]] uint32_t DownloadedMegabytes() const;

    private:
        struct State
        {
            std::atomic<bool> running = false;
            std::atomic<bool> succeeded = false;
            mutable std::mutex mutex;
            std::string status;
            std::filesystem::path working;
        };
        std::shared_ptr<State> m_state = std::make_shared<State>();
        std::thread m_thread;
        bool m_started = false;
    };
}
