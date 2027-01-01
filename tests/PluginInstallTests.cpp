// RayEngine tests - installing a denoiser plugin's files (PluginInstall.h, project/Sha256.h): a plugin that needs
// its maker's files isn't started or shown until they are there; a download is checked before anything is kept.
// The downloading and unpacking are stand-ins: nothing here touches the network.
// Copyright (c) 2026 RayEngine contributors.

#include "PluginInstall.h"
#include "project/Sha256.h"

#include <doctest/doctest.h>

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <thread>

using namespace ray;
namespace fs = std::filesystem;

namespace
{
    void Write(const fs::path& file, const std::string& text)
    {
        fs::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary) << text;
    }
    std::string Hash(const std::string& text) { return Sha256Hex(reinterpret_cast<const uint8_t*>(text.data()), text.size()); }

    // A folder holding a copy of the test plugin that needs files, as a program's `plugins` folder.
    fs::path PluginsFolder(const char* name)
    {
        const fs::path folder = fs::temp_directory_path() / name;
        fs::remove_all(folder);
        fs::create_directories(folder);
        fs::copy_file(RAY_TEST_PLUGIN_NEEDS_PATH, folder / fs::path(RAY_TEST_PLUGIN_NEEDS_PATH).filename());
        return folder;
    }

    // Downloading and unpacking, without either: a "zip" is a file whose entries the stand-in writes out.
    PluginInstallTools Stubs(std::vector<std::string>* fetched = nullptr)
    {
        PluginInstallTools tools;
        tools.fetch = [fetched](const std::string& url, const fs::path& file, std::string&) {
            if (fetched)
                fetched->push_back(url);
            Write(file, url.find(".zip") != std::string::npos ? "archive" : "model");
            return true;
        };
        tools.unzip = [](const fs::path&, const std::vector<std::string>& entries, const fs::path& folder, std::string&) {
            for (const std::string& entry : entries)
                Write(folder / fs::path(entry), "from the archive: " + entry);
            return true;
        };
        return tools;
    }
}

TEST_CASE("SHA-256: the standard's own examples, and a file read in pieces")
{
    // FIPS 180-4's examples (the empty message, "abc", the 448-bit message).
    CHECK(Hash("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(Hash("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(Hash("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    // A million 'a's (the standard's long example), through the file reader.
    const fs::path file = fs::temp_directory_path() / "ray-sha256-test.bin";
    Write(file, std::string(1000000, 'a'));
    CHECK(Sha256HexOfFile(file) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    fs::remove(file);
    CHECK(Sha256HexOfFile(fs::temp_directory_path() / "ray-no-such-file.bin").empty());
}

TEST_CASE("Plugin install: a plugin whose maker's files aren't there needs installing, and says what it needs")
{
    const fs::path folder = PluginsFolder("ray-plugin-needs");
    std::string said;
    std::unique_ptr<DenoiserPlugin> plugin = DenoiserPlugin::Open(folder / fs::path(RAY_TEST_PLUGIN_NEEDS_PATH).filename(), said);
    INFO(said);
    REQUIRE(plugin);
    CHECK(plugin->NeedsInstall());
    REQUIRE(plugin->Downloads().size() == 2);
    CHECK(plugin->Downloads()[0].megabytes == 12);
    REQUIRE(plugin->Downloads()[0].files.size() == 2);
    CHECK(plugin->Downloads()[0].files[0].first == "bin/x64/maker.dll");
    CHECK(plugin->Downloads()[0].files[0].second == "maker.dll");
    CHECK(plugin->Downloads()[1].files[0].first.empty());   // (the download itself)
    REQUIRE(plugin->InstallPrompt().size() == 3);           // (its blank line kept)
    CHECK(plugin->InstallPrompt()[1].empty());
    CHECK(plugin->LicenceUrl() == "https://example.invalid/licence");
    CHECK(plugin->MakersPossessive() == "Test Maker's");
    // Not installed: not a plugin a game is built with, and no notice of it in anyone's credits.
    CHECK_FALSE(DenoiserPluginInstalled(folder));
    CHECK(InstalledDenoiserPluginNotice(folder).empty());
    // All three files there: installed.
    for (const char* name : { "maker.dll", "Maker-LICENSE.txt", "model.bin" })
        Write(folder / name, "x");
    CHECK_FALSE(plugin->NeedsInstall());
    CHECK(DenoiserPluginInstalled(folder));
    CHECK(InstalledDenoiserPluginNotice(folder).size() == 2);
    // Uninstalling: asked for now, done at the next start, when nothing of its maker's is in use. Not asked: nothing.
    CHECK_FALSE(ApplyPluginUninstall(*plugin));
    CHECK(fs::exists(folder / "maker.dll"));
    RequestPluginUninstall(folder, true);
    CHECK(PluginUninstallRequested(folder));
    RequestPluginUninstall(folder, false);   // (changed their mind)
    CHECK_FALSE(PluginUninstallRequested(folder));
    RequestPluginUninstall(folder, true);
    CHECK(ApplyPluginUninstall(*plugin));
    CHECK_FALSE(fs::exists(folder / "maker.dll"));
    CHECK_FALSE(fs::exists(folder / "Maker-LICENSE.txt"));
    CHECK_FALSE(fs::exists(folder / "model.bin"));
    CHECK_FALSE(PluginUninstallRequested(folder));
    CHECK(plugin->NeedsInstall());   // (the plugin itself stays, offered again)
    plugin.reset();
    fs::remove_all(folder);
    // (A plugin that brings everything, the plain test plugin, never needs installing.)
    std::unique_ptr<DenoiserPlugin> whole = DenoiserPlugin::Open(RAY_TEST_PLUGIN_PATH, said);
    REQUIRE(whole);
    CHECK_FALSE(whole->NeedsInstall());
    CHECK(whole->Downloads().empty());
    CHECK(whole->MakersPossessive() == "its maker's");
}

TEST_CASE("Plugin install: each download checked against its hash, its files put beside the plugin; nothing kept otherwise")
{
    const fs::path folder = fs::temp_directory_path() / "ray-plugin-install";
    const fs::path working = fs::temp_directory_path() / "ray-plugin-install-work";
    fs::remove_all(folder);
    fs::create_directories(folder);
    PluginDownload archive;
    archive.url = "https://example.invalid/maker-sdk.zip";
    archive.sha256 = Hash("archive");
    archive.megabytes = 12;
    archive.files = { { "bin/x64/maker.dll", "maker.dll" }, { "licence.txt", "Maker-LICENSE.txt" } };
    PluginDownload model;
    model.url = "https://example.invalid/model.bin";
    model.sha256 = Hash("model");
    model.files = { { "", "model.bin" } };

    std::vector<std::string> fetched, steps;
    std::string error;
    REQUIRE_MESSAGE(InstallPluginFiles({ archive, model }, folder, working, Stubs(&fetched), [&](const std::string& s) { steps.push_back(s); }, error), error);
    CHECK(fetched.size() == 2);
    CHECK(fs::exists(folder / "maker.dll"));
    CHECK(fs::exists(folder / "Maker-LICENSE.txt"));
    CHECK(fs::exists(folder / "model.bin"));
    CHECK_FALSE(fs::exists(working));   // (the scratch folder is gone)
    REQUIRE_FALSE(steps.empty());
    CHECK(steps.front().find("12 MB") != std::string::npos);

    // A download that isn't the file expected: refused, and nothing of either download is kept.
    fs::remove_all(folder);
    fs::create_directories(folder);
    PluginDownload wrong = model;
    wrong.sha256 = Hash("something else");
    CHECK_FALSE(InstallPluginFiles({ archive, wrong }, folder, working, Stubs(), {}, error));
    CHECK(error.find("isn't the file the plugin expects") != std::string::npos);
    CHECK(fs::is_empty(folder));
    // (A hash written in capitals is the same hash.)
    PluginDownload capitals = model;
    for (char& c : capitals.sha256)
        c = char(std::toupper(static_cast<unsigned char>(c)));
    CHECK(InstallPluginFiles({ capitals }, folder, working, Stubs(), {}, error));

    // Not https; a file named outside the plugin's folder; a download that fails; an archive without the file.
    PluginDownload plain = model;
    plain.url = "http://example.invalid/model.bin";
    CHECK_FALSE(InstallPluginFiles({ plain }, folder, working, Stubs(), {}, error));
    CHECK(error.find("https") != std::string::npos);
    PluginDownload outside = model;
    outside.files = { { "", "../model.bin" } };
    CHECK_FALSE(InstallPluginFiles({ outside }, folder, working, Stubs(), {}, error));
    CHECK(error.find("outside its own folder") != std::string::npos);
    PluginInstallTools failing = Stubs();
    failing.fetch = [](const std::string&, const fs::path&, std::string& why) { why = "no network"; return false; };
    CHECK_FALSE(InstallPluginFiles({ model }, folder, working, failing, {}, error));
    CHECK(error.find("no network") != std::string::npos);
    PluginInstallTools hollow = Stubs();
    hollow.unzip = [](const fs::path&, const std::vector<std::string>&, const fs::path&, std::string&) { return true; };
    fs::remove_all(folder);
    fs::create_directories(folder);
    CHECK_FALSE(InstallPluginFiles({ archive }, folder, working, hollow, {}, error));
    CHECK(error.find("doesn't hold") != std::string::npos);
    CHECK(fs::is_empty(folder));
    fs::remove_all(folder);
}

TEST_CASE("Plugin install: a plugin's own last step makes a file; what it only needed for that isn't kept")
{
    const fs::path folder = fs::temp_directory_path() / "ray-plugin-install-makes", working = fs::temp_directory_path() / "ray-plugin-install-makes-work";
    fs::remove_all(folder);
    fs::create_directories(folder);
    fs::copy_file(RAY_TEST_PLUGIN_MAKES_PATH, folder / fs::path(RAY_TEST_PLUGIN_MAKES_PATH).filename());
    std::string said, error;
    std::unique_ptr<DenoiserPlugin> plugin = DenoiserPlugin::Open(folder / fs::path(RAY_TEST_PLUGIN_MAKES_PATH).filename(), said);
    INFO(said);
    REQUIRE(plugin);
    CHECK(plugin->NeedsInstall());
    std::vector<PluginDownload> downloads = plugin->Downloads();
    REQUIRE(downloads.size() == 1);
    CHECK(downloads[0].files.empty());
    REQUIRE(downloads[0].forInstall.size() == 1);
    CHECK(downloads[0].Kept() == std::vector<std::string>{ "whole.bin" });
    downloads[0].sha256 = Hash("model");   // (what the stand-in for downloading writes)
    const PluginInstallStep last = plugin->InstallStep();
    REQUIRE(last);

    // The step fails, or makes nothing: said, and nothing is left beside the plugin.
    const auto beside = [&] { return std::distance(fs::directory_iterator(folder), fs::directory_iterator()); };
    CHECK_FALSE(InstallPluginFiles(downloads, folder, working, Stubs(), {}, error, [](const fs::path&, std::string& why) { why = "no linker"; return false; }));
    CHECK(error == "Couldn't finish installing: no linker");
    CHECK(beside() == 1);
    CHECK_FALSE(InstallPluginFiles(downloads, folder, working, Stubs(), {}, error, [](const fs::path&, std::string&) { return true; }));
    CHECK(error.find("whole.bin wasn't made") != std::string::npos);
    CHECK(beside() == 1);

    REQUIRE_MESSAGE(InstallPluginFiles(downloads, folder, working, Stubs(), {}, error, last), error);
    CHECK(beside() == 2);
    CHECK_FALSE(fs::exists(folder / "part.bin"));
    std::string text;
    std::getline(std::ifstream(folder / "whole.bin"), text);
    CHECK(text == "whole: model");
    CHECK_FALSE(plugin->NeedsInstall());
    RequestPluginUninstall(folder, true);
    CHECK(ApplyPluginUninstall(*plugin));
    CHECK(plugin->NeedsInstall());
    CHECK(beside() == 1);
    plugin.reset();
    std::error_code ec;
    fs::remove_all(folder, ec);   // (Windows: the library stays loaded, so its file stays)
}

TEST_CASE("The DLSS plugins' sources: no file of NVIDIA's NGX SDK is included or kept")
{
    // 2026-12-30: "no NVIDIA code compiled under any circumstances, ever." (The Windows plugin includes Streamline's
    // headers, which are MIT; NGX's come with NVIDIA's own licence.)
    for (const char* folder : { "plugins/dlss", "plugins/dlss-linux" })
        for (const auto& entry : fs::recursive_directory_iterator(fs::path(RAY_SOURCE_DIR) / folder))
        {
            const std::string name = entry.path().filename().string();
            INFO(entry.path().string());
            CHECK(name.find("nvsdk") == std::string::npos);
            CHECK(name.find("nvngx") == std::string::npos);
            std::ifstream file(entry.path());
            for (std::string line; std::getline(file, line);)
                if (line.find("#include") != std::string::npos)
                    CHECK_MESSAGE(line.find("nvsdk") == std::string::npos, line);
        }
}

#ifdef RAY_DLSS_LINUX_PLUGIN_PATH
TEST_CASE("The DLSS plugin for Linux: loads without anything of NVIDIA's, and asks to be installed")
{
    std::string said;
    const std::unique_ptr<DenoiserPlugin> plugin = DenoiserPlugin::Open(RAY_DLSS_LINUX_PLUGIN_PATH, said);
    INFO(said);
    REQUIRE(plugin);
    CHECK(plugin->Name() == "DLSS Ray Reconstruction");
    REQUIRE(plugin->Downloads().size() == 4);
    std::vector<std::string> kept;
    for (const PluginDownload& download : plugin->Downloads())
    {
        CHECK(download.url.rfind("https://github.com/", 0) == 0);
        CHECK(download.sha256.size() == 64);
        for (const std::string& file : download.Kept())
            kept.push_back(file);
    }
    // (NGX's bundle and the linker aren't kept, so no game carries them.)
    CHECK(kept == std::vector<std::string>{ "libnvidia-ngx-dlssd.so.310.9.16", "DLSS-LICENSE.txt", "libray-ngx.so" });
}
#endif

TEST_CASE("Plugin install: in the background, with a status to show")
{
    const fs::path folder = fs::temp_directory_path() / "ray-plugin-install-background";
    fs::remove_all(folder);
    fs::create_directories(folder);
    PluginDownload model;
    model.url = "https://example.invalid/model.bin";
    model.sha256 = Hash("model");
    model.files = { { "", "model.bin" } };
    PluginInstall install;
    CHECK_FALSE(install.Started());
    install.Start({ model }, folder, Stubs());
    CHECK(install.Started());
    for (int i = 0; i < 500 && install.Running(); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    REQUIRE_FALSE(install.Running());
    CHECK(install.Succeeded());
    CHECK(install.Status() == "Installed.");
    CHECK(fs::exists(folder / "model.bin"));
    fs::remove_all(folder);
}

#ifndef _WIN32
TEST_CASE("Plugin install: the system's tools take a named file out of a real zip archive (Linux: bsdtar or unzip)")
{
    // (Made with the system's zip; skipped where there's none, or where neither bsdtar nor unzip is installed.)
    const fs::path folder = fs::temp_directory_path() / "ray-plugin-unzip";
    fs::remove_all(folder);
    fs::create_directories(folder / "in" / "lib");
    fs::create_directories(folder / "out");
    Write(folder / "in" / "lib" / "maker.so", "the maker's library");
    Write(folder / "in" / "lib" / "other.txt", "not asked for");
    const std::string zip = "cd \"" + (folder / "in").string() + "\" && zip -q -r ../maker.zip lib >/dev/null 2>&1";
    if (std::system(zip.c_str()) != 0 ||
        (std::system("command -v bsdtar >/dev/null 2>&1") != 0 && std::system("command -v unzip >/dev/null 2>&1") != 0))
    {
        MESSAGE("no zip, or neither bsdtar nor unzip: skipped");
        return;
    }
    std::string error;
    CHECK(SystemInstallTools().unzip(folder / "maker.zip", { "lib/maker.so" }, folder / "out", error));
    CHECK(error.empty());
    CHECK(fs::exists(folder / "out" / "lib" / "maker.so"));
    CHECK_FALSE(fs::exists(folder / "out" / "lib" / "other.txt"));
    fs::remove_all(folder);
}
#endif
