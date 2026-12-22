// RayEngine - the desktop's Trash on Linux.
// Copyright (c) 2026 RayEngine contributors.

#include "project/Trash.h"

#if !defined(_WIN32) && !defined(__APPLE__)   // (a Mac's: TrashMac.mm)
#include "project/AssetMeta.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <optional>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace ray
{
    namespace
    {
        // A Trash folder: files/ holds what was deleted, info/ a note for each saying where it was.
        struct TrashFolder
        {
            fs::path folder;
            fs::path top;   // the drive's top folder its notes are relative to; empty: full paths (the home one)
        };

        struct Moved
        {
            fs::path from, to, info;
        };

        std::optional<dev_t> DriveOf(const fs::path& path)
        {
            struct stat found = {};
            if (lstat(path.c_str(), &found) != 0)
                return std::nullopt;
            return found.st_dev;
        }

        // Makes the folder and its two parts (only the user may look inside, as the specification asks).
        bool Prepare(const fs::path& folder)
        {
            std::error_code ec;
            fs::create_directories(folder.parent_path(), ec);
            for (const fs::path& part : { folder, folder / "files", folder / "info" })
            {
                if (mkdir(part.c_str(), 0700) != 0 && errno != EEXIST)
                    return false;
                struct stat found = {};
                if (lstat(part.c_str(), &found) != 0 || !S_ISDIR(found.st_mode) || found.st_uid != getuid())
                    return false;
            }
            return true;
        }

        std::optional<TrashFolder> HomeTrash()
        {
            fs::path data;
            if (const char* set = std::getenv("XDG_DATA_HOME"); set && set[0] == '/')
                data = set;
            else if (const char* home = std::getenv("HOME"); home && home[0] == '/')
                data = fs::path(home) / ".local" / "share";
            if (data.empty() || !Prepare(data / "Trash"))
                return std::nullopt;
            return TrashFolder{ data / "Trash", {} };
        }

        // Another drive has a Trash of its own, at its top: moving a file there is only a rename.
        std::optional<TrashFolder> DriveTrash(const fs::path& file, dev_t drive)
        {
            fs::path top = file.parent_path();
            while (top.has_relative_path() && DriveOf(top.parent_path()) == drive)
                top = top.parent_path();
            const std::string user = std::to_string(getuid());
            // One an administrator made for everyone (the specification: only if it's "sticky" and not a link).
            struct stat shared = {};
            if (lstat((top / ".Trash").c_str(), &shared) == 0 && S_ISDIR(shared.st_mode) && (shared.st_mode & S_ISVTX)
                && Prepare(top / ".Trash" / user))
                return TrashFolder{ top / ".Trash" / user, top };
            if (Prepare(top / (".Trash-" + user)))
                return TrashFolder{ top / (".Trash-" + user), top };
            return std::nullopt;
        }

        // A path as the note holds it: everything but plain characters as %XX.
        std::string Escaped(const std::string& path)
        {
            std::string out;
            for (const unsigned char c : path)
            {
                if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || std::strchr("/-_.~", c))
                    out += char(c);
                else
                {
                    char code[4] = {};
                    std::snprintf(code, sizeof code, "%%%02X", c);
                    out += code;
                }
            }
            return out;
        }

        bool MoveInto(const TrashFolder& trash, const fs::path& file, Moved& moved, int& problem)
        {
            const std::string where = trash.top.empty() ? file.string() : file.lexically_relative(trash.top).string();
            char date[32] = {};
            const std::time_t now = std::time(nullptr);
            std::tm local = {};
            localtime_r(&now, &local);
            std::strftime(date, sizeof date, "%Y-%m-%dT%H:%M:%S", &local);
            const std::string note = "[Trash Info]\nPath=" + Escaped(where) + "\nDeletionDate=" + date + "\n";

            // Making the note first claims the name (the specification: two programs may be deleting at once).
            for (int number = 1; number < 100000; ++number)
            {
                std::string name = file.filename().string();
                if (number > 1)
                    name = file.stem().string() + " " + std::to_string(number) + file.extension().string();
                const fs::path info = trash.folder / "info" / (name + ".trashinfo");
                const int handle = open(info.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
                if (handle < 0)
                {
                    if (errno == EEXIST)
                        continue;
                    problem = errno;
                    return false;
                }
                const bool written = write(handle, note.data(), note.size()) == ssize_t(note.size());
                problem = written ? 0 : errno;
                close(handle);
                const fs::path to = trash.folder / "files" / name;
                struct stat taken = {};
                if (written && lstat(to.c_str(), &taken) == 0)
                {
                    unlink(info.c_str());   // (a file with no note, left by something else: never written over)
                    continue;
                }
                if (written && rename(file.c_str(), to.c_str()) == 0)
                {
                    moved = { file, to, info };
                    return true;
                }
                if (written)
                    problem = errno;
                unlink(info.c_str());
                return false;
            }
            problem = EEXIST;
            return false;
        }
    }

    bool MoveToTrash(const std::vector<fs::path>& files, std::string& error)
    {
        const std::optional<TrashFolder> home = HomeTrash();
        std::vector<Moved> done;
        for (const fs::path& given : files)
        {
            std::error_code ec;
            fs::path file = fs::absolute(given, ec).lexically_normal();
            if (!file.has_filename())
                file = file.parent_path();   // ("Folder/")
            // (Its folder with links followed, so its drive's top is found; the file itself may be a link, and
            // then the link goes, not what it points at.)
            if (const fs::path folder = fs::canonical(file.parent_path(), ec); !ec)
                file = folder / file.filename();
            const std::optional<dev_t> drive = DriveOf(file);
            if (!drive)
                continue;

            Moved moved;
            int problem = EXDEV;
            bool ok = home && DriveOf(home->folder) == drive && MoveInto(*home, file, moved, problem);
            if (!ok && problem == EXDEV)
                if (const std::optional<TrashFolder> other = DriveTrash(file, *drive))
                    ok = MoveInto(*other, file, moved, problem);
            if (!ok)
            {
                for (auto back = done.rbegin(); back != done.rend(); ++back)
                    if (rename(back->to.c_str(), back->from.c_str()) == 0)
                        unlink(back->info.c_str());
                error = "couldn't move " + ToUtf8(file) + " to the Trash ("
                    + (problem == EXDEV ? std::string("its drive has none and one couldn't be made") : std::string(std::strerror(problem)))
                    + "); nothing was deleted";
                return false;
            }
            done.push_back(moved);
        }
        return true;
    }
}
#endif
