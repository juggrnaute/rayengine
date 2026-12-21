// RayEngine - tests: the parts Linux has its own version of: the Trash (project/Trash), the folder picker
// (editor/FolderPickerProgram) and the crash report (CrashHandler).
// Copyright (c) 2026 RayEngine contributors.
#include <doctest/doctest.h>

#ifdef __linux__
#include "CrashHandler.h"
#include "LogFile.h"
#include "editor/FolderPickerProgram.h"
#include "project/AssetFiles.h"
#include "project/Trash.h"

#include <csignal>
#include <dlfcn.h>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace ray;
namespace fs = std::filesystem;

namespace
{
    struct Folder
    {
        fs::path path;
        Folder()
        {
            char name[] = "/tmp/ray-linux-XXXXXX";
            path = fs::canonical(mkdtemp(name));
        }
        ~Folder()
        {
            std::error_code ec;
            fs::permissions(path / "locked", fs::perms::owner_all, ec);
            fs::remove_all(path, ec);
        }
    };

    // The user's data folder somewhere else for a test: its Trash is then a test's own.
    struct DataHome
    {
        std::optional<std::string> before;
        explicit DataHome(const fs::path& folder)
        {
            if (const char* set = std::getenv("XDG_DATA_HOME"))
                before = set;
            setenv("XDG_DATA_HOME", folder.c_str(), 1);
        }
        ~DataHome()
        {
            if (before)
                setenv("XDG_DATA_HOME", before->c_str(), 1);
            else
                unsetenv("XDG_DATA_HOME");
        }
    };

    void Write(const fs::path& file, const std::string& text)
    {
        fs::create_directories(file.parent_path());
        std::ofstream(file) << text;
    }

    std::string Read(const fs::path& file)
    {
        std::ifstream in(file);
        std::stringstream text;
        text << in.rdbuf();
        return text.str();
    }

    void Program(const fs::path& file, const std::string& script)
    {
        Write(file, "#!/bin/sh\n" + script + "\n");
        chmod(file.c_str(), 0755);
    }
}

TEST_CASE("Trash: a deleted asset and its sidecar can be put back from where the desktop keeps them")
{
    Folder folder;
    DataHome data(folder.path / "data");
    const fs::path assets = folder.path / "My Project" / "Assets";
    Write(assets / "Rock 100%.gltf", "rock");
    Write(assets / "Rock 100%.gltf.meta", "meta");
    std::string error;
    REQUIRE(DeleteAssetFiles(assets, "Rock 100%.gltf", error));
    const fs::path trash = folder.path / "data" / "Trash";
    CHECK_FALSE(fs::exists(assets / "Rock 100%.gltf"));
    CHECK(Read(trash / "files" / "Rock 100%.gltf") == "rock");
    CHECK(Read(trash / "files" / "Rock 100%.gltf.meta") == "meta");
    // The note the file manager restores from: the full path, escaped, and when.
    const std::string note = Read(trash / "info" / "Rock 100%.gltf.trashinfo");
    CHECK(note.find("[Trash Info]\nPath=" + folder.path.string() + "/My%20Project/Assets/Rock%20100%25.gltf\nDeletionDate=20") == 0);
    // Only the user may look inside.
    struct stat info = {};
    REQUIRE(stat(trash.c_str(), &info) == 0);
    CHECK((info.st_mode & 0777) == 0700);
}

TEST_CASE("Trash: the same name deleted twice keeps both; folders go whole; links go, not what they point at")
{
    Folder folder;
    DataHome data(folder.path / "data");
    const fs::path trash = folder.path / "data" / "Trash";
    std::string error;
    for (const char* text : { "one", "two" })
    {
        Write(folder.path / "Wall.png", text);
        REQUIRE(MoveToTrash({ folder.path / "Wall.png" }, error));
    }
    CHECK(Read(trash / "files" / "Wall.png") == "one");
    CHECK(Read(trash / "files" / "Wall 2.png") == "two");
    CHECK(fs::exists(trash / "info" / "Wall 2.png.trashinfo"));

    Write(folder.path / "Pack" / "Deep" / "a.txt", "a");
    Write(folder.path / "kept.txt", "kept");
    fs::create_symlink(folder.path / "kept.txt", folder.path / "link.txt");
    REQUIRE(MoveToTrash({ folder.path / "Pack/", folder.path / "link.txt", folder.path / "never-there" }, error));
    CHECK(Read(trash / "files" / "Pack" / "Deep" / "a.txt") == "a");
    CHECK(fs::is_symlink(trash / "files" / "link.txt"));
    CHECK(Read(folder.path / "kept.txt") == "kept");
}

TEST_CASE("Trash: when one file can't go, the others come back and nothing is deleted")
{
    if (geteuid() == 0)
        return;   // (an administrator may move anything: checked by the mode below, which needs an ordinary user)
    Folder folder;
    DataHome data(folder.path / "data");
    Write(folder.path / "a.txt", "a");
    Write(folder.path / "locked" / "b.txt", "b");
    fs::permissions(folder.path / "locked", fs::perms::owner_read | fs::perms::owner_exec);
    std::string error;
    CHECK_FALSE(MoveToTrash({ folder.path / "a.txt", folder.path / "locked" / "b.txt" }, error));
    CHECK(error.find("nothing was deleted") != std::string::npos);
    CHECK(Read(folder.path / "a.txt") == "a");
    CHECK(Read(folder.path / "locked" / "b.txt") == "b");
    CHECK(fs::is_empty(folder.path / "data" / "Trash" / "info"));
}

TEST_CASE("Trash: on another drive, its own Trash at the drive's top")
{
    // /dev/shm is a drive of its own nearly everywhere; skipped where it isn't.
    struct stat shm = {}, tmp = {};
    char name[] = "/dev/shm/ray-trash-XXXXXX";
    if (stat("/dev/shm", &shm) != 0 || stat("/tmp", &tmp) != 0 || shm.st_dev == tmp.st_dev || !mkdtemp(name))
        return;
    const fs::path trash = "/dev/shm/.Trash-" + std::to_string(getuid());
    const bool there = fs::exists(trash) || fs::exists("/dev/shm/.Trash");
    Folder folder;
    DataHome data(folder.path / "data");
    const fs::path file = fs::path(name) / "Other drive.txt";
    Write(file, "far");
    std::string error;
    REQUIRE(MoveToTrash({ file }, error));
    CHECK_FALSE(fs::exists(file));
    if (!there)
    {
        CHECK(Read(trash / "files" / "Other drive.txt") == "far");
        const std::string note = Read(trash / "info" / "Other drive.txt.trashinfo");
        CHECK(note.find("Path=" + fs::path(name).filename().string() + "/Other%20drive.txt\n") != std::string::npos);
        fs::remove_all(trash);
    }
    fs::remove_all(name);
}

TEST_CASE("Folder picker: KDE's on KDE, the other where only it is installed, none without either")
{
    Folder folder;
    Program(folder.path / "one" / "zenity", "exit 0");
    Program(folder.path / "two" / "kdialog", "exit 0");
    Write(folder.path / "three" / "zenity", "not a program");
    const std::string both = (folder.path / "one").string() + ":" + (folder.path / "two").string();
    CHECK(FindFolderPicker(both, "GNOME").filename() == "zenity");
    CHECK(FindFolderPicker(both, "KDE").filename() == "kdialog");
    CHECK(FindFolderPicker((folder.path / "one").string(), "KDE").filename() == "zenity");
    CHECK(FindFolderPicker("", "").empty());
    CHECK(FindFolderPicker((folder.path / "three").string(), "").empty());
}

TEST_CASE("Folder picker: opens at the nearest folder that exists, and returns the folder chosen, whatever its name")
{
    Folder folder;
    const std::string there = folder.path.string();
    CHECK(FolderPickerCommand("/usr/bin/zenity", "Open", folder.path / "not" / "made yet").back() == "--filename=" + there + "/");
    CHECK(FolderPickerCommand("/usr/bin/kdialog", "Open", folder.path / "no").back() == there);

    Program(folder.path / "zenity", "printf 'chosen: %s\\n' \"$4\"");
    const std::vector<std::string> command = FolderPickerCommand(folder.path / "zenity", "It's \"here\"", folder.path);
    CHECK(RunFolderPicker(command, {}) == fs::path("chosen: --filename=" + there + "/"));
    Program(folder.path / "zenity", "echo /somewhere; exit 1");   // (cancelled)
    CHECK_FALSE(RunFolderPicker(command, {}));
    CHECK_FALSE(RunFolderPicker({ "/not/there" }, {}));

    // The window goes on taking its events while the picker is open.
    Program(folder.path / "zenity", "sleep 0.3; echo /slow");
    int idle = 0;
    CHECK(RunFolderPicker(command, [&] { ++idle; }) == fs::path("/slow"));
    CHECK(idle > 5);
}

// (Not static, not inlined: the report is checked for their names.)
[[gnu::noinline]] void CrashHereForTheTest(int* where) { *where = 5; asm volatile(""); }
[[gnu::noinline]] static int RecurseForTheTest(int depth)
{
    volatile char room[4096];
    room[depth % 4096] = char(depth);
    return RecurseForTheTest(depth + 1) + room[0];
}

[[gnu::noinline]] static void ThrowForTheTest()
{
    throw std::runtime_error("for the test");
}

static std::string CrashLog(const fs::path& folder, int& signal, void (*crash)())
{
    const pid_t child = fork();
    if (child == 0)
    {
        const rlimit none = { 0, 0 };
        setrlimit(RLIMIT_CORE, &none);
        StartLogFile(folder / "Editor.log");
        InstallCrashHandler();
        [&]() noexcept { crash(); }();   // (an exception ends it here, as one nobody catches does)
        _exit(0);
    }
    int status = 0;
    waitpid(child, &status, 0);
    signal = WIFSIGNALED(status) ? WTERMSIG(status) : 0;
    return Read(folder / "Editor.log");
}

TEST_CASE("Crash report: a bad pointer, a full stack and an unhandled exception are named in the log, with where")
{
    Folder folder;
    int signal = 0;
    std::string log = CrashLog(folder.path, signal, [] { CrashHereForTheTest(nullptr); });
    INFO(log);
    CHECK(signal == SIGSEGV);   // (it still ends as a crash, for whoever started it and the system's core dump)
    const size_t crashed = log.find("RayEngine crashed: access violation");
    REQUIRE(crashed != std::string::npos);
    // The first line of the list is the function that crashed, not the handler.
    const size_t first = log.find("recent first):\n", crashed);
    REQUIRE(first != std::string::npos);
    CHECK(log.compare(first + 15, 23, "  CrashHereForTheTest(i") == 0);

    log = CrashLog(folder.path, signal, [] { RecurseForTheTest(0); });
    CHECK(signal == SIGSEGV);
    CHECK(log.find("RecurseForTheTest") != std::string::npos);

    log = CrashLog(folder.path, signal, ThrowForTheTest);
    CHECK(signal == SIGABRT);
    CHECK(log.find("unhandled C++ exception") != std::string::npos);
}

#ifdef RAY_FSR_LIBRARY_PATH
TEST_CASE("FSR 3.1's Linux library: opens by itself, and has the functions the engine calls")
{
    // (RTLD_NOW: everything it needs is found, or it doesn't open. The picture it makes was compared with AMD's Windows
    // library's by hand: docs/plans/raydenoiser-engine.md.)
    void* const library = dlopen(RAY_FSR_LIBRARY_PATH, RTLD_NOW | RTLD_LOCAL);
    const char* const why = library ? "" : dlerror();
    INFO(why);
    REQUIRE(library);
    for (const char* name : { "ffxCreateContext", "ffxDestroyContext", "ffxConfigure", "ffxQuery", "ffxDispatch" })
        CHECK(dlsym(library, name) != nullptr);
    CHECK(dlsym(library, "vkCreateBuffer") == nullptr);   // (its own ways to Vulkan stay inside it)
    dlclose(library);
}
#endif
#endif
