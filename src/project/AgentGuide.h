// RayEngine - AGENTS.md in a project (agents plan A1): what a coding agent opened on the project's
// folder needs to know: where the engine's docs and headers are, the rules a project's code
// follows, how to check a build, how scenes are set up. The file is the project's (the user can
// add to it); its last section, "This machine", is the editor's: the engine's folder and the build
// command with this machine's paths, rewritten when the project opens. No GPU, tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <filesystem>
#include <string>

namespace ray
{
    inline constexpr const char* kAgentGuideFile = "AGENTS.md";
    inline constexpr const char* kAgentGuideMachineHeading = "## This machine";

    // The whole guide, for `engineFolder` (the engine's source: docs/, include/) and `engineProgram`
    // (RayEngine's path).
    std::string AgentGuideText(const std::filesystem::path& projectFolder, const std::filesystem::path& engineFolder,
        const std::filesystem::path& engineProgram);
    // Writes the guide into a project that has none (`create`), or rewrites the "This machine"
    // section of the one there, leaving the rest as the user has it (a guide without that section,
    // the user's own, is left alone). True if the file is as it
    // should be now (written, refreshed or already right); false with `error` if it can't be
    // written. Without `create`, a project with no guide is left alone (true).
    bool WriteAgentGuide(const std::filesystem::path& projectFolder, const std::filesystem::path& engineFolder,
        const std::filesystem::path& engineProgram, bool create, std::string& error);
}
