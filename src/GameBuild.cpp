// RayEngine - File > Build Game.
// Copyright (c) 2026 RayEngine contributors.

#include "GameBuild.h"

#include "GameIcon.h"
#include "GamePack.h"
#include "MacApp.h"
#include "render/DenoiserPlugin.h"
#include "play/CodeBuild.h"
#include "play/GameCode.h"
#include "project/AssetDatabase.h"
#include "project/AssetMeta.h"
#include "project/Project.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <fstream>
#include <thread>

namespace fs = std::filesystem;

namespace ray
{
    namespace
    {
#ifdef _WIN32
        constexpr const char* kProgramSuffix = ".exe";
#else
        constexpr const char* kProgramSuffix = "";
#endif

        // `inner` is `outer` or inside it.
        bool IsInside(const fs::path& inner, const fs::path& outer)
        {
            std::error_code ec;
            const fs::path a = fs::weakly_canonical(fs::absolute(inner, ec), ec);
            const fs::path b = fs::weakly_canonical(fs::absolute(outer, ec), ec);
            auto i = a.begin();
            for (auto j = b.begin(); j != b.end(); ++j, ++i)
            {
                if (j->empty())
                    continue;   // (a trailing separator)
                if (i == a.end() || *i != *j)
                    return false;
            }
            return true;
        }

        bool SameFolder(const fs::path& a, const fs::path& b)
        {
            return IsInside(a, b) && IsInside(b, a);
        }

        void AddFolder(const fs::path& from, const fs::path& to, std::vector<GameFileCopy>& files)
        {
            std::error_code ec;
            for (auto it = fs::recursive_directory_iterator(from, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
                if (it->is_regular_file(ec))
                    files.push_back({ it->path(), to / it->path().lexically_relative(from) });
        }

        // A game built here before: its pack in the folder, or on a Mac inside an app in it.
        bool HasBuiltGame(const fs::path& output)
        {
            std::error_code ec;
#ifdef __APPLE__
            for (const auto& entry : fs::directory_iterator(output, ec))
                if (entry.path().extension() == ".app" && fs::exists(entry.path() / "Contents" / "Resources" / kGamePackName, ec))
                    return true;
            return false;
#else
            return fs::exists(output / kGamePackName, ec);
#endif
        }

        // Nothing in it (but the file Finder leaves in every folder it shows).
        bool IsEmptyFolder(const fs::path& folder)
        {
            std::error_code ec;
            for (const auto& entry : fs::directory_iterator(folder, ec))
                if (entry.path().filename() != ".DS_Store")
                    return false;
            return !ec;
        }

        // An engine's program or library: beside its resources in a build folder, in its app's MacOS and Frameworks otherwise.
        fs::path EngineBinary(const fs::path& engineFolder, const std::string& name)
        {
            std::error_code ec;
#ifdef __APPLE__
            for (const char* folder : { "MacOS", "Frameworks" })
                if (const fs::path inApp = engineFolder.parent_path() / folder / name;
                    engineFolder.filename() == "Resources" && fs::is_regular_file(inApp, ec))
                    return inApp;
#endif
            return engineFolder / name;
        }

        double Megabytes(uintmax_t bytes) { return double(bytes) / (1024.0 * 1024.0); }
    }

    std::string GameProgramName(std::string_view gameName)
    {
        std::string name;
        for (const char c : gameName)
        {
            const unsigned char u = static_cast<unsigned char>(c);
            if (u < 32 || std::string_view("<>:\"/\\|?*").find(c) != std::string_view::npos)
                continue;
            name += c;
        }
        // (Windows drops spaces and dots at the end of a file name, and a space at the start confuses.)
        while (!name.empty() && (name.back() == ' ' || name.back() == '.'))
            name.pop_back();
        while (!name.empty() && name.front() == ' ')
            name.erase(name.begin());
        std::string upper = name;
        std::transform(upper.begin(), upper.end(), upper.begin(), [](unsigned char c) { return char(std::toupper(c)); });
        static const char* const kReserved[] = { "CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6",
            "COM7", "COM8", "COM9", "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9" };
        for (const char* reserved : kReserved)
            if (upper == reserved)
                name += " Game";
        return name.empty() ? "Game" : name;
    }

    bool CheckGameFolder(const fs::path& output, const fs::path& projectFolder, const fs::path& engineFolder, std::string& error)
    {
        if (output.empty())
        {
            error = "Choose a folder to build the game into.";
            return false;
        }
        if (IsInside(output, projectFolder))
        {
            error = "The game can't be built inside the project's folder (" + ToUtf8(projectFolder) + "): choose a folder outside it.";
            return false;
        }
        if (!engineFolder.empty() && SameFolder(output, engineFolder))
        {
            error = "The game can't be built into the engine's own folder: choose another.";
            return false;
        }
        std::error_code ec;
        if (!fs::exists(output, ec))
            return true;
        if (!fs::is_directory(output, ec))
        {
            error = ToUtf8(output) + " is a file, not a folder.";
            return false;
        }
        if (IsEmptyFolder(output) || HasBuiltGame(output))
            return true;
        error = ToUtf8(output) + " has other files in it. Build into an empty or new folder (or one a game was built into before).";
        return false;
    }

    GameLayout GameLayoutFor(const fs::path& output, const std::string& programName)
    {
#ifdef __APPLE__
        const fs::path app = output / (programName + ".app");
        return { app, app / MacAppPath(programName, programName), app / "Contents" / "Resources" };
#else
        const fs::path program = output / (programName + kProgramSuffix);
        return { program, program, output };
#endif
    }

    bool GameNeedsEngineFile(const fs::path& to)
    {
        std::string path = to.generic_string();
        std::transform(path.begin(), path.end(), path.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        const fs::path name = fs::path(path).filename();
        // Beside the exe, never: NVIDIA's DLSS library or Streamline's (a denoiser plugin's files live in plugins/,
        // and go with the game only when installed; a build folder from before 2026-12-08 still has copies beside
        // the exe), and the tests' own libraries.
        if (path.find('/') == std::string::npos)
        {
            const std::string file = name.string();
            if (file.rfind("nvngx_", 0) == 0 || file.rfind("sl.", 0) == 0 || file == "testcode.dll"
                || (file.size() >= 14 && file.compare(file.size() - 14, 14, "testplugin.dll") == 0))
                return false;
        }
        // The shader tool's notes on what it compiled: only for compiling again, and they name this computer's folders.
        if (name.string().rfind(".shadermake", 0) == 0)
            return false;
        // DirectX 12's debug layer: only for --debug, which a game's players don't use.
        if (path == "d3d12/d3d12sdklayers.dll")
            return false;
        // The engine's shaders only the editor runs: the reference path tracer (2026-10-27: a game
        // has none), clicking to select and the selection outline, the deform bench.
        if (path.rfind("shaders/rayengine/", 0) == 0)
        {
            if (name == "pathtrace.bin" || name == "pathtracedxr.bin")
                return false;
            for (const char* folder : { "/editor/", "/bench/" })
                if (path.find(folder) != std::string::npos)
                    return false;
        }
        return true;
    }

    std::vector<GameFileCopy> EngineFilesForGame(const fs::path& engineFolder, const fs::path& sourceFolder, const std::string& programName,
        std::vector<std::string>& missing, std::vector<std::string>& warnings)
    {
        std::vector<GameFileCopy> files;
        std::error_code ec;
        const fs::path player = EngineBinary(engineFolder, std::string("RayPlayer") + kProgramSuffix);
        if (fs::is_regular_file(player, ec))
            files.push_back({ player, programName + kProgramSuffix });
        else
            missing.push_back("the player (" + ToUtf8(player) + "): build the RayPlayer target");
        // The runtime libraries beside the programs (Visual C++'s, the upscaler's).
        for (const auto& entry : fs::directory_iterator(engineFolder, ec))
        {
            std::string extension = entry.path().extension().string();
            std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            // (Not the tests' sample code library, built beside the programs.)
            if (extension == ".dll" && entry.is_regular_file(ec) && entry.path().stem() != "TestCode")
                files.push_back({ entry.path(), entry.path().filename() });
        }
        // The Mac's graphics (cmake/MacNri.cmake): the player doesn't start without them.
#ifdef __APPLE__
        for (const char* library : { "libNRI.dylib", kAppleShaderConverter })
        {
            const fs::path from = EngineBinary(engineFolder, library);
            if (fs::is_regular_file(from, ec))
                files.push_back({ from, library });
            else
                missing.push_back("the graphics library (" + ToUtf8(from) + "): build the RayPlayer target");
        }
#endif
        // FSR 3.1 on Linux (cmake/FsrLinux.cmake): the one library of the engine's own there.
        if (fs::is_regular_file(engineFolder / "libray_fsr31.so", ec))
            files.push_back({ engineFolder / "libray_fsr31.so", "libray_fsr31.so" });
        // RayDenoiser's network, where the engine has one beside it: without it the game has no denoiser of the
        // engine's own (found missing from games 2026-12-08, once no other denoiser was built in).
        if (fs::is_regular_file(engineFolder / "raydenoiser.rdnn", ec))
            files.push_back({ engineFolder / "raydenoiser.rdnn", "raydenoiser.rdnn" });
        else
            warnings.push_back("No raydenoiser.rdnn beside the engine (" + ToUtf8(engineFolder / "raydenoiser.rdnn")
                + "): the game is built without RayDenoiser, and its picture stays noisy unless a denoiser plugin goes with it.");
        if (fs::is_directory(engineFolder / "D3D12", ec))
            AddFolder(engineFolder / "D3D12", "D3D12", files);
        // An installed denoiser plugin with its maker's files (render/DenoiserPlugin.h): the game runs it as the
        // editor does. Whoever ships the game ships them under their maker's terms.
        // (Only one with everything it needs: a plugin whose maker's files were never installed stays behind.)
        if (DenoiserPluginInstalled(engineFolder / "plugins"))
            AddFolder(engineFolder / "plugins", "plugins", files);
        if (fs::is_directory(engineFolder / "shaders", ec))
            AddFolder(engineFolder / "shaders", "shaders", files);
        else
            missing.push_back("the engine's compiled shaders (" + ToUtf8(engineFolder / "shaders") + ")");
        const fs::path fonts = fs::is_directory(engineFolder / "assets" / "fonts", ec) ? engineFolder / "assets" / "fonts"
            : sourceFolder / "assets" / "fonts";
        if (fs::is_directory(fonts, ec))
            AddFolder(fonts, fs::path("assets") / "fonts", files);
        else
            missing.push_back("the player's font (assets/fonts)");
        if (fs::is_directory(engineFolder / "licenses", ec))
            AddFolder(engineFolder / "licenses", "licenses", files);
        else
            warnings.push_back("No licenses folder beside the engine (" + ToUtf8(engineFolder / "licenses")
                + "): the game is built without the third-party notices it must ship with. Run CMake's configure again to make it.");
        files.erase(std::remove_if(files.begin(), files.end(), [](const GameFileCopy& file) { return !GameNeedsEngineFile(file.to); }),
            files.end());
        return files;
    }

    int BuildGame(const GameBuildSettings& settings, std::ostream& out)
    {
        const auto start = std::chrono::steady_clock::now();
        std::string error;
        const std::optional<Project> project = Project::Open(settings.projectFolder, error);
        if (!project)
        {
            out << "The game wasn't built: " << error << "\n";
            return 1;
        }
        const fs::path output = settings.outputFolder;
        if (!CheckGameFolder(output, project->Root(), settings.engineFolder, error))
        {
            out << "The game wasn't built: " << error << "\n";
            return 1;
        }
        const std::string programName = GameProgramName(project->GameName());
        const GameLayout layout = GameLayoutFor(output, programName);
        out << "Building " << project->GameName() << " into " << ToUtf8(output) << "\n";
        std::vector<std::string> missing, warnings;
        const std::vector<GameFileCopy> engineFiles = EngineFilesForGame(settings.engineFolder, settings.sourceFolder, programName, missing, warnings);
        if (!missing.empty())
        {
            out << "The game wasn't built: the engine's folder (" << ToUtf8(settings.engineFolder) << ") is missing ";
            for (size_t i = 0; i < missing.size(); ++i)
                out << (i ? "; " : "") << missing[i];
            out << ".\n";
            return 1;
        }
        std::error_code ec;
        fs::create_directories(output, ec);
        if (ec)
        {
            out << "The game wasn't built: couldn't make " << ToUtf8(output) << " (" << ec.message() << ").\n";
            return 1;
        }

        // A denoiser plugin left in the game's folder by an earlier build, when none is installed now: removed, so
        // the game doesn't go on loading it and showing its maker's line (2026-12-08: a game built after the
        // plugin was taken out still had both).
        if (!DenoiserPluginInstalled(settings.engineFolder / "plugins") && fs::is_directory(layout.data / "plugins", ec))
        {
            fs::remove_all(layout.data / "plugins", ec);
            out << "Removed the denoiser plugin an earlier build left in the game's folder (none is installed now).\n";
        }

        // The game's licenses folder made afresh: only the notices of what the engine holds now, not those an
        // earlier build of the game copied in for software since removed.
        if (fs::is_directory(settings.engineFolder / "licenses", ec))
            fs::remove_all(layout.data / "licenses", ec);

        // 1. The code, built for the game in a folder of its own (the editor's build, building on
        // save, isn't disturbed; and the game gets the code as it is now, not as last built).
        fs::path library;
        if (CodeBuild::HasCode(project->Root()))
        {
            out << "Building the code...\n";
            CodeBuild::Settings code = CodeBuild::ForProject(project->Root());
            code.buildFolder = project->CacheFolder() / "Code" / "Game" / "build";
            code.outputFolder = project->CacheFolder() / "Code" / "Game" / "bin";
            CodeBuild build;
            build.Start(code);
            while (build.Running())
            {
                for (const std::string& line : build.TakeOutput())
                    out << "  " << line << "\n";
                out.flush();
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
            build.Wait();
            for (const std::string& line : build.TakeOutput())
                out << "  " << line << "\n";
            const std::optional<CodeBuild::Result> result = build.Take();
            if (!result || !result->ok)
            {
                out << "The game wasn't built: its code didn't build (the errors are above).\n";
                return 1;
            }
            library = result->library;
            out << "Code: built in " << int(result->seconds + 0.5) << " s.\n";
        }

        // 2. The shaders, for both graphics APIs (already compiled ones are skipped).
        if (settings.compileShaders)
        {
            out << "Compiling the shaders (the first time takes a minute or more for each graphics API)...\n";
            out.flush();
            if (settings.compileShaders(out) != 0)
            {
                out << "The game wasn't built: its shaders didn't compile (above).\n";
                return 1;
            }
        }

#ifdef __APPLE__
        // (An app is made afresh: whatever an earlier build left in it would be signed as part of this one.)
        if (fs::exists(layout.shown, ec) && !fs::exists(layout.data / kGamePackName, ec))
        {
            out << "The game wasn't built: " << ToUtf8(layout.shown) << " is there already, and isn't a game built here.\n";
            return 1;
        }
        fs::remove_all(layout.shown, ec);
        if (ec)
        {
            out << "The game wasn't built: couldn't replace " << ToUtf8(layout.shown) << " (" << ec.message() << ").\n";
            return 1;
        }
#endif
        fs::create_directories(layout.data, ec);

        // 3. The game's data.
        out << "Packing the game's data...\n";
        out.flush();
        GamePackOptions packing;
        packing.useOf = settings.textureUse;
        packing.packsOf = settings.texturePacks;
        packing.pluginNotice = InstalledDenoiserPluginNotice(settings.engineFolder / "plugins");   // (copied into the game above)
        if (!WriteGamePack(project->Root(), layout.data / kGamePackName, out, error, packing))
        {
#ifdef __APPLE__
            fs::remove_all(layout.shown, ec);   // (half an app, without a pack, would stop the next build)
#endif
            out << "The game wasn't built: " << error << "\n";
            return 1;
        }

        // 4. The engine's files, the player renamed.
        for (const std::string& warning : warnings)
            out << "Warning: " << warning << "\n";
        uintmax_t engineBytes = 0;
        for (const GameFileCopy& file : engineFiles)
        {
#ifdef __APPLE__
            const fs::path to = layout.shown / MacAppPath(file.to, programName);
#else
            const fs::path to = output / file.to;
#endif
            fs::create_directories(to.parent_path(), ec);
            if (!fs::copy_file(file.from, to, fs::copy_options::overwrite_existing, ec))
            {
                out << "The game wasn't built: couldn't copy " << ToUtf8(file.from) << " to " << ToUtf8(to) << " (" << ec.message()
                    << "; is the game running?).\n";
                return 1;
            }
            engineBytes += fs::file_size(to, ec);
        }
        out << "Engine files: " << engineFiles.size() << " (" << int(Megabytes(engineBytes) + 0.5) << " MB).\n";

        // (No EULA.txt: a game's terms are its maker's. The engine's parts in it are under RayEngine's licence, Apache 2.0,
        // whose text and notice are in licenses/ with the rest: 2026-12-13, decision 0022. An EULA.txt a build from
        // before then left in the folder is removed.)
        fs::remove(layout.data / "EULA.txt", ec);

        // (Credits.txt, with the credits NVIDIA's licence asks for where there's no credits screen, its
        // supplement 7.1(c), was written with the pack: project/LicenseReport.h.)

        // 5. The code beside the pack, where the player looks for it; a game built before with code
        // that has none now loses it.
        const fs::path codeInGame = layout.data / GameCode::LibraryFileName();
        if (!library.empty())
        {
            if (!fs::copy_file(library, codeInGame, fs::copy_options::overwrite_existing, ec))
            {
                out << "The game wasn't built: couldn't copy the code's library (" << ec.message() << ").\n";
                return 1;
            }
        }
        else
            fs::remove(codeInGame, ec);

        // 6. The icon (Build Settings), in place of the engine's.
        const fs::path& program = layout.program;
#ifdef __APPLE__
        bool hasIcon = fs::copy_file(settings.engineFolder / "RayEngine.icns", layout.data / "Game.icns", ec);
#endif
        if (!project->GameIcon().IsNull())
        {
            AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
            assets.Refresh();
            const AssetRecord* icon = assets.Find(project->GameIcon());
#ifndef __APPLE__
            std::vector<IconImage> images;
#endif
            if (!icon)
                out << "Warning: the game's icon (Build Settings) isn't in the project any more: the engine's icon is used.\n";
#ifdef __APPLE__
            else if (const std::vector<uint8_t> bytes = LoadMacIcon(project->AssetsFolder() / FromUtf8(icon->path), error); bytes.empty())
                out << "Warning: " << error << ": the engine's icon is used.\n";
            else
            {
                std::ofstream file(layout.data / "Game.icns", std::ios::binary | std::ios::trunc);
                file.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
                hasIcon = bool(file);
                out << "Icon: " << icon->path << ".\n";
            }
#else
            else if ((images = LoadIconImages(project->AssetsFolder() / FromUtf8(icon->path), error)).empty())
                out << "Warning: " << error << ": the engine's icon is used.\n";
            else if (!SetProgramIcon(program, images, error))
                out << "Warning: " << error << ": the engine's icon is used.\n";
            else
                out << "Icon: " << icon->path << ".\n";
#endif
        }

#ifdef __APPLE__
        // 7. What makes the folder an app, then its signature, last: nothing in it may change afterwards.
        {
            std::ofstream plist(layout.shown / "Contents" / "Info.plist", std::ios::binary | std::ios::trunc);
            plist << MacGameInfoPlist(project->GameName(), programName, hasIcon);
            plist.close();
            if (!plist)
            {
                out << "The game wasn't built: couldn't write its Info.plist.\n";
                return 1;
            }
        }
        if (settings.signApp)
        {
            if (!settings.signApp(layout.shown, error))
            {
                out << "The game wasn't built: " << error << ".\n";
                return 1;
            }
            out << "Signed on this Mac, without an Apple developer account: on another Mac, the first start has to be allowed in "
                   "System Settings > Privacy & Security.\n";
        }
#endif

        uintmax_t total = 0;
        for (auto it = fs::recursive_directory_iterator(output, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
            if (it->is_regular_file(ec))
                total += it->file_size(ec);
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        out << "Built " << project->GameName() << " in " << int(seconds + 0.5) << " s: " << ToUtf8(layout.shown) << " ("
            << int(Megabytes(total) + 0.5) << " MB in all).\n";
        return 0;
    }
}
