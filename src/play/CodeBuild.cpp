// RayEngine - building a project's code library.
// Copyright (c) 2026 RayEngine contributors.

#include "play/CodeBuild.h"
#include "BuildPaths.h"
#include "ProgramFolder.h"

#include "play/GameCode.h"
#include "scene/ValueComponents.h"

#include <algorithm>
#include <cctype>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX   // (the build defines it already; a file built alone might not)
#endif
#include <windows.h>
#elif defined(__linux__)
#include <unistd.h>
#endif

#if defined(_WIN32)
#define popen _popen
#define pclose _pclose
#endif

#ifndef RAY_CMAKE_COMMAND
#define RAY_CMAKE_COMMAND "cmake"
#endif
#ifndef RAY_CMAKE_GENERATOR
#define RAY_CMAKE_GENERATOR ""
#endif
#ifndef RAY_CMAKE_GENERATOR_PLATFORM
#define RAY_CMAKE_GENERATOR_PLATFORM ""
#endif

namespace ray
{
    namespace
    {
        std::string Quote(const std::filesystem::path& path)
        {
            return "\"" + path.string() + "\"";
        }

        // The files a new Code/ folder starts with. Plain words, no other engine's names (they're
        // written into projects).
        const char* kCMakeLists = R"(# The project's code: every .cpp and .h in this folder (and folders inside it) is built into
# the project's code library when the editor opens the project, or with Code > Build. The guide
# to writing it is the engine's docs/code.md.
cmake_minimum_required(VERSION 3.20)
project(Code LANGUAGES CXX)
include("${RAY_ENGINE_DIR}/cmake/ProjectCode.cmake")
)";

        const char* kExample = R"(// A first example: anything with a Spin component turns around its up axis while playing.
// Add Spin to an object (Inspector > Add Component > Spin), press Play, and it turns; change
// Degrees Per Second in the Inspector to make it faster. The guide is the engine's docs/code.md.

#include <rayengine/RayEngine.h>

// The data: what a script's public fields would be. Shown in the Inspector, saved, overridable.
struct Spin
{
    float degreesPerSecond = 45.f;
};
RAY_COMPONENT(Spin, degreesPerSecond);

// The code: runs every frame while playing, once for every object with a Spin (and a Transform,
// which every object has).
RAY_SYSTEM(SpinThings, ray::Phase::Gameplay, (ray::Transform& transform, const Spin& spin))
{
    transform.Rotate(ray::Vec3::Up(), spin.degreesPerSecond * ray::Time::Delta());
}
)";
    }

    namespace
    {
        // A command's first line of output ("" if none or it failed).
        std::string FirstLine(const std::string& command)
        {
#if defined(_WIN32)
            const std::string line = "\"" + command + " 2>nul\"";
#else
            const std::string line = command + " 2>/dev/null";
#endif
            FILE* pipe = popen(line.c_str(), "r");
            if (!pipe)
                return {};
            std::string text;
            char buffer[1024];
            if (fgets(buffer, sizeof buffer, pipe))
                text = buffer;
            while (fgets(buffer, sizeof buffer, pipe)) {}
            pclose(pipe);
            while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' '))
                text.pop_back();
            return text;
        }
    }

    std::string CodeBuild::VisualStudioGenerator(const std::string& version, const std::string& year)
    {
        const size_t dot = version.find('.');
        const std::string major = version.substr(0, dot);
        if (major.empty() || year.empty() || !std::all_of(major.begin(), major.end(), [](char c) { return c >= '0' && c <= '9'; }))
            return {};
        return "Visual Studio " + major + " " + year;
    }

    std::filesystem::path CodeBuild::PackagedEngineFolder(const std::filesystem::path& exeDir)
    {
        std::error_code ec;
        const std::filesystem::path source = exeDir / "source";
        return !exeDir.empty() && std::filesystem::exists(source / "cmake" / "ProjectCode.cmake", ec)
                   && std::filesystem::exists(source / "include" / "rayengine" / "RayEngine.h", ec)
                   ? source
                   : std::filesystem::path();
    }

    // The build tool that built the engine; CMake's own choice (Make) where that was Ninja and this machine,
    // another than the engine was built on, has none.
    static std::string GeneratorHere()
    {
        std::string generator = RAY_CMAKE_GENERATOR;
#if !defined(_WIN32)
        if (generator == "Ninja" && std::system("command -v ninja >/dev/null 2>&1") != 0)
            generator.clear();
#endif
        return generator;
    }

    CodeBuild::Settings CodeBuild::ForProject(const std::filesystem::path& projectFolder)
    {
        Settings s;
        s.codeFolder = projectFolder / "Code";
        s.buildFolder = projectFolder / "Cache" / "Code" / "build";
        s.outputFolder = projectFolder / "Cache" / "Code" / "bin";
        const std::filesystem::path packaged = PackagedEngineFolder(ResourceFolder());
        s.engineFolder = packaged.empty() ? ThisBuild().source : packaged;
        // The CMake that built the engine, where it still is (the machine that built it); else, on Windows, the one in
        // the newest Visual Studio with the C++ workload (vswhere, which Visual Studio's installer puts in a fixed
        // place); else none (Run says what to install). Elsewhere, cmake from the PATH.
        std::error_code ec;
        const std::filesystem::path built = RAY_CMAKE_COMMAND;
        if (built.is_absolute() && std::filesystem::exists(built, ec))
        {
            s.cmake = RAY_CMAKE_COMMAND;
            s.generator = GeneratorHere();
            s.platform = RAY_CMAKE_GENERATOR_PLATFORM;
            return s;
        }
#if defined(_WIN32)
        const char* programs = std::getenv("ProgramFiles(x86)");
        const std::filesystem::path vswhere = std::filesystem::path(programs ? programs : "C:\\Program Files (x86)")
                                              / "Microsoft Visual Studio" / "Installer" / "vswhere.exe";
        if (std::filesystem::exists(vswhere, ec))
        {
            const std::string ask = Quote(vswhere) + " -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property ";
            const std::filesystem::path install = FirstLine(ask + "installationPath");
            const std::filesystem::path cmake = install / "Common7" / "IDE" / "CommonExtensions" / "Microsoft" / "CMake" / "CMake" / "bin" / "cmake.exe";
            const std::string generator = VisualStudioGenerator(FirstLine(ask + "installationVersion"), FirstLine(ask + "catalog_productLineVersion"));
            if (!install.empty() && std::filesystem::exists(cmake, ec) && !generator.empty())
            {
                s.cmake = cmake.string();
                s.generator = generator;
                s.platform = "x64";
            }
        }
#elif defined(__APPLE__)
        // (An app opened from Finder is given none of the folders a terminal searches: CMake is looked for where
        // Homebrew and CMake's own app put it.)
        s.cmake = FirstLine("command -v cmake");
        const char* home = std::getenv("HOME");
        for (const std::filesystem::path& candidate : { std::filesystem::path("/opt/homebrew/bin/cmake"), std::filesystem::path("/usr/local/bin/cmake"),
                 std::filesystem::path("/Applications/CMake.app/Contents/bin/cmake"),
                 std::filesystem::path(home ? home : "") / "Applications/CMake.app/Contents/bin/cmake" })
            if (s.cmake.empty() && std::filesystem::exists(candidate, ec))
                s.cmake = candidate.string();
        s.generator = GeneratorHere();
#else
        s.cmake = "cmake";
        s.generator = GeneratorHere();
#endif
        return s;
    }

    CodeBuild::~CodeBuild()
    {
        if (m_thread.joinable())
            m_thread.join();
    }

    void CodeBuild::Start(const Settings& settings)
    {
        if (m_running.load())
            return;
        if (m_thread.joinable())
            m_thread.join();
        m_running = true;
        m_thread = std::thread([this, settings] { Run(settings); });
    }

    std::vector<std::string> CodeBuild::TakeOutput()
    {
        std::lock_guard lock(m_mutex);
        return std::exchange(m_output, {});
    }

    std::optional<CodeBuild::Result> CodeBuild::Take()
    {
        if (m_running.load())
            return std::nullopt;
        std::lock_guard lock(m_mutex);
        return std::exchange(m_result, std::nullopt);
    }

    void CodeBuild::Wait()
    {
        if (m_thread.joinable())
            m_thread.join();
    }

    int CodeBuild::RunCommand(const std::string& command)
    {
#if defined(_WIN32)
        // cmd.exe takes off one pair of quotes around the whole line.
        const std::string line = "\"" + command + " 2>&1\"";
#else
        const std::string line = command + " 2>&1";
#endif
        FILE* pipe = popen(line.c_str(), "r");
        if (!pipe)
        {
            std::lock_guard lock(m_mutex);
            m_output.push_back("Couldn't run CMake (" + command + ").");
            return -1;
        }
        std::string pending;
        char buffer[512];
        while (fgets(buffer, sizeof buffer, pipe))
        {
            pending += buffer;
            size_t end;
            while ((end = pending.find('\n')) != std::string::npos)
            {
                std::string text = pending.substr(0, end);
                if (!text.empty() && text.back() == '\r')
                    text.pop_back();
                pending.erase(0, end + 1);
                if (!text.empty())
                {
                    std::lock_guard lock(m_mutex);
                    m_output.push_back(std::move(text));
                }
            }
        }
        if (!pending.empty())
        {
            std::lock_guard lock(m_mutex);
            m_output.push_back(pending);
        }
        return pclose(pipe);
    }

    void CodeBuild::Run(Settings settings)
    {
        const auto start = std::chrono::steady_clock::now();
        Result result;
        std::error_code ec;
        std::filesystem::create_directories(settings.buildFolder, ec);
        int code = 0;
        if (settings.cmake.empty())
        {
            {
                std::lock_guard lock(m_mutex);
#ifdef __APPLE__
                m_output.push_back("This project's code can't be built here: CMake isn't installed. Install CMake (cmake.org, or Homebrew's), "
                                   "and Apple's compiler (type xcode-select --install in Terminal), then Code > Build. "
                                   "The scene runs meanwhile, without the project's code.");
#else
                m_output.push_back("This project's code can't be built here: Visual Studio's C++ workload isn't installed. Install "
                                   "Visual Studio with \"Desktop development with C++\" (Visual Studio Installer), then Code > Build. "
                                   "The scene runs meanwhile, without the project's code.");
#endif
            }
            result.seconds = 0.0;
            {
                std::lock_guard lock(m_mutex);
                m_result = result;
            }
            m_running = false;
            return;
        }
        // Set up once, and again if the CMake file's cache went missing or names another engine folder (the engine
        // moved, or its folder was renamed: the build kept including the old folder's ProjectCode.cmake and failed,
        // the author, 2026-12-13); building checks the CMake file itself afterwards.
        if (!CacheMatchesEngine(settings.buildFolder, settings.engineFolder))
        {
            // (A cache from another engine folder may name other generators' and tools' paths too: begun afresh.)
            std::filesystem::remove(settings.buildFolder / "CMakeCache.txt", ec);
            std::filesystem::remove_all(settings.buildFolder / "CMakeFiles", ec);
            std::string configure = Quote(settings.cmake) + " -S " + Quote(settings.codeFolder) + " -B " + Quote(settings.buildFolder);
            if (!settings.generator.empty())
                configure += " -G " + Quote(settings.generator);
            if (!settings.platform.empty())
                configure += " -A " + settings.platform;
            configure += " -DRAY_ENGINE_DIR=" + Quote(settings.engineFolder.generic_string()) + " -DRAY_CODE_OUTPUT="
                + Quote(settings.outputFolder.generic_string()) + " -DCMAKE_BUILD_TYPE=Release";
            code = RunCommand(configure);
        }
        if (code == 0)
            code = RunCommand(Quote(settings.cmake) + " --build " + Quote(settings.buildFolder) + " --config Release");
        result.library = settings.outputFolder / GameCode::LibraryFileName();
        result.ok = code == 0 && std::filesystem::exists(result.library, ec);
        result.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        {
            std::lock_guard lock(m_mutex);
            m_result = result;
        }
        m_running = false;
    }

    bool CodeBuild::CacheMatchesEngine(const std::filesystem::path& buildFolder, const std::filesystem::path& engineFolder)
    {
        std::ifstream cache(buildFolder / "CMakeCache.txt");
        if (!cache)
            return false;
        std::string line;
        while (std::getline(cache, line))
        {
            if (line.rfind("RAY_ENGINE_DIR:", 0) != 0)
                continue;
            const size_t equals = line.find('=');
            if (equals == std::string::npos)
                return false;
            std::string value = line.substr(equals + 1);
            while (!value.empty() && (value.back() == '\r' || value.back() == ' '))
                value.pop_back();
            std::error_code ec;
            if (std::filesystem::equivalent(std::filesystem::path(value), engineFolder, ec))
                return true;
            return std::filesystem::path(value).lexically_normal() == engineFolder.lexically_normal();
        }
        return false;
    }

    uint64_t CodeBuild::Signature(const std::filesystem::path& codeFolder)
    {
        // FNV-1a over each file's path, size and time, in the order listed (sorted: listings may
        // come in any order).
        std::vector<std::string> entries;
        std::error_code ec;
        for (auto it = std::filesystem::recursive_directory_iterator(codeFolder, ec); !ec && it != std::filesystem::recursive_directory_iterator();
             it.increment(ec))
        {
            const std::filesystem::path& path = it->path();
            const std::string ext = path.extension().string();
            const std::string name = path.filename().string();
            if (!it->is_regular_file(ec) || !(ext == ".cpp" || ext == ".h" || ext == ".hpp" || ext == ".inl" || name == "CMakeLists.txt"))
                continue;
            const auto size = it->file_size(ec);
            const auto time = it->last_write_time(ec).time_since_epoch().count();
            entries.push_back(path.generic_string() + "|" + std::to_string(size) + "|" + std::to_string((long long)time));
        }
        std::sort(entries.begin(), entries.end());
        uint64_t hash = 14695981039346656037ull;
        for (const std::string& entry : entries)
            for (char c : entry + "\n")
            {
                hash ^= uint8_t(c);
                hash *= 1099511628211ull;
            }
        return hash;
    }

    bool CodeBuild::HasCode(const std::filesystem::path& projectFolder)
    {
        std::error_code ec;
        return std::filesystem::exists(projectFolder / "Code" / "CMakeLists.txt", ec);
    }

    bool CodeBuild::CreateCodeFolder(const std::filesystem::path& projectFolder, std::string& error)
    {
        const std::filesystem::path folder = projectFolder / "Code";
        std::error_code ec;
        if (std::filesystem::exists(folder / "CMakeLists.txt", ec))
        {
            error = "the project already has a Code folder";
            return false;
        }
        std::filesystem::create_directories(folder, ec);
        if (ec)
        {
            error = "couldn't make " + folder.string() + " (" + ec.message() + ")";
            return false;
        }
        auto write = [&](const std::filesystem::path& path, const char* text) {
            if (std::filesystem::exists(path, ec))
                return true;   // (kept: someone's own file)
            std::ofstream file(path, std::ios::binary);
            file << text;
            return bool(file);
        };
        if (!write(folder / "CMakeLists.txt", kCMakeLists) || !write(folder / "Spin.cpp", kExample))
        {
            error = "couldn't write the files in " + folder.string();
            return false;
        }
        return true;
    }

    bool CodeBuild::CheckComponentName(const std::string& name, std::string& error)
    {
        if (name.empty())
        {
            error = "give it a name";
            return false;
        }
        if (std::isdigit(static_cast<unsigned char>(name[0])))
        {
            error = "a name can't start with a digit";
            return false;
        }
        for (char c : name)
            if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_')
            {
                error = "use letters, digits and _ only (no spaces): Health, DoorOpener";
                return false;
            }
        static const char* const kWords[] = { "alignas", "alignof", "and", "asm", "auto", "bool", "break", "case", "catch", "char", "class",
            "const", "constexpr", "continue", "default", "delete", "do", "double", "else", "enum", "explicit", "export", "extern", "false",
            "float", "for", "friend", "goto", "if", "inline", "int", "long", "mutable", "namespace", "new", "not", "nullptr", "operator",
            "or", "private", "protected", "public", "register", "return", "short", "signed", "sizeof", "static", "struct", "switch",
            "template", "this", "throw", "true", "try", "typedef", "typename", "union", "unsigned", "using", "virtual", "void", "volatile",
            "while", "ray" };
        for (const char* word : kWords)
            if (name == word)
            {
                error = "\"" + name + "\" is one of C++'s own words";
                return false;
            }
        if (const ValueType* type = FindValueType(name); type && !type->fromProjectCode)
        {
            error = "the engine has a component called " + name;
            return false;
        }
        return true;
    }

    std::filesystem::path CodeBuild::CreateComponentFile(const std::filesystem::path& folder, const std::string& name, std::string& error)
    {
        if (!CheckComponentName(name, error))
            return {};
        const std::filesystem::path file = folder / (name + ".cpp");
        std::error_code ec;
        if (std::filesystem::exists(file, ec))
        {
            error = file.filename().string() + " exists already";
            return {};
        }
        std::filesystem::create_directories(folder, ec);
        std::ofstream out(file, std::ios::binary);
        out << "// " << name << ": what it does, in a line. The guide is the engine's docs/code.md.\n"
               "\n"
               "#include <rayengine/RayEngine.h>\n"
               "\n"
               "// The data each object with a "
            << name << " has: shown in the Inspector, saved, overridable per instance.\n"
               "struct "
            << name << "\n"
               "{\n"
               "    float speed = 1.f;\n"
               "};\n"
               "RAY_COMPONENT("
            << name << ", speed);\n"
               "\n"
               "// Runs every frame while playing, for every object with a "
            << name << ".\n"
               "RAY_SYSTEM(Update"
            << name << ", ray::Phase::Gameplay, (ray::Transform& transform, const " << name << "& data))\n"
               "{\n"
               "    // For example, move forward: transform.position += transform.Forward() * (data.speed * ray::Time::Delta());\n"
               "    (void)transform;\n"
               "    (void)data;\n"
               "}\n";
        if (!out)
        {
            error = "couldn't write " + file.string();
            return {};
        }
        return file;
    }
}
