// RayEngine - a denoiser plugin, loaded (include/rayengine/DenoiserPlugin.h; docs/plans/denoiser-plugins.md): the
// library found in the `plugins` folder beside the program, its contract's version checked, and each of its
// functions called with the engine's own types made into the contract's plain ones (the images as the graphics
// API's objects, the camera as matrices). The engine holds no vendor's denoiser itself: DLSS Ray Reconstruction is
// one such plugin (plugins/dlss), installed by whoever accepts its maker's terms.
//
// One plugin at most is loaded (the first that loads, by file name): the Denoiser list shows it beside RayDenoiser.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "render/DlssMath.h"

#include <rayengine/DenoiserPlugin.h>
#include <nvrhi/nvrhi.h>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ray
{
    // The camera and the jitter as the contract's frame holds them (its matrices from MakeDlssMatrices): apart, so
    // it can be tested without a graphics device.
    void FillDenoiserCamera(RayDenoiserFrame& frame, const DlssCamera& camera, const DlssCamera& previous, donut::math::float2 jitter);

    // A file of its maker's a plugin needs beside itself, and where it comes from (RayDenoiserDownload).
    struct PluginDownload
    {
        std::string url;
        std::string sha256;
        uint32_t megabytes = 0;
        // { the path inside the download when it is a zip archive (empty: the download itself), its name beside the plugin }
        std::vector<std::pair<std::string, std::string>> files;
        std::vector<std::pair<std::string, std::string>> forInstall;   // the same, for the plugin's Install only: not kept
        std::vector<std::string> made;                                 // what its Install makes, kept beside the plugin
        // Every file of this download's that is beside an installed plugin.
        [[nodiscard]] std::vector<std::string> Kept() const;
    };
    // The plugin's own last step (RayDenoiserPlugin::Install): makes files in `folder` from the ones there. False, and why.
    using PluginInstallStep = std::function<bool(const std::filesystem::path& folder, std::string& error)>;

    class DenoiserPlugin
    {
    public:
        // The library at `path`, if it is a plugin of this contract's version. Null, and `said` why, otherwise.
        static std::unique_ptr<DenoiserPlugin> Open(const std::filesystem::path& path, std::string& said);
        // The plugin libraries in a folder (files named `...Plugin.dll` on Windows, `...Plugin.dylib` on a Mac, `...Plugin.so` elsewhere), by name.
        static std::vector<std::filesystem::path> Find(const std::filesystem::path& folder);
        virtual ~DenoiserPlugin();
        // Part of the engine, not a library someone installed: the Mac's MetalFX (render/mac/MetalFx.h), which answers the
        // virtual functions here itself.
        [[nodiscard]] virtual bool BuiltIn() const { return false; }

        // Before the graphics device is made. `windowed`: frames are shown in a window. `verbose`: its own log
        // asked for. `preset`: which of its models (0: its default). False: it can't run (Status).
        bool BeforeDevice(nvrhi::GraphicsAPI api, bool windowed, bool verbose, uint32_t preset);
        // Vulkan: the instance and device extensions it asks for, after BeforeDevice (empty: none, or not started).
        void VulkanExtensions(std::vector<std::string>& instance, std::vector<std::string>& device) const;
        // With the device: asks it whether it can run here. Once.
        virtual void AfterDevice(nvrhi::IDevice* device);

        [[nodiscard]] bool Available() const { return m_available; }
        [[nodiscard]] const std::string& Status() const { return m_status; }
        [[nodiscard]] const std::string& Name() const { return m_name; }
        // What its maker asks to be shown in credits, a line each; and on a splash screen (empty: nothing).
        [[nodiscard]] const std::vector<std::string>& Notice() const { return m_notice; }
        [[nodiscard]] const std::string& SplashLine() const { return m_splashLine; }
        // Installing: its maker's files it needs beside itself, what the user is told first, where the licence is.
        [[nodiscard]] const std::vector<PluginDownload>& Downloads() const { return m_downloads; }
        [[nodiscard]] const std::vector<std::string>& InstallPrompt() const { return m_installPrompt; }
        [[nodiscard]] const std::string& LicenceUrl() const { return m_licenceUrl; }
        // Its own last step, empty where it has none. (Asked for, the library stays loaded until the program ends: the step runs on
        // a thread that may outlive this.)
        [[nodiscard]] PluginInstallStep InstallStep();
        [[nodiscard]] const std::filesystem::path& Folder() const { return m_folderPath; }
        // Who makes it, for the editor's sentences: "NVIDIA's", or "its maker's" where the plugin names none.
        [[nodiscard]] const std::string& MakersPossessive() const { return m_makers; }
        // Some of those files aren't there: nothing of the plugin is called or shown but the offer to install.
        [[nodiscard]] bool NeedsInstall() const;
        [[nodiscard]] virtual bool Enlarges() const { return m_plugin && m_plugin->enlarges != 0; }

        // The size to render at for an output size in a mode: the plugin's own when it gives one, else the
        // engine's scale (DlssMath). Native is the output size.
        [[nodiscard]] donut::math::uint2 RenderSize(QualityResolution mode, uint32_t outputWidth, uint32_t outputHeight);

        // What it denoises from (at the render size) and into (`output`, at the output size). LightingPass makes them.
        struct Images
        {
            nvrhi::ITexture* color = nullptr;               // the noisy light, all of it
            nvrhi::ITexture* diffuseAlbedo = nullptr;
            nvrhi::ITexture* specularAlbedo = nullptr;
            nvrhi::ITexture* normalRoughness = nullptr;     // world-space normal, roughness in alpha
            nvrhi::ITexture* depth = nullptr;               // hardware depth (DenoiserParameters.h)
            nvrhi::ITexture* specularHitDistance = nullptr;
            nvrhi::ITexture* motionVectors = nullptr;       // pixels to last frame's position
            nvrhi::ITexture* output = nullptr;
            nvrhi::ITexture* fogLayer = nullptr;            // rgb added light, a 1 - transmittance; none: no fog
            nvrhi::ITexture* specularMotionVectors = nullptr;
        };

        // Records the plugin's work into the command list. `jitter`: how far this frame's image moved, in pixels.
        // `reset`: forget history. False: it failed (said once in the log).
        virtual bool Denoise(nvrhi::ICommandList* commandList, const Images& images, const DlssCamera& camera, const DlssCamera& previous,
            donut::math::float2 jitter, bool reset, uint32_t frameIndex);

    protected:
        DenoiserPlugin() = default;
        std::string m_makers = "its maker's";
        std::string m_name;
        std::string m_status;
        bool m_available = false;

    private:
        void* m_library = nullptr;
        const RayDenoiserPlugin* m_plugin = nullptr;
        std::string m_folder;
        std::filesystem::path m_folderPath;
        std::vector<PluginDownload> m_downloads;
        std::vector<std::string> m_installPrompt;
        std::string m_licenceUrl;
        std::vector<std::string> m_notice;
        std::string m_splashLine;
        bool m_started = false;       // BeforeDevice went well
        bool m_everStarted = false;   // BeforeDevice was called, or its Install may be: the library is never unloaded
        bool m_windowed = false;
        bool m_verbose = false;
        uint32_t m_preset = 0;
        nvrhi::GraphicsAPI m_api = nvrhi::GraphicsAPI::D3D12;
        QualityResolution m_mode = QualityResolution::Native;   // the mode of the last RenderSize (Denoise tells the plugin)
        QualityResolution m_askedMode = QualityResolution::Count;
        donut::math::uint2 m_askedOutput = donut::math::uint2(0u), m_answer = donut::math::uint2(0u);
        bool m_failureSaid = false;
    };

    // The process's one plugin: found and started before the graphics device is made (main), asked by the viewer.
    // `folder`: where plugins are (the program's `plugins` folder). Says in the log what it found. On a Mac, the built-in MetalFX
    // instead: no plugins there.
    void StartDenoiserPlugin(const std::filesystem::path& folder, nvrhi::GraphicsAPI api, bool windowed, bool verbose, uint32_t preset);
    [[nodiscard]] DenoiserPlugin* LoadedDenoiserPlugin();
    // Vulkan: the extensions the started plugin asks for, added to what the device asks of the driver where it has them
    // (optional: a device without them is still made, and the plugin says it can't run). Nothing on DirectX 12.
    void AddDenoiserPluginVulkanExtensions(std::vector<std::string>& optionalInstance, std::vector<std::string>& optionalDevice);
    // A plugin found there whose maker's files aren't installed yet: never started, offered by the editor (Install).
    [[nodiscard]] DenoiserPlugin* OfferedDenoiserPlugin();
    // Before the device goes.
    void StopDenoiserPlugin();
    // At the very end of the program, after everything of the engine's own has closed: where a plugin ran, the
    // process ends here, at once, without the exit code of the libraries still loaded being run. NVIDIA's DLSS
    // library faults in its own exit code on some machines however orderly the shutdown before it (the author's laptop,
    // 2026-12-08: three attempts at an orderly end, the same crash); nothing of ours is left to do by then, so
    // nothing is lost. Returns where no plugin ran, or where the system has no such call. Flushes output first.
    void EndProcessAfterDenoiserPlugin(int exitCode);
    // Uninstalling: a plugin's maker's files can't be deleted while they are in use, so the editor leaves a note in
    // the plugins folder and they are removed at the next start, before anything is loaded (StartDenoiserPlugin).
    // The plugin itself stays, offered for installing again.
    void RequestPluginUninstall(const std::filesystem::path& folder, bool uninstall);
    [[nodiscard]] bool PluginUninstallRequested(const std::filesystem::path& folder);
    // What the next start does with the note: the plugin's downloaded files and the note removed. True: it did.
    bool ApplyPluginUninstall(const DenoiserPlugin& plugin);
    // Whether a program's `plugins` folder holds a plugin with everything it needs (File > Build Game copies the
    // folder into a game only then).
    [[nodiscard]] bool DenoiserPluginInstalled(const std::filesystem::path& folder);
    // The notice of the plugin installed in a program's `plugins` folder (the loaded one's, or read from its file
    // when none is loaded: a game built without a graphics device). Empty: none installed.
    [[nodiscard]] std::vector<std::string> InstalledDenoiserPluginNotice(const std::filesystem::path& folder);
}
