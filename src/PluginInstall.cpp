// RayEngine - installing a denoiser plugin's files.
// Copyright (c) 2026 RayEngine contributors.

#include "PluginInstall.h"

#include "BackgroundCommand.h"
#include "project/AssetMeta.h"
#include "project/Sha256.h"

#include <algorithm>
#include <cctype>

namespace fs = std::filesystem;

namespace ray
{
    namespace
    {
        // A program run to its end; its last lines of output are the error when it fails.
        bool RunTool(const char* program, const std::vector<std::string>& arguments, std::string& error)
        {
            BackgroundCommand command;
            command.Start(program, arguments);
            command.Wait();
            const std::vector<std::string> output = command.TakeOutput();
            const std::optional<int> code = command.TakeExitCode();
            if (code && *code == 0)
                return true;
            error = std::string(program) + " failed";
            if (!output.empty())
                error += ": " + output.back();
            return false;
        }

        std::string Lower(std::string text)
        {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            return text;
        }

        // A name beside the plugin: a plain file name, nothing that leaves the folder.
        bool PlainName(const std::string& name)
        {
            return !name.empty() && name.find_first_of("/\\:") == std::string::npos && name != "." && name != "..";
        }
    }

    PluginInstallTools SystemInstallTools()
    {
        PluginInstallTools tools;
        tools.fetch = [](const std::string& url, const fs::path& file, std::string& error) {
            // (--fail: a "not found" page isn't kept as the file. --location: GitHub's releases redirect.)
            if (RunTool("curl", { "--fail", "--location", "--silent", "--show-error", "--output", ToUtf8(file), url }, error))
                return true;
#ifndef _WIN32
            // (Some Linux desktops come with wget and no curl.)
            std::string second;
            if (RunTool("wget", { "--quiet", "--output-document", ToUtf8(file), url }, second))
                return true;
            error += "; " + second + " (Linux needs curl or wget to download)";
#endif
            return false;
        };
        tools.unzip = [](const fs::path& archive, const std::vector<std::string>& entries, const fs::path& folder, std::string& error) {
            std::vector<std::string> arguments = { "-xf", ToUtf8(archive), "-C", ToUtf8(folder) };
            arguments.insert(arguments.end(), entries.begin(), entries.end());
#ifdef _WIN32
            return RunTool("tar", arguments, error);   // (Windows' tar is bsdtar: it reads zip archives)
#else
            // (Linux's usual tar, GNU's, reads a .tar.gz but not a zip archive: bsdtar where it's installed, else tar, else unzip.)
            std::string first, second;
            if (RunTool("bsdtar", arguments, first) || RunTool("tar", arguments, second))
                return true;
            std::vector<std::string> unzip = { "-o", "-q", ToUtf8(archive) };
            unzip.insert(unzip.end(), entries.begin(), entries.end());
            unzip.insert(unzip.end(), { "-d", ToUtf8(folder) });
            if (RunTool("unzip", unzip, error))
                return true;
            error = first + "; " + error + " (Linux needs bsdtar or unzip to take files out of a zip archive)";
            return false;
#endif
        };
        return tools;
    }

    bool InstallPluginFiles(const std::vector<PluginDownload>& downloads, const fs::path& folder, const fs::path& working,
        const PluginInstallTools& tools, const std::function<void(const std::string&)>& step, std::string& error, const PluginInstallStep& last)
    {
        std::error_code ec;
        fs::remove_all(working, ec);
        fs::create_directories(working, ec);
        if (ec)
        {
            error = "Couldn't make a working folder (" + working.string() + "): " + ec.message();
            return false;
        }
        const auto say = [&](const std::string& text) {
            if (step)
                step(text);
        };
        // Everything fetched and checked first; moved beside the plugin only once all of it is right.
        // (With a last step of the plugin's: everything goes to `staged` first, the step runs there, and what is kept is moved.)
        std::vector<std::pair<fs::path, fs::path>> moves;
        const fs::path staged = folder / ".installing";
        bool ok = true;
        for (size_t i = 0; ok && i < downloads.size(); ++i)
        {
            const PluginDownload& download = downloads[i];
            const fs::path fetched = working / ("download" + std::to_string(i));
            if (download.url.rfind("https://", 0) != 0)
            {
                error = "The plugin names a download that isn't https (" + download.url + ").";
                ok = false;
                break;
            }
            say(download.megabytes ? "Downloading (about " + std::to_string(download.megabytes) + " MB)..." : std::string("Downloading..."));
            if (!tools.fetch(download.url, fetched, error))
            {
                error = "The download failed (" + download.url + "): " + error;
                ok = false;
                break;
            }
            say("Checking the download...");
            const std::string hash = Sha256HexOfFile(fetched);
            if (hash.empty() || hash != Lower(download.sha256))
            {
                error = "The download isn't the file the plugin expects (" + download.url + "): nothing was installed.";
                ok = false;
                break;
            }
            std::vector<std::string> entries;
            std::vector<std::pair<std::string, std::string>> files = download.files;
            files.insert(files.end(), download.forInstall.begin(), download.forInstall.end());
            for (const auto& file : files)
            {
                if (!PlainName(file.second))
                {
                    error = "The plugin names a file outside its own folder (" + file.second + ").";
                    ok = false;
                    break;
                }
                if (!file.first.empty())
                    entries.push_back(file.first);
            }
            if (!ok)
                break;
            const fs::path unpacked = working / ("unpacked" + std::to_string(i));
            if (!entries.empty())
            {
                say("Unpacking...");
                fs::create_directories(unpacked, ec);
                if (!tools.unzip(fetched, entries, unpacked, error))
                {
                    error = "Couldn't unpack the download: " + error;
                    ok = false;
                    break;
                }
            }
            for (const auto& file : files)
            {
                const fs::path from = file.first.empty() ? fetched : unpacked / fs::path(file.first);
                if (!fs::is_regular_file(from, ec))
                {
                    error = "The download doesn't hold " + file.first + ".";
                    ok = false;
                    break;
                }
                moves.emplace_back(from, (last ? staged : folder) / file.second);
            }
        }
        const auto put = [&] {
            for (const auto& move : moves)
            {
                fs::copy_file(move.first, move.second, fs::copy_options::overwrite_existing, ec);
                if (ec)
                {
                    error = "Couldn't write " + move.second.string() + ": " + ec.message();
                    return false;
                }
            }
            return true;
        };
        if (ok && last)
        {
            say("Putting it together...");
            fs::remove_all(staged, ec);
            fs::create_directories(staged, ec);
            ok = put();
            if (ok && !last(staged, error))
            {
                error = "Couldn't finish installing: " + error;
                ok = false;
            }
            moves.clear();
            for (const PluginDownload& download : downloads)
                for (const std::string& file : download.Kept())
                {
                    if (ok && (!PlainName(file) || !fs::is_regular_file(staged / file, ec)))
                    {
                        error = "Couldn't finish installing: " + file + " wasn't made.";
                        ok = false;
                    }
                    moves.emplace_back(staged / file, folder / file);
                }
        }
        if (ok)
        {
            say("Installing...");
            ok = put();
            // (A failure part way: what was written is taken back, so the plugin still reads as not installed.)
            if (!ok)
                for (const auto& move : moves)
                    fs::remove(move.second, ec);
        }
        fs::remove_all(staged, ec);
        fs::remove_all(working, ec);
        return ok;
    }

    PluginInstall::~PluginInstall()
    {
        if (m_thread.joinable())
        {
            if (m_state->running.load())
                m_thread.detach();   // (the editor closing mid-download: it finishes or fails on its own)
            else
                m_thread.join();
        }
    }

    void PluginInstall::Start(const std::vector<PluginDownload>& downloads, const fs::path& folder, PluginInstallTools tools, PluginInstallStep last)
    {
        if (m_state->running.load())
            return;
        if (m_thread.joinable())
            m_thread.join();
        m_state = std::make_shared<State>();
        m_state->running = true;
        m_state->status = "Starting...";
        std::error_code ec;
        m_state->working = fs::temp_directory_path(ec) / "RayEnginePluginInstall";
        m_started = true;
        m_thread = std::thread([state = m_state, downloads, folder, tools = std::move(tools), last = std::move(last)] {
            std::string error;
            const bool ok = InstallPluginFiles(downloads, folder, state->working, tools, [&](const std::string& text) {
                std::lock_guard lock(state->mutex);
                state->status = text;
            }, error, last);
            {
                std::lock_guard lock(state->mutex);
                state->status = ok ? "Installed." : error;
            }
            state->succeeded = ok;
            state->running = false;
        });
    }

    std::string PluginInstall::Status() const
    {
        std::lock_guard lock(m_state->mutex);
        return m_state->status;
    }

    uint32_t PluginInstall::DownloadedMegabytes() const
    {
        std::error_code ec;
        uint64_t bytes = 0;
        for (fs::directory_iterator it(m_state->working, ec), end; !ec && it != end; it.increment(ec))
            if (it->is_regular_file(ec))
                bytes += it->file_size(ec);
        return uint32_t(bytes >> 20);
    }
}
