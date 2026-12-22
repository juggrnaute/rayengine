// RayEngine - a Mac app's folder.
// Copyright (c) 2026 RayEngine contributors.

#include "MacApp.h"

#include "project/AssetMeta.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <vector>

#ifdef __APPLE__
#include <sys/wait.h>
#endif

namespace fs = std::filesystem;

namespace ray
{
    namespace
    {
        std::string XmlText(std::string_view text)
        {
            std::string out;
            for (const char c : text)
            {
                if (c == '&')
                    out += "&amp;";
                else if (c == '<')
                    out += "&lt;";
                else if (c == '>')
                    out += "&gt;";
                else
                    out += c;
            }
            return out;
        }

        // What macOS knows the game by: letters, digits and hyphens only, and never the same for two names that
        // differ only in what's left out.
        std::string Identifier(std::string_view name)
        {
            std::string out;
            uint32_t hash = 2166136261u;   // (FNV-1a)
            for (const char c : name)
            {
                const unsigned char u = static_cast<unsigned char>(c);
                hash = (hash ^ u) * 16777619u;
                if (u < 128 && std::isalnum(u))
                    out += char(std::tolower(u));
                else if (!out.empty() && out.back() != '-')
                    out += '-';
            }
            while (!out.empty() && out.back() == '-')
                out.pop_back();
            char tail[12];
            std::snprintf(tail, sizeof tail, "%08x", hash);
            return "rayengine.game." + (out.empty() ? std::string() : out + "-") + tail;
        }

#ifdef __APPLE__
        // Runs a command, its arguments quoted for the shell; what it said goes in `said`.
        bool Run(const std::vector<std::string>& arguments, std::string& said)
        {
            std::string command;
            for (const std::string& argument : arguments)
            {
                command += command.empty() ? "'" : " '";
                for (const char c : argument)
                    command += c == '\'' ? std::string("'\\''") : std::string(1, c);
                command += "'";
            }
            said.clear();
            FILE* pipe = popen((command + " 2>&1").c_str(), "r");
            if (!pipe)
            {
                said = "couldn't run " + arguments.front();
                return false;
            }
            char buffer[512];
            while (fgets(buffer, sizeof buffer, pipe))
                said += buffer;
            const int status = pclose(pipe);
            while (!said.empty() && said.back() == '\n')
                said.pop_back();
            return WIFEXITED(status) && WEXITSTATUS(status) == 0;
        }
#endif
    }

    fs::path MacAppPath(const fs::path& inGame, const std::string& programName)
    {
        const fs::path contents = "Contents";
        if (inGame == fs::path(programName))
            return contents / "MacOS" / inGame;
        if (!inGame.has_parent_path() && inGame.extension() == ".dylib" && inGame.stem() != "Code")
            return contents / "Frameworks" / inGame;   // (the project's code stays beside its pack, where the player looks)
        return contents / "Resources" / inGame;
    }

    std::string MacGameInfoPlist(std::string_view name, const std::string& programName, bool icon)
    {
        std::string out = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                          "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
                          "<plist version=\"1.0\">\n<dict>\n";
        const auto text = [&](const char* key, const std::string& value) {
            out += std::string("\t<key>") + key + "</key>\n\t<string>" + XmlText(value) + "</string>\n";
        };
        text("CFBundlePackageType", "APPL");
        text("CFBundleInfoDictionaryVersion", "6.0");
        text("CFBundleName", std::string(name));
        text("CFBundleDisplayName", std::string(name));
        text("CFBundleExecutable", programName);
        text("CFBundleIdentifier", Identifier(name));
        text("CFBundleShortVersionString", "1.0");
        text("CFBundleVersion", "1");
        if (icon)
            text("CFBundleIconFile", "Game");
        text("LSApplicationCategoryType", "public.app-category.games");
        text("LSMinimumSystemVersion", "26.0");
        out += "\t<key>NSHighResolutionCapable</key>\n\t<true/>\n</dict>\n</plist>\n";
        return out;
    }

    bool SignMacApp(const fs::path& app, std::string& error)
    {
#ifdef __APPLE__
        std::string said;
        // (Finder's marks on files, which a synced Desktop adds: codesign refuses an app that has them.)
        Run({ "/usr/bin/xattr", "-cr", app.string() }, said);
        const auto sign = [&](const fs::path& what) {
            if (Run({ "/usr/bin/codesign", "--force", "--sign", "-", what.string() }, said))
                return true;
            error = "couldn't sign " + ToUtf8(what.filename()) + " (" + said + ")";
            return false;
        };
        std::vector<fs::path> inside;
        std::error_code ec;
        for (const char* folder : { "Frameworks", "Resources" })
            for (const auto& entry : fs::directory_iterator(app / "Contents" / folder, ec))
                if (entry.is_regular_file(ec) && entry.path().extension() == ".dylib" && entry.path().filename() != kAppleShaderConverter)
                    inside.push_back(entry.path());
        std::sort(inside.begin(), inside.end());
        for (const fs::path& library : inside)
            if (!sign(library))
                return false;
        if (!sign(app))   // (no --deep: it would sign Apple's library again)
            return false;
        if (Run({ "/usr/bin/codesign", "--verify", "--strict", app.string() }, said))
            return true;
        error = "its signature doesn't check out (" + said + ")";
        return false;
#else
        (void)app;
        error = "only a Mac signs an app";
        return false;
#endif
    }
}
