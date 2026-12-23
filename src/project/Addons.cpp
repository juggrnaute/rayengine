// RayEngine - add-ons (Addons.h).
// Copyright (c) 2026 RayEngine contributors.

#include "project/Addons.h"
#include "project/AssetDatabase.h"
#include "project/AssetFiles.h"
#include "project/AssetMeta.h"
#include "project/FileWatcher.h"

#include <json/json.h>
#include <algorithm>
#include <map>
#include <cctype>
#include <cstdio>
#include <memory>
#include <system_error>
#include <unordered_set>

namespace fs = std::filesystem;

namespace ray
{
    namespace
    {
        constexpr const char* kStagingName = "AddonInstall";

        std::string Lower(std::string text)
        {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            return text;
        }

        fs::path Staging(const fs::path& projectRoot) { return projectRoot / "Cache" / kStagingName; }

        // A folder name every system takes (the add-on's name is one).
        bool GoodFolderName(const std::string& name, std::string& why)
        {
            if (name.empty() || name.size() > 80)
                why = "its name is empty or too long";
            else if (name.find_first_of("/\\:*?\"<>|") != std::string::npos
                     || std::any_of(name.begin(), name.end(), [](unsigned char c) { return c < 32; }))
                why = "its name has a character a folder can't have (/ \\ : * ? \" < > |)";
            else if (name.front() == '.' || name.front() == ' ' || name.back() == '.' || name.back() == ' ' || IsIgnoredName(name))
                why = "its name can't start with a dot or a space, or end with one, or with ~";
            else
            {
                // (Windows' device names, with any ending.)
                const std::string stem = Lower(name.substr(0, name.find('.')));
                static const char* const kDevices[] = { "con", "prn", "aux", "nul" };
                const bool numbered = stem.size() == 4 && (stem.rfind("com", 0) == 0 || stem.rfind("lpt", 0) == 0) && std::isdigit(static_cast<unsigned char>(stem[3]));
                if (numbered || std::find(std::begin(kDevices), std::end(kDevices), stem) != std::end(kDevices))
                    why = "Windows keeps the name \"" + name + "\" for itself";
                else
                    return true;
            }
            return false;
        }

        bool IsMeta(const std::string& file) { return file.size() > 5 && file.compare(file.size() - 5, 5, kMetaExtension) == 0; }

        // The hash of a file's bytes as text ("" when it can't be read).
        std::string HashOf(const fs::path& file)
        {
            std::string bytes;
            if (!ReadTextFile(file, bytes))
                return {};
            uint64_t hash = 0xcbf29ce484222325ull;
            for (const char c : bytes)
                hash = (hash ^ uint8_t(c)) * 0x100000001b3ull;
            char text[17];
            std::snprintf(text, sizeof text, "%016llx", static_cast<unsigned long long>(hash));
            return text;
        }

        // What was installed (kAddonFilesName): each file's hash as it came.
        std::map<std::string, std::string> ReadInstalled(const fs::path& addon)
        {
            std::map<std::string, std::string> files;
            std::string text;
            Json::Value root;
            Json::CharReaderBuilder builder;
            std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
            if (ReadTextFile(addon / kAddonFilesName, text) && reader->parse(text.data(), text.data() + text.size(), &root, nullptr) && root.isObject())
                for (const std::string& name : root.getMemberNames())
                    if (root[name].isString())
                        files[name] = root[name].asString();
            return files;
        }

        // Every file under a folder, relative to it, '/' separators, sorted.
        std::vector<std::string> FilesUnder(const fs::path& folder)
        {
            std::vector<std::string> files;
            std::error_code ec;
            for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
            {
                std::error_code entry;
                if (it->is_regular_file(entry))
                    files.push_back(ToUtf8(it->path().lexically_relative(folder)));
            }
            std::sort(files.begin(), files.end());
            return files;
        }

        // Its Addon.json's folder: `folder` itself or the one folder in it.
        fs::path AddonRoot(const fs::path& folder)
        {
            std::error_code ec;
            if (fs::is_regular_file(folder / kAddonFileName, ec))
                return folder;
            fs::path only;
            size_t folders = 0;
            for (const auto& entry : fs::directory_iterator(folder, ec))
            {
                const std::string name = ToUtf8(entry.path().filename());
                if (name[0] == '.' || name == "__MACOSX")   // (what a Mac's zip adds)
                    continue;
                std::error_code entryEc;
                if (entry.is_directory(entryEc))
                {
                    only = entry.path();
                    ++folders;
                }
            }
            return folders == 1 && fs::is_regular_file(only / kAddonFileName, ec) ? only : fs::path();
        }
    }

    bool ParseAddonInfo(const std::string& text, AddonInfo& info, std::string& error)
    {
        Json::Value root;
        Json::CharReaderBuilder builder;
        std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
        std::string parse;
        const size_t skip = text.rfind("\xEF\xBB\xBF", 0) == 0 ? 3 : 0;   // (Notepad's mark at the start)
        if (!reader->parse(text.data() + skip, text.data() + text.size(), &root, &parse) || !root.isObject())
        {
            error = std::string(kAddonFileName) + " isn't readable: " + parse;
            return false;
        }
        AddonInfo read;
        auto field = [&](const char* name, std::string& out) {
            if (root[name].isString())
                out = root[name].asString();
        };
        std::string id;
        field("id", id);
        field("name", read.name);
        field("author", read.author);
        field("version", read.version);
        field("license", read.license);
        field("link", read.link);
        field("description", read.description);
        field("engine", read.engine);
        if (root["credit"].isBool())
            read.credit = root["credit"].asBool();
        const std::optional<Guid> guid = Guid::Parse(id);
        if (!guid || guid->IsNull())
        {
            error = std::string(kAddonFileName) + " has no \"id\" (32 letters and digits, 0-9 and a-f, the same in every version of the add-on)";
            return false;
        }
        read.id = *guid;
        std::string why;
        if (!GoodFolderName(read.name, why))
        {
            error = std::string(kAddonFileName) + ": " + why;
            return false;
        }
        info = read;
        return true;
    }

    std::string FormatAddonInfo(const AddonInfo& info)
    {
        Json::Value root(Json::objectValue);
        root["id"] = info.id.ToString();
        root["name"] = info.name;
        root["author"] = info.author;
        root["version"] = info.version;
        root["license"] = info.license;
        if (!info.link.empty())
            root["link"] = info.link;
        if (!info.description.empty())
            root["description"] = info.description;
        if (!info.engine.empty())
            root["engine"] = info.engine;
        if (!info.credit)
            root["credit"] = false;
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "  ";
        builder["emitUTF8"] = true;
        return Json::writeString(builder, root) + "\n";
    }

    std::vector<Addon> ListAddons(const fs::path& assetsFolder, const AssetDatabase& assets)
    {
        std::vector<Addon> addons;
        const std::string suffix = std::string("/") + kAddonFileName;
        for (const auto& [path, guid] : assets.Paths())
        {
            if (path.size() <= suffix.size() || path.compare(path.size() - suffix.size(), suffix.size(), suffix) != 0)
                continue;
            Addon addon;
            std::string text, error;
            addon.folder = path.substr(0, path.size() - suffix.size());
            if (ReadTextFile(assetsFolder / FromUtf8(path), text) && ParseAddonInfo(text, addon.info, error))
                addons.push_back(std::move(addon));
        }
        if (!addons.empty())
            for (const auto& [path, guid] : assets.Paths())
                if (IsCodeSource(path))
                    if (const Addon* addon = AddonOf(addons, path))
                        const_cast<Addon*>(addon)->code = true;
        return addons;
    }

    const Addon* AddonOf(const std::vector<Addon>& addons, const std::string& path)
    {
        for (const Addon& addon : addons)
            if (path.compare(0, addon.folder.size() + 1, addon.folder + "/") == 0)
                return &addon;
        return nullptr;
    }

    bool OlderEngine(const std::string& engine, const std::string& needed)
    {
        int a[3] = {}, b[3] = {};
        if (std::sscanf(engine.c_str(), "%d.%d.%d", &a[0], &a[1], &a[2]) < 2 || std::sscanf(needed.c_str(), "%d.%d.%d", &b[0], &b[1], &b[2]) < 2)
            return false;
        // (A build made without git doesn't know its number: not called old for it.)
        if (a[2] == 0)
            b[2] = 0;
        return std::lexicographical_compare(a, a + 3, b, b + 3);
    }

    bool CouldBeAddon(const fs::path& dropped)
    {
        std::error_code ec;
        if (fs::is_directory(dropped, ec))
            return !AddonRoot(dropped).empty();
        return Lower(ToUtf8(dropped.extension())) == ".zip";
    }

    AddonPackage ReadAddonPackage(const ProjectNow& project, const fs::path& source, const AddonUnpack& unpack, bool& isAddon)
    {
        const fs::path& projectRoot = project.root;
        AddonPackage package;
        isAddon = true;
        std::error_code ec;
        const fs::path staging = Staging(projectRoot);
        fs::remove_all(staging, ec);
        ec.clear();
        const fs::path unpacked = staging / "package";
        fs::create_directories(unpacked, ec);
        if (ec)
        {
            package.error = "couldn't make a folder in the project's Cache (" + ec.message() + ")";
            return package;
        }
        const std::string sourceName = ToUtf8(source.filename());
        if (fs::is_directory(source, ec))
        {
            // Copied without following links: one in the package is found and refused below.
            fs::copy(source, unpacked, fs::copy_options::recursive | fs::copy_options::copy_symlinks, ec);
            if (ec)
            {
                package.error = "couldn't read " + sourceName + " (" + ec.message() + ")";
                return package;
            }
        }
        else
        {
            std::string why;
            if (!unpack || !unpack(source, unpacked, why))
            {
                package.error = "couldn't unpack " + sourceName + (why.empty() ? std::string() : " (" + why + ")");
                return package;
            }
        }
        // Nothing but plain files and folders: a link could lead out of the project.
        for (fs::recursive_directory_iterator it(unpacked, ec), end; !ec && it != end; it.increment(ec))
        {
            std::error_code entry;
            const fs::file_status status = it->symlink_status(entry);
            if (entry || (!fs::is_regular_file(status) && !fs::is_directory(status)))
            {
                package.error = ToUtf8(it->path().filename()) + " in it is a link, not a file: not installed";
                return package;
            }
        }
        package.staged = AddonRoot(unpacked);
        if (package.staged.empty())
        {
            isAddon = false;
            package.error = sourceName + " isn't an add-on: it has no " + kAddonFileName;
            return package;
        }
        // A project's or a Mac's leftovers.
        for (const char* leftover : { ".git", ".DS_Store", kAddonFilesName })
            fs::remove_all(package.staged / leftover, ec);
        ec.clear();

        std::string text;
        if (!ReadTextFile(package.staged / kAddonFileName, text) || !ParseAddonInfo(text, package.info, package.error))
        {
            if (package.error.empty())
                package.error = std::string("couldn't read its ") + kAddonFileName;
            return package;
        }
        if (OlderEngine(project.engineVersion, package.info.engine))
            package.notes.push_back("It was made for RayEngine " + package.info.engine + " or newer; this is " + project.engineVersion + ". It may not work.");

        // The same add-on already here (by its id, wherever it was moved): an update.
        const fs::path assets = projectRoot / "Assets";
        for (const Addon& addon : project.addons)
            if (addon.info.id == package.info.id)
            {
                package.replaces = addon.folder;
                package.replacesVersion = addon.info.version;
            }
        if (package.replaces.empty() && fs::exists(assets / FromUtf8(package.info.name), ec))
        {
            package.error = "Assets already has something called " + package.info.name + ", which isn't this add-on: rename or move it first";
            return package;
        }

        // Its files' identities: each one's own, none taken by anything else in the project.
        const std::string own = package.replaces.empty() ? std::string() : package.replaces + "/";
        const std::vector<std::string> files = FilesUnder(package.staged);
        std::unordered_set<Guid> seen;
        std::vector<std::string> taken;
        size_t withoutMeta = 0;
        for (const std::string& file : files)
        {
            package.bytes += uint64_t(fs::file_size(package.staged / FromUtf8(file), ec));
            if (IsMeta(file) || IsIgnoredName(ToUtf8(FromUtf8(file).filename())))
                continue;
            const bool code = AssetTypeFromPath(file) == AssetType::Code;
            if (code)
                ++package.codeFiles;
            else if (file != kAddonFileName)
                ++package.files;
            Guid guid;
            std::string why;
            const MetaReadResult read = ReadMetaGuid(MetaPathFor(package.staged / FromUtf8(file)), guid, why);
            if (read == MetaReadResult::Missing)
            {
                // (Nothing points at a code file, a read-me or Addon.json: they do without.)
                withoutMeta += !code && AssetTypeFromPath(file) != AssetType::Other ? 1 : 0;
                continue;
            }
            if (read == MetaReadResult::Invalid)
            {
                package.error = file + kMetaExtension + " is " + why;
                return package;
            }
            if (!seen.insert(guid).second)
            {
                package.error = "two of its files have the same GUID (" + file + " is one): ask its author for a fixed one";
                return package;
            }
            const std::string owner = project.ownerOf ? project.ownerOf(guid) : std::string();
            if (!owner.empty() && (own.empty() || owner.rfind(own, 0) != 0))
                taken.push_back(file + " is already in the project as " + owner);
        }
        if (!taken.empty())
        {
            package.error = taken.front();
            if (taken.size() > 1)
                package.error += ", and " + std::to_string(taken.size() - 1) + " more files are too";
            package.error += own.empty() ? ". Take " + std::string(taken.size() == 1 ? "it" : "them") + " out of the project first"
                                         : ". Move " + std::string(taken.size() == 1 ? "it" : "them") + " back into " + package.replaces + " first";
            return package;
        }
        if (withoutMeta)
            package.notes.push_back(std::to_string(withoutMeta) + (withoutMeta == 1 ? " file has" : " files have")
                + " no .meta file: what its own prefabs and materials say about " + (withoutMeta == 1 ? "it" : "them") + " may not hold.");
        if (package.files == 0 && package.codeFiles == 0)
        {
            package.error = "there's nothing in it";
            return package;
        }
        if (package.replaces.empty())
            return package;

        // An update, file by file: as it came, as it is now, as the update has it. Changed here only: kept.
        // Changed in both: the update's, and said. (With no record of what came, a file that differs from the
        // update's counts as changed in both.)
        const fs::path installed = assets / FromUtf8(package.replaces);
        const std::map<std::string, std::string> came = ReadInstalled(installed);
        for (const std::string& file : files)
        {
            const std::string now = HashOf(installed / FromUtf8(file)), next = HashOf(package.staged / FromUtf8(file));
            if (now == next)
                continue;
            if (AssetTypeFromPath(file) == AssetType::Code && !IsMeta(file))
                package.newCode.push_back(file);
            const auto was = came.find(file);
            if (now.empty() || file == kAddonFileName || (was != came.end() && was->second == now))
                continue;   // (new, deleted here, or as it came)
            (was != came.end() && was->second == next ? package.kept : package.overwritten).push_back(file);
        }
        // (A file that stays as it is here isn't new code.)
        std::erase_if(package.newCode, [&](const std::string& file) {
            return std::find(package.kept.begin(), package.kept.end(), file) != package.kept.end();
        });
        return package;
    }

    bool InstallAddon(const fs::path& projectRoot, const AddonPackage& package, std::string& folder, std::string& error)
    {
        std::error_code ec;
        if (!package.error.empty() || package.staged.empty() || !fs::is_directory(package.staged, ec))
        {
            error = package.error.empty() ? "its unpacked files are gone: drop it on the editor again" : package.error;
            return false;
        }
        const fs::path assets = projectRoot / "Assets";
        const bool update = !package.replaces.empty();
        folder = update ? package.replaces : package.info.name;
        const fs::path target = assets / FromUtf8(folder);
        // What came, for the next update to compare with: the package's own, before anything kept goes in.
        Json::Value came(Json::objectValue);
        const std::vector<std::string> files = FilesUnder(package.staged);
        for (const std::string& file : files)
            came[file] = HashOf(package.staged / FromUtf8(file));
        Json::StreamWriterBuilder builder;
        builder["indentation"] = " ";
        builder["emitUTF8"] = true;
        // An update keeps what was changed here only, and what was added to the folder.
        if (update)
        {
            const std::map<std::string, std::string> before = ReadInstalled(target);
            const std::unordered_set<std::string> has(files.begin(), files.end());
            std::vector<std::string> keep = package.kept;
            for (const std::string& file : FilesUnder(target))
                if (!has.count(file) && !before.count(file) && file != kAddonFilesName)
                {
                    // (The .meta the engine made for a file the add-on dropped goes with it.)
                    const std::string asset = IsMeta(file) ? file.substr(0, file.size() - 5) : std::string();
                    if (asset.empty() || has.count(asset) || !before.count(asset))
                        keep.push_back(file);
                }
            for (const std::string& file : keep)
            {
                const fs::path to = package.staged / FromUtf8(file);
                fs::create_directories(to.parent_path(), ec);
                ec.clear();
                fs::copy_file(target / FromUtf8(file), to, fs::copy_options::overwrite_existing, ec);
                if (ec)
                {
                    error = "couldn't keep " + file + " (" + ec.message() + ")";
                    return false;
                }
            }
        }
        if (!WriteTextFile(package.staged / kAddonFilesName, Json::writeString(builder, came) + "\n"))
        {
            error = "couldn't write in the project's Cache";
            return false;
        }
        // The old one steps aside first and comes back if the new one can't take its place.
        const fs::path aside = Staging(projectRoot) / "old" / target.filename();
        if (update)
        {
            fs::create_directories(aside.parent_path(), ec);
            ec.clear();
            fs::rename(target, aside, ec);
            if (ec)
            {
                error = "couldn't move the installed one out of the way (" + ec.message() + "): is a file of it open in another program?";
                return false;
            }
        }
        if (fs::exists(target, ec))
            ec = std::make_error_code(std::errc::file_exists);
        else
            fs::rename(package.staged, target, ec);
        if (ec)
        {
            error = "couldn't put it into Assets/" + folder + " (" + ec.message() + ")";
            if (update)
            {
                std::error_code back;
                fs::rename(aside, target, back);
                if (back)
                    error += "; the installed one is in " + ToUtf8(aside);
            }
            return false;
        }
        std::string recycle;
        if (update && !RecycleFiles({ aside }, recycle))
        {
            error = "installed; the old version couldn't be recycled (" + recycle + ") and is in " + ToUtf8(aside);
            return true;
        }
        DiscardAddonPackage(projectRoot);
        return true;
    }

    void DiscardAddonPackage(const fs::path& projectRoot)
    {
        std::error_code ec;
        fs::remove_all(Staging(projectRoot), ec);
    }
}
