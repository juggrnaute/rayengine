// RayEngine - the program's icon in the Mac's Dock (DockIcon.h).
// Copyright (c) 2026 RayEngine contributors.

#include "render/mac/DockIcon.h"

#import <AppKit/AppKit.h>

#include <mach-o/dyld.h>
#include <mach-o/getsect.h>

#include <algorithm>

namespace ray::mac
{
static NSImage* ReadIcon(const void* bytes, size_t size)
{
    return bytes && size ? [[NSImage alloc] initWithData:[NSData dataWithBytes:bytes length:size]] : nil;
}

void ShowProgramIcon()
{
    @autoreleasepool
    {
        if ([NSBundle.mainBundle.bundlePath.pathExtension isEqualToString:@"app"])
            return;
        unsigned long size = 0;
        const auto* program = reinterpret_cast<const mach_header_64*>(_dyld_get_image_header(0));
        const void* bytes = getsectiondata(program, "__DATA", "__rayicon", &size); // (named in src/CMakeLists.txt)
        if (NSImage* icon = ReadIcon(bytes, size))
            NSApp.applicationIconImage = icon;
    }
}

int LargestIconPicture(const void* bytes, size_t size)
{
    @autoreleasepool
    {
        int largest = 0;
        for (NSImageRep* picture in ReadIcon(bytes, size).representations)
            largest = std::max(largest, int(picture.pixelsWide));
        return largest;
    }
}
}
