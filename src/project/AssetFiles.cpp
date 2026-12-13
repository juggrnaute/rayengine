// RayEngine - asset file operations.
// Copyright (c) 2026 RayEngine contributors.

#include "project/AssetFiles.h"

#include "project/AssetMeta.h"
#include "project/FileWatcher.h"
#include "project/Guid.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <system_error>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#else
#include <spawn.h>
#include <sys/wait.h>
extern char** environ;
#endif

namespace fs = std::filesystem;

namespace ray
{
    // A scene's terrain data folder ("Island.scene.terrain", decision 0007): the engine's own,
    // deleted, renamed, moved and copied with its scene.
    static fs::path CompanionOf(const fs::path& file)
    {
        fs::path folder = file;
        folder += ".terrain";
        return folder;
    }

    bool DeleteAssetFiles(const fs::path& assetsFolder, const std::string& path, std::string& error)
    {
        if (path.empty() || path.find("..") != std::string::npos)
        {
            error = "not an asset path: '" + path + "'";
            return false;
        }
        const fs::path target = assetsFolder / FromUtf8(path);
        std::error_code ec;
        if (!fs::exists(target, ec))
        {
            error = "Assets/" + path + " doesn't exist";
            return false;
        }
        std::vector<fs::path> victims = { target };
        if (const fs::path meta = MetaPathFor(target); fs::exists(meta, ec))
            victims.push_back(meta);
        if (const fs::path companion = CompanionOf(target); fs::is_directory(companion, ec))
            victims.push_back(companion);

#ifdef _WIN32
        // To the Recycle Bin: SHFileOperation takes a list of paths, each ended by a null, the
        // whole list ended by another.
        std::wstring list;
        for (const fs::path& victim : victims)
        {
            list += fs::path(victim).make_preferred().wstring();
            list.push_back(L'\0');
        }
        list.push_back(L'\0');
        SHFILEOPSTRUCTW operation = {};
        operation.wFunc = FO_DELETE;
        operation.pFrom = list.c_str();
        operation.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
        if (SHFileOperationW(&operation) != 0 || operation.fAnyOperationsAborted)
        {
            error = "Windows couldn't move Assets/" + path + " to the Recycle Bin (is a file open in another program?)";
            return false;
        }
        return true;
#else
        for (const fs::path& victim : victims)
        {
            fs::remove_all(victim, ec);
            if (ec)
            {
                error = "couldn't delete " + ToUtf8(victim) + ": " + ec.message();
                return false;
            }
        }
        return true;
#endif
    }

    bool RecycleFiles(const std::vector<fs::path>& files, std::string& error)
    {
        std::error_code ec;
        std::vector<fs::path> victims;
        for (const fs::path& file : files)
            if (fs::exists(file, ec))
                victims.push_back(file);
        if (victims.empty())
            return true;
#ifdef _WIN32
        std::wstring list;
        for (const fs::path& victim : victims)
        {
            list += fs::path(victim).make_preferred().wstring();
            list.push_back(L'\0');
        }
        list.push_back(L'\0');
        // The shell's file operations want COM on the calling thread (the Import Assistant calls this
        // from a worker).
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        SHFILEOPSTRUCTW operation = {};
        operation.wFunc = FO_DELETE;
        operation.pFrom = list.c_str();
        operation.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
        const bool ok = SHFileOperationW(&operation) == 0 && !operation.fAnyOperationsAborted;
        if (SUCCEEDED(com))
            CoUninitialize();
        if (!ok)
            error = "Windows couldn't move some files to the Recycle Bin (is one open in another program?)";
        return ok;
#else
        for (const fs::path& victim : victims)
        {
            fs::remove_all(victim, ec);
            if (ec)
            {
                error = "couldn't delete " + ToUtf8(victim) + ": " + ec.message();
                return false;
            }
        }
        return true;
#endif
    }

    static bool ValidName(const std::string& name, std::string& error)
    {
        if (name.empty() || name.find_first_not_of(' ') == std::string::npos)
        {
            error = "the name is empty";
            return false;
        }
        if (name.find_first_of("/\\:*?\"<>|") != std::string::npos)
        {
            error = "a name can't contain / \\ : * ? \" < > |";
            return false;
        }
        if (name.front() == '.' || name.back() == '.' || name.back() == ' ')
        {
            error = "a name can't start with a dot or end with a dot or a space";
            return false;
        }
        return true;
    }

    static bool IsAssetPath(const std::string& path, std::string& error)
    {
        if (path.empty() || path.find("..") != std::string::npos)
        {
            error = "not an asset path: '" + path + "'";
            return false;
        }
        return true;
    }

    bool RenameAsset(const fs::path& assetsFolder, const std::string& path, const std::string& newName, std::string& newPath,
        std::string& error)
    {
        if (!IsAssetPath(path, error) || !ValidName(newName, error))
            return false;
        const fs::path source = assetsFolder / FromUtf8(path);
        std::error_code ec;
        if (!fs::exists(source, ec))
        {
            error = "Assets/" + path + " doesn't exist";
            return false;
        }
        const bool folder = fs::is_directory(source, ec);
        const fs::path target = source.parent_path() / FromUtf8(folder ? newName : newName + AssetExtension(source));
        // A different file of that name is in the way; the same file (a change of case on
        // Windows) is fine.
        if (fs::exists(target, ec) && !fs::equivalent(source, target, ec))
        {
            error = ToUtf8(target.filename()) + " already exists there";
            return false;
        }
        fs::rename(source, target, ec);
        if (ec)
        {
            error = "couldn't rename Assets/" + path + ": " + ec.message();
            return false;
        }
        // The sidecar follows, so the GUID does; so does a scene's terrain data.
        if (const fs::path meta = MetaPathFor(source); fs::exists(meta, ec))
            fs::rename(meta, MetaPathFor(target), ec);
        if (const fs::path companion = CompanionOf(source); fs::is_directory(companion, ec))
            fs::rename(companion, CompanionOf(target), ec);
        newPath = ToUtf8(fs::relative(target, assetsFolder, ec));
        return true;
    }

    static std::string CopyName(const fs::path& source, int number)
    {
        const bool hasExtension = !fs::is_directory(source);
        const std::string stem = hasExtension ? AssetStem(source) : ToUtf8(source.filename());
        // "Rock 1" counts on from 1: the base is "Rock".
        std::string base = stem;
        if (const size_t space = stem.find_last_of(' '); space != std::string::npos && space + 1 < stem.size()
            && stem.find_first_not_of("0123456789", space + 1) == std::string::npos)
            base = stem.substr(0, space);
        return base + " " + std::to_string(number) + (hasExtension ? AssetExtension(source) : std::string());
    }

    static int StartNumber(const fs::path& source)
    {
        const std::string stem = fs::is_directory(source) ? ToUtf8(source.filename()) : AssetStem(source);
        const size_t space = stem.find_last_of(' ');
        if (space == std::string::npos || space + 1 >= stem.size() || stem.find_first_not_of("0123456789", space + 1) != std::string::npos)
            return 1;
        return std::atoi(stem.c_str() + space + 1) + 1;
    }

    // After copying `source` to `target`: the copy's own sidecar (copied from the original's, if
    // it has one) and, for a folder, every sidecar inside get GUIDs of their own, keeping their
    // other settings.
    static bool RenewCopiedSidecars(const fs::path& source, const fs::path& target, std::string& error)
    {
        std::error_code ec;
        std::vector<fs::path> metas;
        if (const fs::path meta = MetaPathFor(source); fs::exists(meta, ec))
        {
            fs::copy_file(meta, MetaPathFor(target), ec);
            metas.push_back(MetaPathFor(target));
        }
        if (fs::is_directory(target, ec))
            for (const fs::directory_entry& entry : fs::recursive_directory_iterator(target, ec))
                if (entry.is_regular_file() && entry.path().extension() == kMetaExtension)
                    metas.push_back(entry.path());
        for (const fs::path& meta : metas)
        {
            std::string metaError;
            // Another engine's sidecar (a store pack's): set aside, never rewritten. It holds what the
            // pack's own material files point at, read by the Import Assistant (the author's pack, 2026-11-19:
            // rewritten, every material lost its textures).
            if (IsOtherEngineSidecar(meta))
            {
                if (!SetAsideOtherEngineSidecar(meta, metaError))
                {
                    error = "copied, but couldn't set aside " + ToUtf8(meta.filename()) + ": " + metaError;
                    return false;
                }
                continue;
            }
            if (!WriteMetaGuid(meta, Guid::Generate(), metaError))
            {
                error = "copied, but couldn't give " + ToUtf8(meta.filename()) + " a new GUID: " + metaError;
                return false;
            }
        }
        return true;
    }

    bool DuplicateAsset(const fs::path& assetsFolder, const std::string& path, std::string& newPath, std::string& error)
    {
        if (!IsAssetPath(path, error))
            return false;
        const fs::path source = assetsFolder / FromUtf8(path);
        std::error_code ec;
        if (!fs::exists(source, ec))
        {
            error = "Assets/" + path + " doesn't exist";
            return false;
        }
        fs::path target;
        for (int number = StartNumber(source);; ++number)
        {
            target = source.parent_path() / FromUtf8(CopyName(source, number));
            if (!fs::exists(target, ec) && !fs::exists(MetaPathFor(target), ec))
                break;
        }

        const bool folder = fs::is_directory(source, ec);
        fs::copy(source, target, folder ? fs::copy_options::recursive : fs::copy_options::none, ec);
        if (ec)
        {
            error = "couldn't copy Assets/" + path + ": " + ec.message();
            return false;
        }
        if (!RenewCopiedSidecars(source, target, error))
            return false;
        if (const fs::path companion = CompanionOf(source); fs::is_directory(companion, ec))
            fs::copy(companion, CompanionOf(target), fs::copy_options::recursive, ec);
        newPath = ToUtf8(fs::relative(target, assetsFolder, ec));
        return true;
    }

    bool MoveAsset(const fs::path& assetsFolder, const std::string& path, const std::string& folder, std::string& newPath,
        std::string& error)
    {
        if (!IsAssetPath(path, error))
            return false;
        const fs::path source = assetsFolder / FromUtf8(path);
        const fs::path destination = folder.empty() ? assetsFolder : assetsFolder / FromUtf8(folder);
        std::error_code ec;
        if (!fs::exists(source, ec))
        {
            error = "Assets/" + path + " doesn't exist";
            return false;
        }
        if (!fs::is_directory(destination, ec))
        {
            error = "Assets/" + folder + " isn't a folder";
            return false;
        }
        if (fs::equivalent(source.parent_path(), destination, ec))
        {
            newPath = path;   // already there
            return true;
        }
        // A folder can't go inside itself.
        if (folder == path || folder.compare(0, path.size() + 1, path + "/") == 0)
        {
            error = "a folder can't be moved into itself";
            return false;
        }
        const fs::path target = destination / source.filename();
        if (fs::exists(target, ec) || fs::exists(MetaPathFor(target), ec))
        {
            error = ToUtf8(source.filename()) + " already exists in " + (folder.empty() ? std::string("Assets") : "Assets/" + folder);
            return false;
        }
        fs::rename(source, target, ec);
        if (ec)
        {
            error = "couldn't move Assets/" + path + ": " + ec.message();
            return false;
        }
        if (const fs::path meta = MetaPathFor(source); fs::exists(meta, ec))
            fs::rename(meta, MetaPathFor(target), ec);
        if (const fs::path companion = CompanionOf(source); fs::is_directory(companion, ec))
            fs::rename(companion, CompanionOf(target), ec);
        newPath = ToUtf8(fs::relative(target, assetsFolder, ec));
        return true;
    }

    // Copies `source` (file or folder) into `destination`, under its own name if free, else
    // numbered as Duplicate numbers copies; sidecars that come along get new GUIDs.
    static bool CopyTo(const fs::path& source, const fs::path& destination, const fs::path& assetsFolder, std::string& newPath,
        std::string& error)
    {
        std::error_code ec;
        fs::path target = destination / source.filename();
        for (int number = StartNumber(source); fs::exists(target, ec) || fs::exists(MetaPathFor(target), ec); ++number)
            target = destination / FromUtf8(CopyName(source, number));
        fs::copy(source, target, fs::is_directory(source, ec) ? fs::copy_options::recursive : fs::copy_options::none, ec);
        if (ec)
        {
            error = "couldn't copy " + ToUtf8(source) + ": " + ec.message();
            return false;
        }
        if (!RenewCopiedSidecars(source, target, error))
            return false;
        if (const fs::path companion = CompanionOf(source); fs::is_directory(companion, ec))
            fs::copy(companion, CompanionOf(target), fs::copy_options::recursive, ec);
        newPath = ToUtf8(fs::relative(target, assetsFolder, ec));
        return true;
    }

    bool CopyAsset(const fs::path& assetsFolder, const std::string& path, const std::string& folder, std::string& newPath,
        std::string& error)
    {
        if (!IsAssetPath(path, error))
            return false;
        const fs::path source = assetsFolder / FromUtf8(path);
        const fs::path destination = folder.empty() ? assetsFolder : assetsFolder / FromUtf8(folder);
        std::error_code ec;
        if (!fs::exists(source, ec))
        {
            error = "Assets/" + path + " doesn't exist";
            return false;
        }
        if (!fs::is_directory(destination, ec))
        {
            error = "Assets/" + folder + " isn't a folder";
            return false;
        }
        if (fs::equivalent(source.parent_path(), destination, ec))
            return DuplicateAsset(assetsFolder, path, newPath, error);   // the same folder: "Rock 1"
        if (folder == path || folder.compare(0, path.size() + 1, path + "/") == 0)
        {
            error = "a folder can't be pasted into itself";
            return false;
        }
        return CopyTo(source, destination, assetsFolder, newPath, error);
    }

    bool CopyIntoAssets(const fs::path& assetsFolder, const fs::path& source, const std::string& folder, std::string& newPath,
        std::string& error)
    {
        std::error_code ec;
        const fs::path destination = folder.empty() ? assetsFolder : assetsFolder / FromUtf8(folder);
        if (!fs::exists(source, ec))
        {
            error = ToUtf8(source) + " doesn't exist";
            return false;
        }
        if (!fs::is_directory(destination, ec))
        {
            error = "Assets/" + folder + " isn't a folder";
            return false;
        }
        const fs::path assets = fs::weakly_canonical(assetsFolder, ec);
        const fs::path from = fs::weakly_canonical(source, ec);
        const std::string relative = ToUtf8(from.lexically_relative(assets));
        if (!relative.empty() && relative != "." && relative.rfind("..", 0) != 0)
        {
            error = "it is already in the project (drag it within the Explorer to move it)";
            return false;
        }
        if (source.extension() == kMetaExtension)
        {
            error = "a .meta file belongs to its asset; it comes along when the asset is copied";
            return false;
        }
        if (!CopyTo(source, destination, assetsFolder, newPath, error))
            return false;
        return true;
    }

    std::vector<std::string> ListAssetFolders(const fs::path& assetsFolder)
    {
        std::vector<std::string> folders;
        std::error_code ec;
        for (auto it = fs::recursive_directory_iterator(assetsFolder, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
        {
            std::error_code entryEc;
            if (!it->is_directory(entryEc))
                continue;
            if (IsIgnoredName(ToUtf8(it->path().filename())))
            {
                it.disable_recursion_pending();   // nothing inside an ignored folder counts either
                continue;
            }
            folders.push_back(ToUtf8(fs::relative(it->path(), assetsFolder, entryEc)));
        }
        std::sort(folders.begin(), folders.end());
        return folders;
    }

    bool CreateAssetFolder(const fs::path& assetsFolder, const std::string& parent, std::string& newPath, std::string& error)
    {
        std::error_code ec;
        const fs::path where = parent.empty() ? assetsFolder : assetsFolder / FromUtf8(parent);
        if (!fs::is_directory(where, ec))
        {
            error = "Assets/" + parent + " isn't a folder";
            return false;
        }
        fs::path target = where / "New Folder";
        for (int number = 1; fs::exists(target, ec); ++number)
            target = where / ("New Folder " + std::to_string(number));
        if (!fs::create_directory(target, ec))
        {
            error = "couldn't make a folder in Assets/" + parent + (ec ? ": " + ec.message() : std::string());
            return false;
        }
        newPath = ToUtf8(fs::relative(target, assetsFolder, ec));
        return true;
    }

    std::string AssetExtension(const fs::path& file)
    {
        const std::string name = ToUtf8(file.filename());
        std::string lower = name;
        for (char& c : lower)
            c = char(std::tolower(static_cast<unsigned char>(c)));
        const std::string shader = ".surface.hlsl";
        if (lower.size() > shader.size() && lower.compare(lower.size() - shader.size(), shader.size(), shader) == 0)
            return name.substr(name.size() - shader.size());
        return ToUtf8(file.extension());
    }

    std::string AssetStem(const fs::path& file)
    {
        const std::string name = ToUtf8(file.filename());
        return name.substr(0, name.size() - AssetExtension(file).size());
    }

    bool OpenInTextEditor(const fs::path& file, std::string& error)
    {
        if (OpenWithDefaultProgram(file, error))
            return true;
#ifdef _WIN32
        // No program set for the extension (.hlsl usually has none): Notepad.
        const std::wstring argument = L"\"" + fs::path(file).make_preferred().wstring() + L"\"";
        const HINSTANCE result = ShellExecuteW(nullptr, L"open", L"notepad.exe", argument.c_str(), nullptr, SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(result) > 32)
        {
            error.clear();
            return true;
        }
#endif
        return false;
    }

    bool OpenWebPage(const std::string& url, std::string& error)
    {
        if (url.rfind("https://", 0) != 0 || url.find_first_of(" \"<>|^&") != std::string::npos)
        {
            error = "not a web address this opens: " + url;
            return false;
        }
#ifdef _WIN32
        const HINSTANCE result = ShellExecuteW(nullptr, L"open", std::wstring(url.begin(), url.end()).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(result) <= 32)
        {
            error = "Windows couldn't open " + url;
            return false;
        }
        return true;
#else
        char program[] = "xdg-open";
        std::vector<char> argument(url.begin(), url.end());
        argument.push_back(0);
        char* argv[] = { program, argument.data(), nullptr };
        pid_t pid = 0;
        if (posix_spawnp(&pid, "xdg-open", nullptr, nullptr, argv, environ) != 0)
        {
            error = "couldn't start xdg-open";
            return false;
        }
        return true;
#endif
    }

    bool OpenWithDefaultProgram(const fs::path& file, std::string& error)
    {
#ifdef _WIN32
        const HINSTANCE result = ShellExecuteW(nullptr, L"open", fs::path(file).make_preferred().wstring().c_str(), nullptr, nullptr,
            SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(result) <= 32)
        {
            error = "Windows has no program set to open " + ToUtf8(file.extension()) + " files";
            return false;
        }
        return true;
#else
        const std::string text = ToUtf8(file);
        char program[] = "xdg-open";
        std::vector<char> argument(text.begin(), text.end());
        argument.push_back(0);
        char* argv[] = { program, argument.data(), nullptr };
        pid_t pid = 0;
        if (posix_spawnp(&pid, "xdg-open", nullptr, nullptr, argv, environ) != 0)
        {
            error = "couldn't start xdg-open";
            return false;
        }
        return true;
#endif
    }

    bool RevealInFileBrowser(const fs::path& file, std::string& error)
    {
#ifdef _WIN32
        const std::wstring arguments = L"/select,\"" + fs::path(file).make_preferred().wstring() + L"\"";
        const HINSTANCE result = ShellExecuteW(nullptr, L"open", L"explorer.exe", arguments.c_str(), nullptr, SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(result) <= 32)
        {
            error = "couldn't start Windows Explorer";
            return false;
        }
        return true;
#else
        // Without a portable "select this file", open its folder.
        const std::string folder = ToUtf8(file.parent_path());
        char program[] = "xdg-open";
        std::vector<char> argument(folder.begin(), folder.end());
        argument.push_back(0);
        char* argv[] = { program, argument.data(), nullptr };
        pid_t pid = 0;
        if (posix_spawnp(&pid, "xdg-open", nullptr, nullptr, argv, environ) != 0)
        {
            error = "couldn't start xdg-open";
            return false;
        }
        return true;
#endif
    }
}
