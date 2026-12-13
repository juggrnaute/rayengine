// RayEngine - building a project's Code/ folder into its code library (gameplay plan G2, decision
// 0012), in the background: CMake with the engine's own CMake, generator and compiler
// (cmake/ProjectCode.cmake), its output passed on line by line for the Console. On a machine that
// didn't build the engine (a packaged editor), the engine's headers and ProjectCode.cmake come from
// beside the editor (source/: Packaging.cmake) and CMake from the Visual Studio found there
// (Microsoft's vswhere); without one, a plain message. No GPU, so it is tested (the test builds a
// small project's code with the machine's compiler).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <atomic>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace ray
{
    class CodeBuild
    {
    public:
        struct Settings
        {
            std::filesystem::path codeFolder;       // <project>/Code
            std::filesystem::path buildFolder;      // <project>/Cache/Code/build
            std::filesystem::path outputFolder;     // <project>/Cache/Code/bin: the library goes here
            std::filesystem::path engineFolder;     // the engine's source folder (cmake/, include/)
            std::string cmake;                      // the CMake to run (empty: none found, Run says so)
            std::string generator;                  // CMake's -G
            std::string platform;                   // CMake's -A ("" for none)
        };
        // A project's: the engine's folder beside this program when it carries one (source/ with
        // cmake/ProjectCode.cmake), else where the engine was built; the CMake and generator the
        // engine was built with where that CMake is still there, else (Windows) Visual Studio's
        // own, found with vswhere.
        static Settings ForProject(const std::filesystem::path& projectFolder);
        // The generator for a Visual Studio of this version ("17.14.36310.24") and year ("2022"):
        // "Visual Studio 17 2022". Empty if either is missing.
        static std::string VisualStudioGenerator(const std::string& version, const std::string& year);
        // A packaged editor's engine folder (`exeDir`/source), or empty if it has none.
        static std::filesystem::path PackagedEngineFolder(const std::filesystem::path& exeDir);
        // Whether a project's code build, set up earlier, still points at this engine: its CMake cache's RAY_ENGINE_DIR
        // is `engineFolder` (false where the cache is missing or names another folder: the engine moved or was renamed).
        static bool CacheMatchesEngine(const std::filesystem::path& buildFolder, const std::filesystem::path& engineFolder);

        struct Result
        {
            bool ok = false;
            std::filesystem::path library;          // the built library (when ok)
            double seconds = 0.0;
        };

        CodeBuild() = default;
        ~CodeBuild();
        CodeBuild(const CodeBuild&) = delete;
        CodeBuild& operator=(const CodeBuild&) = delete;

        // Starts building (set up first if the build folder is new). Ignored while one is running.
        void Start(const Settings& settings);
        [[nodiscard]] bool Running() const { return m_running.load(); }
        // The build's output since the last call, a line each.
        std::vector<std::string> TakeOutput();
        // The result once finished (once).
        std::optional<Result> Take();
        // Waits for the build to finish.
        void Wait();

        // A number that changes whenever a file the build reads under `codeFolder` (.cpp, .h, .hpp,
        // .inl, CMakeLists.txt) is saved, added, removed or renamed: the editor watches it to rebuild
        // (gameplay G4). Reads the folder's listing only (sizes and times), not the files.
        static uint64_t Signature(const std::filesystem::path& codeFolder);
        // Whether a project has code to build (a Code/CMakeLists.txt).
        static bool HasCode(const std::filesystem::path& projectFolder);
        // Makes a project's Code/ folder: its CMake file and a first example (Spin.cpp). False with
        // `error` if it can't, or if there is one already.
        static bool CreateCodeFolder(const std::filesystem::path& projectFolder, std::string& error);
        // Whether `name` can name a component (and its file): a C++ name (letters, digits and
        // underscores, not starting with a digit), not one of C++'s own words, not an engine
        // component's. False with `error` saying why.
        static bool CheckComponentName(const std::string& name, std::string& error);
        // A new file `<name>.cpp` in `folder` (inside Code/) with a component and its system ready to
        // fill in (Explorer > Code > Create > Component). Its path, or empty with `error`.
        static std::filesystem::path CreateComponentFile(const std::filesystem::path& folder, const std::string& name, std::string& error);

    private:
        void Run(Settings settings);
        // Runs a command, passing its output on; its exit code.
        int RunCommand(const std::string& command);

        std::thread m_thread;
        std::atomic<bool> m_running{ false };
        std::mutex m_mutex;
        std::vector<std::string> m_output;
        std::optional<Result> m_result;
    };
}
