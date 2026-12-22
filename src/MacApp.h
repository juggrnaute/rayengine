// RayEngine - a Mac app's folder (docs/plans/mac.md, "An app a stranger can run"): where things go in a built
// game's .app, its Info.plist, and its signature. The editor's own app is made by cmake/PackageMac.cmake,
// laid out the same.
//
//   <Name>.app/Contents/Info.plist
//   <Name>.app/Contents/MacOS/        programs
//   <Name>.app/Contents/Frameworks/   the graphics libraries (ours, and Apple's shader converter)
//   <Name>.app/Contents/Resources/    everything else (ResourceFolder, ProgramFolder.h)
//
// Nothing may be written inside an app once it's signed: macOS then says it's damaged.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace ray
{
    // Apple's shader converter. It ships exactly as Apple made it: never stripped, edited or signed again.
    inline constexpr const char* kAppleShaderConverter = "libmetalirconverter.dylib";

    // Where a file of the game's (its path in a flat game folder, as on the other systems) goes inside the .app:
    // the program, a library beside it, or a resource.
    std::filesystem::path MacAppPath(const std::filesystem::path& inGame, const std::string& programName);

    // An Info.plist for a game called `name`, whose program is `programName`. `icon`: it has Resources/Game.icns.
    std::string MacGameInfoPlist(std::string_view name, const std::string& programName, bool icon);

    // Signs the app "ad hoc" (no Apple account: a seal that it's whole, not who made it): its own libraries and
    // extra programs first, the app last, Apple's library left alone; then checks it. The hardened runtime stays
    // off, so the project's own Code.dylib loads. Works without Xcode. A Mac only: elsewhere false.
    bool SignMacApp(const std::filesystem::path& app, std::string& error);
}
