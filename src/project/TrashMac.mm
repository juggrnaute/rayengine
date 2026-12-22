// RayEngine - the Trash on a Mac: Finder's own, so Put Back works there.
// Copyright (c) 2026 RayEngine contributors.

#include "project/Trash.h"
#include "project/AssetMeta.h"

#import <Foundation/Foundation.h>

#include <cstdio>
#include <sys/stat.h>

namespace fs = std::filesystem;

namespace ray
{
    bool MoveToTrash(const std::vector<fs::path>& files, std::string& error, std::vector<fs::path>* where)
    {
        @autoreleasepool
        {
            std::vector<std::pair<fs::path, fs::path>> done;   // from, to
            for (const fs::path& given : files)
            {
                std::error_code ec;
                fs::path file = fs::absolute(given, ec).lexically_normal();
                if (!file.has_filename())
                    file = file.parent_path();   // ("Folder/")
                struct stat found = {};
                if (lstat(file.c_str(), &found) != 0)
                    continue;
                NSURL* from = [NSURL fileURLWithFileSystemRepresentation:file.c_str() isDirectory:S_ISDIR(found.st_mode) relativeToURL:nil];
                NSURL* to = nil;
                NSError* problem = nil;
                if (![[NSFileManager defaultManager] trashItemAtURL:from resultingItemURL:&to error:&problem] || !to)
                {
                    std::string kept;
                    for (auto back = done.rbegin(); back != done.rend(); ++back)
                        if (std::rename(back->second.c_str(), back->first.c_str()) != 0)
                            kept += (kept.empty() ? "" : ", ") + ToUtf8(back->first.filename());
                    const char* why = problem ? problem.localizedDescription.UTF8String : "no reason given";
                    error = "couldn't move " + ToUtf8(file) + " to the Trash (" + why + "); "
                        + (kept.empty() ? "nothing was deleted" : "already in the Trash, to put back from there: " + kept);
                    return false;
                }
                done.emplace_back(file, to.fileSystemRepresentation);
            }
            if (where)
                for (const auto& moved : done)
                    where->push_back(moved.second);
            return true;
        }
    }
}
