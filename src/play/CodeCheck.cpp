// RayEngine - building a project's code from the command line.
// Copyright (c) 2026 RayEngine contributors.

#include "play/CodeCheck.h"

#include "play/CodeBuild.h"
#include "play/GameCode.h"
#include "play/GameRuntime.h"

#include <chrono>
#include <thread>

namespace ray
{
    int BuildCodeForAgent(const std::filesystem::path& projectFolder, std::ostream& out)
    {
        if (!CodeBuild::HasCode(projectFolder))
        {
            out << "No code to build: " << projectFolder.string() << " has no .cpp file in Assets.\n";
            return 2;
        }
        CodeBuild::Settings settings = CodeBuild::ForProject(projectFolder);
        settings.buildFolder = projectFolder / "Cache" / "Code" / "Check" / "build";
        settings.outputFolder = projectFolder / "Cache" / "Code" / "Check" / "bin";
        CodeBuild build;
        build.Start(settings);
        while (build.Running())
        {
            for (const std::string& line : build.TakeOutput())
                out << line << "\n";
            out.flush();
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        build.Wait();
        for (const std::string& line : build.TakeOutput())
            out << line << "\n";
        const std::optional<CodeBuild::Result> result = build.Take();
        if (!result || !result->ok)
        {
            out << "BUILD FAILED: fix the errors above (file:line: error ...) and build again.\n";
            return 1;
        }
        out << "Built in " << result->seconds << " s.\n";

        // Loaded as the editor would: what it holds, or why it can't be used.
        GameRuntime runtime;
        GameCode code;
        std::string error;
        std::vector<std::string> warnings;
        const bool loaded = code.Load(result->library, projectFolder / "Cache" / "Code" / "Check" / "Loaded", runtime.Api(), error, warnings);
        for (const std::string& warning : warnings)
            out << "warning: " << warning << "\n";
        if (!loaded)
        {
            out << "LOAD FAILED: " << error << "\n";
            return 1;
        }
        out << "Components (" << code.Components().size() << "):";
        for (const std::string& name : code.Components())
            out << " " << name;
        out << "\nSystems (" << code.Systems().size() << "):";
        static const char* const kPhases[] = { "Input", "Gameplay", "AfterGameplay" };
        for (const GameCode::System& system : code.Systems())
            out << " " << system.name << " (" << (system.phase < 3 ? kPhases[system.phase] : "?") << ")";
        out << "\nOK: the editor loads this code when the project opens, or a moment after a file is saved.\n";
        code.Unload();
        return 0;
    }
}
