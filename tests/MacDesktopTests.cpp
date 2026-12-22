// RayEngine - tests: the parts the Mac has its own version of: the Trash (project/TrashMac), the names of its keys,
// memory (stats/ProcessMemory) and the crash report (CrashHandler). Built on a Mac only.
// Copyright (c) 2026 RayEngine contributors.
#include <doctest/doctest.h>

#include "CrashHandler.h"
#include "SystemWords.h"
#include "editor/DeleteKey.h"
#include "play/GameKeys.h"
#include "project/AssetFiles.h"
#include "project/Trash.h"
#include "render/mac/DockIcon.h"
#include "stats/ProcessMemory.h"

#include <csignal>
#include <cstdio>
#include <fstream>
#include <iterator>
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
            char name[] = "/tmp/ray-mac-XXXXXX";
            path = fs::canonical(mkdtemp(name));
        }
        ~Folder()
        {
            std::error_code ec;
            fs::remove_all(path, ec);
        }
    };

    void Write(const fs::path& file, const std::string& text) { std::ofstream(file) << text; }
    std::string Read(const fs::path& file)
    {
        std::ifstream in(file);
        return { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
    }
}

TEST_CASE("Mac Trash: a deleted asset and its sidecar go to the Trash whole, and come back")
{
    Folder project;
    const fs::path rock = project.path / "Ray Test Rock.png", meta = project.path / "Ray Test Rock.png.meta", folder = project.path / "Ray Test Folder";
    Write(rock, "rock");
    Write(meta, "meta");
    fs::create_directories(folder);
    Write(folder / "inside.txt", "inside");
    std::string error;
    std::vector<fs::path> where;
    REQUIRE_MESSAGE(MoveToTrash({ rock, meta, project.path / "not there", folder }, error, &where), error);
    CHECK_FALSE(fs::exists(rock));
    CHECK_FALSE(fs::exists(meta));
    CHECK_FALSE(fs::exists(folder));
    REQUIRE(where.size() == 3);
    CHECK(where[0].string().find("/.Trash/") != std::string::npos);
    // Back out of the real Trash, so a test leaves nothing in it.
    CHECK(std::rename(where[0].c_str(), rock.c_str()) == 0);
    CHECK(std::rename(where[1].c_str(), meta.c_str()) == 0);
    CHECK(std::rename(where[2].c_str(), folder.c_str()) == 0);
    CHECK(Read(rock) == "rock");
    CHECK(Read(folder / "inside.txt") == "inside");
}

TEST_CASE("Mac Trash: when one file can't go, the others come back and nothing is deleted")
{
    Folder project;
    const fs::path first = project.path / "Ray Test First.txt", locked = project.path / "locked";
    Write(first, "first");
    fs::create_directories(locked);
    Write(locked / "stuck.txt", "stuck");
    fs::permissions(locked, fs::perms::owner_read | fs::perms::owner_exec);
    std::string error;
    CHECK_FALSE(MoveToTrash({ first, locked / "stuck.txt" }, error));
    fs::permissions(locked, fs::perms::owner_all);
    CHECK(Read(first) == "first");
    CHECK(Read(locked / "stuck.txt") == "stuck");
    CHECK(error.find("nothing was deleted") != std::string::npos);
}

TEST_CASE("Mac: opening something that isn't there says so")
{
    std::string error;
    CHECK_FALSE(OpenWithDefaultProgram("/tmp/ray-mac-no-such-file.xyz", error));
    CHECK(error.find("couldn't open") != std::string::npos);
}

TEST_CASE("Mac keys: shortcuts are Cmd's, the game's Control is the Control key, delete deletes")
{
    CHECK(std::string(RAY_CTRL "+S") == "Cmd+S");
    CHECK(std::string(RAY_BIN) == "Trash");
    ImGuiContext* before = ImGui::GetCurrentContext();
    ImGuiContext* context = ImGui::CreateContext();
    ImGui::SetCurrentContext(context);
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(100.f, 100.f);
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    auto frame = [&](auto&& check) { ImGui::NewFrame(); check(); ImGui::EndFrame(); };
    const ImGuiKey gameControl = kGameKeys[size_t(Key::LeftCtrl)];
    // The keys as the window reports them: Cmd is Super there.
    io.AddKeyEvent(ImGuiKey_LeftSuper, true);
    io.AddKeyEvent(ImGuiMod_Super, true);
    frame([&] { CHECK(io.KeyCtrl); CHECK_FALSE(ImGui::IsKeyDown(gameControl)); });
    io.AddKeyEvent(ImGuiKey_LeftSuper, false);
    io.AddKeyEvent(ImGuiMod_Super, false);
    io.AddKeyEvent(ImGuiKey_LeftCtrl, true);
    io.AddKeyEvent(ImGuiMod_Ctrl, true);
    frame([&] { CHECK_FALSE(io.KeyCtrl); CHECK(ImGui::IsKeyDown(gameControl)); });
    io.AddKeyEvent(ImGuiKey_Backspace, true);
    frame([&] { CHECK(DeletePressed()); });
    ImGui::DestroyContext(context);
    ImGui::SetCurrentContext(before);
}

TEST_CASE("Mac mouse: Control+click is a right click in the editor, a left click in a game")
{
    ImGuiContext* before = ImGui::GetCurrentContext();
    ImGuiContext* context = ImGui::CreateContext();
    ImGui::SetCurrentContext(context);
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(100.f, 100.f);
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    auto buttons = [&](bool left, bool right) {
        ImGui::NewFrame();
        CHECK(ImGui::IsMouseDown(ImGuiMouseButton_Left) == left);
        CHECK(ImGui::IsMouseDown(ImGuiMouseButton_Right) == right);
        ImGui::EndFrame();
    };
    io.AddKeyEvent(ImGuiKey_LeftCtrl, true);   // (as the window reports the Control key)
    io.AddKeyEvent(ImGuiMod_Ctrl, true);
    buttons(false, false);
    AddGameMouseButton(0, true);
    buttons(true, false);
    CHECK(io.ConfigMacOSXBehaviors);
    AddGameMouseButton(0, false);
    buttons(false, false);
    io.AddMouseButtonEvent(0, true);
    buttons(false, true);
    AddGameMouseButton(0, false);   // (pressed on a panel, let go over the game: nothing stays held)
    buttons(false, false);
    ImGui::DestroyContext(context);
    ImGui::SetCurrentContext(before);
}

TEST_CASE("Mac icon: macOS reads the engine's icon file")
{
    std::ifstream file(fs::path(RAY_SOURCE_DIR) / "assets/icons/rayengine.ico", std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    CHECK(mac::LargestIconPicture(bytes.data(), bytes.size()) == 256);
    CHECK(mac::LargestIconPicture("no icon", 7) == 0);
}

TEST_CASE("Mac memory: what the program uses is counted, and grows with it")
{
    const uint64_t program = ProcessMemoryBytes(), heap = HeapBytesInUse();
    CHECK(program > 1024 * 1024);
    CHECK(heap > 0);
    std::vector<char> more(64 * 1024 * 1024, 1);
    CHECK(HeapBytesInUse() >= heap + more.size() / 2);
    CHECK(more[more.size() / 2] == 1);
}

TEST_CASE("Mac crash report: says what happened and where")
{
    Folder folder;
    const fs::path log = folder.path / "log.txt";
    std::FILE* file = std::fopen(log.c_str(), "w");
    REQUIRE(file);
    WriteCrashStack(SIGSEGV, fileno(file));
    std::fclose(file);
    const std::string text = Read(log);
    CHECK(text.find("RayEngine crashed: access violation") != std::string::npos);
    CHECK(text.find("RayEngineTests") != std::string::npos);
    CHECK(text.find("DiagnosticReports") != std::string::npos);
}
