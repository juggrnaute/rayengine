// RayEngine - the software the engine is built on, for Help > About and every game's credits
// (project/LicenseReport.h); its test holds it to THIRD_PARTY.md, which records the same list with
// where each comes from. Each one's licence text
// ships in the licenses folder beside the engine and every game built with it (cmake/Packaging.cmake).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <string>
#include <vector>

namespace ray
{
    struct ThirdPartyComponent
    {
        const char* name;      // as THIRD_PARTY.md names it (its table's first column starts with it)
        const char* use;       // what the engine uses it for, in plain words
        const char* licence;   // the licence it's used under
    };

    // Everything that ships in the editor or a game (not the tests' own: doctest, md4c).
    const std::vector<ThirdPartyComponent>& ThirdPartyComponents();

    // (No vendor's denoiser is in the engine: one installed as a plugin, render/DenoiserPlugin.h, brings its own
    // notice, shown in Help > About and written into a game's credits.)
    // FreeType's (its licence asks for this line where the software is credited).
    const char* FreeTypeAttribution();
}
