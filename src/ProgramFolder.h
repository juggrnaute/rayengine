// RayEngine - where this program is.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <filesystem>

namespace ray
{
    // This program's own file, in full; empty if the system won't say.
    std::filesystem::path ProgramPath();
    // The folder it's in. (For what comes with the program, ResourceFolder.) Use this, not Donut's
    // GetDirectoryWithExecutable, which on a Mac answers with a folder that depends on where the program was started.
    std::filesystem::path ProgramFolder();
    // Where what comes with the program is: its shaders, assets, plugins, licences. The program's own folder, except in
    // a Mac app, which keeps them apart from its programs (<Name>.app/Contents/Resources, beside Contents/MacOS).
    std::filesystem::path ResourceFolder();
    // The .app this program runs from (<folder>/<Name>.app); empty when it isn't in one. Nothing may be written inside it.
    std::filesystem::path AppBundle();
    // The two for a program at `program` (tested).
    std::filesystem::path AppBundleOf(const std::filesystem::path& program);
    std::filesystem::path ResourceFolderOf(const std::filesystem::path& program);
}
