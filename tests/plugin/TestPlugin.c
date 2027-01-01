/* RayEngine tests - a denoiser plugin that does nothing, to load (DenoiserPluginTests): written in C, as the
   contract is. TEST_PLUGIN_VERSION makes a second copy that claims another version of the contract;
   TEST_PLUGIN_DOWNLOADS a third that needs two files of its maker's installed beside it; TEST_PLUGIN_INSTALL a fourth that
   makes one of its files itself as the last step.

   NOTHING HERE IS DOWNLOADED. The addresses below end in "example.invalid", a name reserved (RFC 2606) so that it can
   never lead anywhere, and "maker.dll" and "model.bin" are made-up names: no such files exist. The tests hand the
   installer a stand-in for downloading that writes a few bytes itself (tests/PluginInstallTests.cpp), to check that it
   refuses a wrong hash, a plain http address and so on. What the engine really downloads: README.md, "What this
   downloads". */

#include <rayengine/DenoiserPlugin.h>

#include <stdio.h>

#ifndef TEST_PLUGIN_VERSION
#define TEST_PLUGIN_VERSION RAY_DENOISER_PLUGIN_VERSION
#endif

static int g_started = 0;

static int32_t BeforeDevice(const RayDenoiserHost* host)
{
    g_started = host != 0 && host->api != 0;
    if (host && host->log)
        host->log(0, "test plugin: before the device");
    return 0;
}
static int32_t AfterDevice(const RayDenoiserHost* host) { (void)host; return 0; }
static const char* Status(void) { return g_started ? "Test plugin: no device to run on" : "Test plugin: not started"; }
static int32_t RenderSize(uint32_t mode, uint32_t outputWidth, uint32_t outputHeight, uint32_t* renderWidth, uint32_t* renderHeight)
{
    if (mode != RAY_DENOISER_MODE_PERFORMANCE)
        return 0;   /* (the engine's own scale) */
    *renderWidth = outputWidth / 2;
    *renderHeight = outputHeight / 2;
    return 1;
}
static int32_t Denoise(const RayDenoiserFrame* frame) { (void)frame; return 0; }

/* Vulkan: two made-up extension names a list (the tests read them back; no driver is asked). */
static uint32_t ListNames(const char** names, uint32_t capacity, const char* a, const char* b)
{
    if (names && capacity >= 1)
        names[0] = a;
    if (names && capacity >= 2)
        names[1] = b;
    return 2u;
}
static uint32_t InstanceExtensions(const char** names, uint32_t capacity)
{
    return ListNames(names, capacity, "VK_TEST_instance_one", "VK_TEST_instance_two");
}
static uint32_t DeviceExtensions(const char** names, uint32_t capacity)
{
    return ListNames(names, capacity, "VK_TEST_device_one", "VK_TEST_device_two");
}
static void Shutdown(void) { g_started = 0; }

#ifdef TEST_PLUGIN_DOWNLOADS
static const RayDenoiserFile g_zipFiles[] = { { "bin/x64/maker.dll", "maker.dll", RAY_DENOISER_FILE_KEPT }, { "licence.txt", "Maker-LICENSE.txt", RAY_DENOISER_FILE_KEPT } };
static const RayDenoiserFile g_plainFiles[] = { { 0, "model.bin", RAY_DENOISER_FILE_KEPT } };
/* (The hashes: of the bytes the tests' stand-in for downloading writes, "archive" and "model".) */
static const RayDenoiserDownload g_downloads[] = {
    { "https://example.invalid/maker-sdk.zip", "5fb5b8c1f8d1c5c8a3a7a2e0c9d3b8c7f0a6f2f4d0b8e1c2a3b4c5d6e7f80910", 12u, g_zipFiles, 2u },
    { "https://example.invalid/model.bin", "0000000000000000000000000000000000000000000000000000000000000000", 3u, g_plainFiles, 1u },
};
#endif

#ifdef TEST_PLUGIN_INSTALL
static const RayDenoiserFile g_partFiles[] = { { 0, "part.bin", RAY_DENOISER_FILE_FOR_INSTALL }, { 0, "whole.bin", RAY_DENOISER_FILE_MADE } };
static const RayDenoiserDownload g_downloads[] = {
    { "https://example.invalid/part.bin", "0000000000000000000000000000000000000000000000000000000000000000", 3u, g_partFiles, 2u },
};
/* The last step: whole.bin is part.bin with "whole: " before it. */
static int32_t Install(const char* folder, char* error, uint32_t capacity)
{
    char path[1024], text[64] = { 0 };
    FILE* file;
    snprintf(path, sizeof(path), "%s/part.bin", folder);
    file = fopen(path, "rb");
    if (!file)
    {
        snprintf(error, capacity, "no part.bin");
        return 1;
    }
    if (fread(text, 1, sizeof(text) - 1, file) == 0)
        text[0] = 0;
    fclose(file);
    snprintf(path, sizeof(path), "%s/whole.bin", folder);
    file = fopen(path, "wb");
    if (!file)
        return 1;
    fprintf(file, "whole: %s", text);
    fclose(file);
    return 0;
}
#endif

static const RayDenoiserPlugin g_plugin = {
    TEST_PLUGIN_VERSION, "Test Denoiser", "Test Denoiser\xE2\x84\xA2\nThis software uses a denoiser made for the tests.",
    "Made with Test Denoiser", 1u, BeforeDevice, AfterDevice, Status, RenderSize, Denoise, Shutdown,
#ifdef TEST_PLUGIN_DOWNLOADS
    "Test Denoiser is its maker's software.\n\nInstalling it accepts its maker's terms.", "https://example.invalid/licence", g_downloads, 2u, "Test Maker",
#elif defined(TEST_PLUGIN_INSTALL)
    0, 0, g_downloads, 1u, 0,
#else
    0, 0, 0, 0u, 0,
#endif
    InstanceExtensions, DeviceExtensions,
#ifdef TEST_PLUGIN_INSTALL
    Install
#else
    0
#endif
};

RAY_PLUGIN_EXPORT const RayDenoiserPlugin* RayDenoiserPluginGet(void)
{
    return &g_plugin;
}
