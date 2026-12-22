// RayEngine - the folder picker on a Mac: the system's own panel.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/FolderDialog.h"

#import <AppKit/AppKit.h>

#include <imgui.h>

namespace fs = std::filesystem;

namespace ray
{
    bool HasFolderDialog() { return true; }

    std::optional<fs::path> PickFolder(const std::string& title, const fs::path& start)
    {
        std::optional<fs::path> chosen;
        @autoreleasepool
        {
            NSWindow* before = NSApp.keyWindow;
            NSOpenPanel* panel = [NSOpenPanel openPanel];
            panel.canChooseFiles = NO;
            panel.canChooseDirectories = YES;
            panel.canCreateDirectories = YES;
            panel.allowsMultipleSelection = NO;
            panel.message = [NSString stringWithUTF8String:title.c_str()];   // (macOS shows no title on these)
            std::error_code ec;
            fs::path from = start.empty() ? fs::path() : fs::absolute(start, ec).lexically_normal();
            while (!from.empty() && !fs::is_directory(from, ec) && from.has_relative_path())
                from = from.parent_path();
            if (!from.empty())
                panel.directoryURL = [NSURL fileURLWithFileSystemRepresentation:from.c_str() isDirectory:YES relativeToURL:nil];
            if ([panel runModal] == NSModalResponseOK && panel.URL)
                chosen = fs::path(panel.URL.fileSystemRepresentation);
            [before makeKeyAndOrderFront:nil];
        }
        // Clicks and keys the editor got meanwhile are dropped: the panel was in front.
        ImGuiIO& io = ImGui::GetIO();
        io.ClearEventsQueue();
        io.ClearInputKeys();
        io.ClearInputMouse();
        return chosen;
    }
}
