// RayEngine - a denoiser plugin's contract (docs/plans/denoiser-plugins.md): a library the engine loads at start
// from its `plugins` folder (`.dll` on Windows, `.so` elsewhere), which cleans the path tracer's noisy picture in
// place of the engine's own RayDenoiser, and may enlarge it too. Plain C, so a plugin built with another compiler
// still loads; a version number checked on load.
//
// A plugin exports one function, RayDenoiserPluginGet, which returns its RayDenoiserPlugin: what it is, and the
// functions the engine calls. In order:
//   BeforeDevice   once, before the graphics device is made (some SDKs must start first). Optional.
//   VulkanInstanceExtensions, VulkanDeviceExtensions
//                  Vulkan only, after BeforeDevice and before the instance and device are made: what the plugin needs
//                  turned on. Optional.
//   AfterDevice    once, with the device: whether the plugin can run here. Its Status says why not.
//   RenderSize     the size to render at for an output size and a mode (a plugin that enlarges). Optional.
//   Denoise        each frame it is the chosen denoiser: the frame's images and camera in, the picture out.
//   Shutdown       once, before the device goes. Optional.
// A plugin may need files of its maker's that it doesn't bring (RayDenoiserDownload): until the user installs them,
// none of these is called.
// All on the engine's render thread. The images are the graphics API's own objects (Direct3D 12: ID3D12Resource,
// in the common state; Vulkan: VkImage, layout general), valid for the call; the plugin leaves them in the state
// it found them. The engine makes its command list's state again after Denoise.
//
// Whoever installs a plugin accepts its maker's terms; the engine ships none (the plan, "Why plugins").
// Copyright (c) 2026 RayEngine contributors.
#ifndef RAYENGINE_DENOISER_PLUGIN_H
#define RAYENGINE_DENOISER_PLUGIN_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The contract's version: a plugin made for another is not loaded.
#define RAY_DENOISER_PLUGIN_VERSION 4u   // (4: Install, 2026-12-30; 3: the Vulkan extensions, 2026-12-19)

#define RAY_DENOISER_API_D3D12 1u
#define RAY_DENOISER_API_VULKAN 2u

// How much smaller than the output the frame is rendered (Edit > Graphics Settings > Resolution).
#define RAY_DENOISER_MODE_NATIVE 0u
#define RAY_DENOISER_MODE_QUALITY 1u
#define RAY_DENOISER_MODE_BALANCED 2u
#define RAY_DENOISER_MODE_PERFORMANCE 3u

// What the engine tells a plugin about itself and where it runs.
typedef struct RayDenoiserHost
{
    uint32_t api;            // RAY_DENOISER_API_*
    uint32_t windowed;       // 1: frames are shown in a window; 0: a headless run
    // The graphics device (Direct3D 12: ID3D12Device*; Vulkan: VkDevice), and on Vulkan its VkPhysicalDevice and
    // VkInstance. Null in BeforeDevice.
    void* device;
    void* physicalDevice;
    void* instance;
    // The folder the plugin was loaded from (UTF-8), for the files it keeps beside itself.
    const char* pluginFolder;
    // A line for the engine's log and Console. `level`: 0 information, 1 a warning, 2 an error.
    void (*log)(uint32_t level, const char* message);
    // 1: the user asked for the plugin's own detailed log (--denoiser-log).
    uint32_t verbose;
    // The setting --denoiser-preset gave (0: the plugin's default): which of its trained models, where it has several.
    uint32_t preset;
} RayDenoiserHost;

// One image. Null `resource`: the engine has none this frame.
typedef struct RayDenoiserImage
{
    void* resource;          // ID3D12Resource*, or VkImage
    void* memory;            // Vulkan: VkDeviceMemory
    void* view;              // Vulkan: VkImageView
    uint32_t width, height;
    uint32_t nativeFormat;   // DXGI_FORMAT, or VkFormat
    uint32_t state;          // D3D12_RESOURCE_STATES, or VkImageLayout: the state it is in, and is to be left in
    uint32_t usage;          // Vulkan: VkImageUsageFlags
    uint32_t flags;          // Vulkan: VkImageCreateFlags
} RayDenoiserImage;

// A frame to denoise. Matrices are 16 numbers, row by row, for row vectors (a point times the matrix), without the
// frame's jitter.
typedef struct RayDenoiserFrame
{
    void* commandList;       // ID3D12GraphicsCommandList*, or VkCommandBuffer: recording
    uint32_t frameIndex;     // counts up by one each frame
    uint32_t reset;          // 1: forget history (a cut, a reset, or the plugin wasn't used last frame)
    uint32_t mode;           // RAY_DENOISER_MODE_*: the mode the render size was asked for
    uint32_t renderWidth, renderHeight;   // the inputs' size
    uint32_t outputWidth, outputHeight;   // `output`'s size (larger when the plugin enlarges)

    // Inputs, at the render size.
    RayDenoiserImage color;                 // the noisy picture, all its light, linear
    RayDenoiserImage diffuseAlbedo;         // what the surface reflects diffusely
    RayDenoiserImage specularAlbedo;        // ... and in its shine
    RayDenoiserImage normalRoughness;       // world-space normal, roughness in alpha
    RayDenoiserImage depth;                 // as a depth buffer has it, `nearPlane` to `farPlane`, not inverted
    RayDenoiserImage motion;                // xy: pixels to last frame's position (camera motion included)
    RayDenoiserImage specularHitDistance;   // how far the reflection's ray went
    RayDenoiserImage specularMotion;        // xy: pixels to where what each pixel reflects was last frame
    RayDenoiserImage fogLayer;              // rgb the light fog adds in front, a how much it hides: not to be denoised (the engine puts only smooth light here)
    // The picture, written here.
    RayDenoiserImage output;

    float jitter[2];         // how far this frame's image moved, in pixels
    float cameraPosition[3], cameraRight[3], cameraUp[3], cameraForward[3];
    float verticalFov;       // radians
    float aspect;
    float nearPlane, farPlane;
    float worldToView[16], viewToWorld[16];
    float viewToClip[16], clipToView[16];
    float clipToPrevClip[16], prevClipToClip[16];
} RayDenoiserFrame;

// A file the plugin needs beside itself that it doesn't bring: its maker's, fetched from its maker when the user
// installs the plugin and accepts its maker's terms (the editor's Install button). A plugin with downloads whose
// files aren't all there is "not installed": the engine reads this record, calls none of its functions but Install, and
// shows nothing of it but the offer to install.
#define RAY_DENOISER_FILE_KEPT 0u          // put beside the plugin
#define RAY_DENOISER_FILE_FOR_INSTALL 1u   // the plugin's Install uses it; not kept
#define RAY_DENOISER_FILE_MADE 2u          // not in the download: the plugin's Install makes it, and it is kept (`from` null)
typedef struct RayDenoiserFile
{
    const char* from;        // the path inside the download when it is a zip archive; null: the download itself
    const char* to;          // the file's name beside the plugin
    uint32_t use;            // RAY_DENOISER_FILE_*
} RayDenoiserFile;

typedef struct RayDenoiserDownload
{
    const char* url;         // https
    const char* sha256;      // of the downloaded file, 64 hexadecimal digits: anything else is refused
    uint32_t megabytes;      // about how large, to tell the user
    const RayDenoiserFile* files;
    uint32_t fileCount;
} RayDenoiserDownload;

typedef struct RayDenoiserPlugin
{
    uint32_t version;        // RAY_DENOISER_PLUGIN_VERSION
    // Its name as the Denoiser list shows it, a few words.
    const char* name;
    // What its maker asks to be shown where a game's software is credited (written into a built game's credits
    // file; the editor shows the plugin's name only): lines separated by '\n'. Null: nothing.
    const char* notice;
    // One line for a splash screen where its maker asks for one. Null: nothing.
    const char* splashLine;
    // 1: it enlarges a smaller render to the output size itself (RenderSize says how small).
    uint32_t enlarges;

    // 0: carry on; anything else: the plugin can't run (Status says why) and nothing more of it is called.
    int32_t (*BeforeDevice)(const RayDenoiserHost* host);
    // 1: it can run here. 0: it can't; Status says why.
    int32_t (*AfterDevice)(const RayDenoiserHost* host);
    // One line: that it can run, or why not. Never null.
    const char* (*Status)(void);
    // The size to render at. 0 returned: the engine's own scale for the mode.
    int32_t (*RenderSize)(uint32_t mode, uint32_t outputWidth, uint32_t outputHeight, uint32_t* renderWidth, uint32_t* renderHeight);
    // 1: `frame->output` holds the picture. 0: it failed; the engine shows the noisy picture.
    int32_t (*Denoise)(const RayDenoiserFrame* frame);
    void (*Shutdown)(void);

    // Installing (all optional: null and 0 for a plugin that brings everything it needs).
    // What the user is told before anything is downloaded: what it is, whose it is, what is fetched from where,
    // and that installing accepts its maker's terms. Lines separated by '\n'.
    const char* installPrompt;
    // Where its maker's licence can be read (https).
    const char* licenceUrl;
    const RayDenoiserDownload* downloads;
    uint32_t downloadCount;
    // Who makes the denoiser, as a plain name ("NVIDIA"): the editor's own sentences about the plugin say it
    // ("NVIDIA's licence"). Null: "its maker".
    const char* maker;

    // Vulkan only (both optional: null for none): the instance and device extensions the plugin needs turned on,
    // asked after BeforeDevice and before either is made. Each writes up to `capacity` names into `names` (valid
    // until Shutdown) and returns how many it has; the engine asks with capacity 0 first. Where the driver lacks one,
    // the device is still made: AfterDevice then says the plugin can't run.
    uint32_t (*VulkanInstanceExtensions)(const char** names, uint32_t capacity);
    uint32_t (*VulkanDeviceExtensions)(const char** names, uint32_t capacity);

    // Optional (null: nothing to do): the last step of installing, for a maker's file that can't be used as it is
    // published. `folder` (UTF-8) holds every download's files under their `to` names, each checked; it makes the ones marked
    // RAY_DENOISER_FILE_MADE there. Only then is anything put beside the plugin. Called on a thread of its own, before the
    // plugin is started. 0: done; anything else: it failed, with why in `error` (up to `capacity` bytes).
    int32_t (*Install)(const char* folder, char* error, uint32_t capacity);
} RayDenoiserPlugin;

#if defined(_WIN32)
#define RAY_PLUGIN_EXPORT __declspec(dllexport)
#else
#define RAY_PLUGIN_EXPORT __attribute__((visibility("default")))
#endif

// The one function a plugin exports.
//   RAY_PLUGIN_EXPORT const RayDenoiserPlugin* RayDenoiserPluginGet(void);
typedef const RayDenoiserPlugin* (*RayDenoiserPluginGetFunction)(void);
#define RAY_DENOISER_PLUGIN_GET_NAME "RayDenoiserPluginGet"

#ifdef __cplusplus
}
#endif

#endif // RAYENGINE_DENOISER_PLUGIN_H
