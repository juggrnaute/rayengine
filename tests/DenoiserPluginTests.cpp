// RayEngine tests - denoiser plugins (render/DenoiserPlugin.h, include/rayengine/DenoiserPlugin.h): finding and
// loading one, the contract's version, its notice into the credits, the camera it is handed. No graphics device.
// Copyright (c) 2026 RayEngine contributors.

#include "render/DenoiserPlugin.h"
#include "project/LicenseReport.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>

using namespace ray;
namespace fs = std::filesystem;

TEST_CASE("Denoiser plugin: a library of the contract's version loads, with its name, notice and splash line")
{
    std::string said;
    std::unique_ptr<DenoiserPlugin> plugin = DenoiserPlugin::Open(RAY_TEST_PLUGIN_PATH, said);
    INFO(said);
    REQUIRE(plugin);
    CHECK(plugin->Name() == "Test Denoiser");
    REQUIRE(plugin->Notice().size() == 2);   // (a line each)
    CHECK(plugin->Notice()[0] == "Test Denoiser\xE2\x84\xA2");
    CHECK(plugin->SplashLine() == "Made with Test Denoiser");
    CHECK(plugin->Enlarges());
    CHECK_FALSE(plugin->Available());   // (not before it has seen a device)

    // Its own render size where it gives one, the engine's scale where it doesn't; Native is the output's.
    CHECK(plugin->BeforeDevice(nvrhi::GraphicsAPI::D3D12, true, false, 0));
    const auto performance = plugin->RenderSize(QualityResolution::Performance, 1920, 1080);
    CHECK(performance.x == 960);
    CHECK(performance.y == 540);
    const auto quality = plugin->RenderSize(QualityResolution::Quality, 1920, 1080);
    CHECK(quality.x == ScaledRenderSize(QualityResolution::Quality, 1920, 1080).x);
    const auto native = plugin->RenderSize(QualityResolution::Native, 1920, 1080);
    CHECK(native.x == 1920);
    CHECK(native.y == 1080);
    CHECK(plugin->Status().find("Test plugin") != std::string::npos);
}

TEST_CASE("Denoiser plugin: another version of the contract, or a library that isn't a plugin, is refused with a reason")
{
    std::string said;
    CHECK_FALSE(DenoiserPlugin::Open(RAY_TEST_PLUGIN_OLD_PATH, said));
    CHECK(said.find("version") != std::string::npos);
    said.clear();
    CHECK_FALSE(DenoiserPlugin::Open(RAY_TEST_CODE_PATH, said));   // (a project's code: no plugin function)
    CHECK_FALSE(said.empty());
    said.clear();
    CHECK_FALSE(DenoiserPlugin::Open(fs::temp_directory_path() / "ray-no-such-Plugin.dll", said));
    CHECK_FALSE(said.empty());
}

TEST_CASE("Denoiser plugin: only files named ...Plugin are tried, in name order; no folder is no plugins")
{
    const fs::path folder = fs::temp_directory_path() / "ray-plugin-find";
    fs::remove_all(folder);
    CHECK(DenoiserPlugin::Find(folder).empty());
    fs::create_directories(folder);
    const std::string extension = fs::path(RAY_TEST_PLUGIN_PATH).extension().string();
    for (const char* name : { "ZebraPlugin", "AlphaPlugin", "vendor_library", "Plugin" })
        std::ofstream(folder / (std::string(name) + extension)) << "x";
    std::ofstream(folder / "NotesPlugin.txt") << "x";
    const std::vector<fs::path> found = DenoiserPlugin::Find(folder);
    REQUIRE(found.size() == 2);   // (its maker's own libraries beside it aren't tried)
    CHECK(found[0].stem() == "AlphaPlugin");
    CHECK(found[1].stem() == "ZebraPlugin");
    fs::remove_all(folder);
}

TEST_CASE("Denoiser plugin: its notice goes into a game's credits in its maker's words; none without one")
{
    std::string said;
    std::unique_ptr<DenoiserPlugin> plugin = DenoiserPlugin::Open(RAY_TEST_PLUGIN_PATH, said);
    REQUIRE(plugin);
    CreditsOptions with;
    with.pluginNotice = plugin->Notice();
    const std::string credits = CreditsText("Hollow Vale", {}, with);
    CHECK(credits.find("This software uses a denoiser made for the tests.") != std::string::npos);
    const std::string plain = CreditsText("Hollow Vale", {}, {});
    CHECK(plain.find("Denoiser plugin") == std::string::npos);
    CHECK(plain.find("NVIDIA") == std::string::npos);   // (nothing of NVIDIA's is in the engine)
}

TEST_CASE("Denoiser plugin: the frame's camera is the engine's, its matrices each other's inverses")
{
    DlssCamera camera;
    camera.position = { 1.f, 2.f, 3.f };
    camera.tanHalfFovY = 0.5f;
    camera.aspect = 16.f / 9.f;
    DlssCamera previous = camera;
    previous.position = { 0.f, 2.f, 3.f };
    RayDenoiserFrame frame = {};
    FillDenoiserCamera(frame, camera, previous, { 0.25f, -0.125f });
    CHECK(frame.jitter[0] == doctest::Approx(0.25f));
    CHECK(frame.jitter[1] == doctest::Approx(-0.125f));
    CHECK(frame.cameraPosition[0] == doctest::Approx(1.f));
    CHECK(frame.cameraForward[2] == doctest::Approx(1.f));
    CHECK(frame.aspect == doctest::Approx(16.f / 9.f));
    CHECK(frame.verticalFov == doctest::Approx(2.f * std::atan(0.5f)));
    CHECK(frame.farPlane > frame.nearPlane);
    // worldToView times viewToWorld is the identity (whichever way the 16 floats are laid out).
    for (int row = 0; row < 4; ++row)
        for (int column = 0; column < 4; ++column)
        {
            float sum = 0.f;
            for (int k = 0; k < 4; ++k)
                sum += frame.worldToView[row * 4 + k] * frame.viewToWorld[k * 4 + column];
            CHECK(sum == doctest::Approx(row == column ? 1.f : 0.f).epsilon(1e-4));
        }
    // The camera moved: this frame's clip space doesn't map onto last frame's unchanged.
    bool identity = true;
    for (int i = 0; i < 16; ++i)
        identity = identity && std::abs(frame.clipToPrevClip[i] - (i % 5 == 0 ? 1.f : 0.f)) < 1e-6f;
    CHECK_FALSE(identity);
}

TEST_CASE("Denoiser plugin: on Vulkan, the extensions it asks for once started; none on DirectX 12")
{
    std::string said;
    std::unique_ptr<DenoiserPlugin> plugin = DenoiserPlugin::Open(RAY_TEST_PLUGIN_PATH, said);
    REQUIRE(plugin);
    std::vector<std::string> instance, device;
    plugin->VulkanExtensions(instance, device);
    CHECK(instance.empty());   // (not started yet)
    REQUIRE(plugin->BeforeDevice(nvrhi::GraphicsAPI::D3D12, true, false, 0));
    plugin->VulkanExtensions(instance, device);
    CHECK(instance.empty());   // (DirectX 12: nothing to ask for)
    REQUIRE(plugin->BeforeDevice(nvrhi::GraphicsAPI::VULKAN, true, false, 0));
    device.push_back("VK_TEST_device_one");   // (one already asked for isn't added twice)
    plugin->VulkanExtensions(instance, device);
    CHECK(instance == std::vector<std::string>{ "VK_TEST_instance_one", "VK_TEST_instance_two" });
    CHECK(device == std::vector<std::string>{ "VK_TEST_device_one", "VK_TEST_device_two" });
}
