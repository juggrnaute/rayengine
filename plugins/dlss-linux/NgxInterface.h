// RayEngine's DLSS plugin for Linux - how to call NVIDIA's NGX library (what DLSS runs through): the names of the functions it
// exports, the numbers it takes and the order its records' fields stand in. Written for this plugin, and only what this plugin uses:
// no file of NVIDIA's is included here or anywhere in the plugin, and there is no code of NVIDIA's. The facts are from NVIDIA's
// published SDK and programming guides (DLSS 310.9.16); the author allowed reading those for this plugin alone (2026-12-30).
// The functions are looked up by name in the library that Install makes on the user's computer (DlssLinuxPlugin.cpp).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <vulkan/vulkan.h>

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace ngx
{
    // What a call answers: a failure has these top twelve bits.
    using Result = uint32_t;
    constexpr bool Failed(Result result) { return (result & 0xFFF00000u) == 0xBAD00000u; }

    constexpr uint32_t kSdkVersion = 0x15;           // the interface's version, which starting it asks for
    constexpr uint32_t kRayReconstruction = 13;      // which of NGX's features
    constexpr uint32_t kCustomEngine = 0;

    // Never looked into: NGX makes them and takes them back.
    struct Parameters;
    struct Feature;

    // The modes, by NGX's numbers.
    enum Quality : int { kPerformance = 0, kBalanced = 1, kQuality = 2, kNative = 5 };

    // What an instance is told of the images when it is made (added together).
    enum CreateFlags : int { kLinearLight = 1, kMotionAtRenderSize = 2 };

    // An image, as NGX takes one.
    struct Image
    {
        VkImageView view;
        VkImage image;
        VkImageSubresourceRange range;
        VkFormat format;
        uint32_t width, height;
        uint32_t kind;      // 0: an image (1 would be a buffer)
        bool written;
    };
    static_assert(sizeof(Image) == 56 && offsetof(Image, kind) == 48);

    // Where NGX looks for DLSS's library, and where its messages go.
    struct Setup
    {
        const wchar_t* const* folders;
        uint32_t folderCount;
        void* internal;     // null
        void (*log)(const char* message, int level, int feature);
        int logLevel;       // 0 off, 1 on, 2 everything
        bool onlyOurLog;    // no log files of its own
    };
    static_assert(sizeof(Setup) == 40);

    // The parameters' names.
    namespace name
    {
        constexpr const char* kAvailable = "SuperSamplingDenoising.Available";
        constexpr const char* kWhyNot = "SuperSamplingDenoising.FeatureInitResult";
        constexpr const char* kBestSize = "DLSSDOptimalSettingsCallback";
        // Making an instance.
        constexpr const char* kWidth = "Width";
        constexpr const char* kHeight = "Height";
        constexpr const char* kOutputWidth = "OutWidth";
        constexpr const char* kOutputHeight = "OutHeight";
        constexpr const char* kMode = "PerfQualityValue";
        constexpr const char* kFlags = "DLSS.Feature.Create.Flags";
        constexpr const char* kDenoise = "DLSS.Denoise.Mode";              // 1
        constexpr const char* kRoughnessPacked = "DLSS.Roughness.Mode";    // 1: in the normal's alpha
        constexpr const char* kHardwareDepth = "DLSS.Use.HW.Depth";        // 1
        constexpr const char* kPartOfOutput = "DLSS.Enable.Output.Subrects";
        constexpr const char* kCreatedOn = "CreationNodeMask";
        constexpr const char* kSeenBy = "VisibilityNodeMask";
        constexpr const char* kModels[] = { "RayReconstruction.Hint.Render.Preset.DLAA", "RayReconstruction.Hint.Render.Preset.Quality",
            "RayReconstruction.Hint.Render.Preset.Balanced", "RayReconstruction.Hint.Render.Preset.Performance" };
        // A frame.
        constexpr const char* kColor = "Color";
        constexpr const char* kOutput = "Output";
        constexpr const char* kDepth = "Depth";
        constexpr const char* kMotion = "MotionVectors";
        constexpr const char* kDiffuseAlbedo = "DLSS.Input.DiffuseAlbedo";
        constexpr const char* kSpecularAlbedo = "DLSS.Input.SpecularAlbedo";
        constexpr const char* kNormals = "GBuffer.Normals";
        constexpr const char* kRoughness = "GBuffer.Roughness";
        constexpr const char* kReflectionMotion = "GBuffer.SpecularMvec";
        constexpr const char* kReflectionDistance = "DLSSD.SpecularHitDistance";
        constexpr const char* kLayerInFront = "DLSS.TransparencyLayer";
        constexpr const char* kWorldToView = "WorldToViewMatrix";
        constexpr const char* kViewToClip = "ViewToClipMatrix";
        constexpr const char* kJitterX = "Jitter.Offset.X";
        constexpr const char* kJitterY = "Jitter.Offset.Y";
        constexpr const char* kMotionScaleX = "MV.Scale.X";
        constexpr const char* kMotionScaleY = "MV.Scale.Y";
        constexpr const char* kReset = "Reset";
        constexpr const char* kRenderWidth = "DLSS.Render.Subrect.Dimensions.Width";
        constexpr const char* kRenderHeight = "DLSS.Render.Subrect.Dimensions.Height";
        constexpr const char* kPreExposure = "DLSS.Pre.Exposure";
        constexpr const char* kExposureScale = "DLSS.Exposure.Scale";
    }

    // The library's functions, found by name.
    struct Functions
    {
        Result (*RequiredExtensions)(unsigned int* instanceCount, const char*** instance, unsigned int* deviceCount, const char*** device);
        Result (*Init)(const char* project, uint32_t engine, const char* engineVersion, const wchar_t* dataFolder, VkInstance, VkPhysicalDevice,
            VkDevice, PFN_vkGetInstanceProcAddr, PFN_vkGetDeviceProcAddr, const Setup*, uint32_t sdkVersion);
        Result (*Shutdown)(VkDevice);
        Result (*GetCapabilities)(Parameters**);
        Result (*DestroyParameters)(Parameters*);
        Result (*CreateFeature)(VkDevice, VkCommandBuffer, uint32_t feature, Parameters*, Feature**);
        Result (*EvaluateFeature)(VkCommandBuffer, const Feature*, const Parameters*, void* progress);
        Result (*ReleaseFeature)(Feature*);
        void (*SetUint)(Parameters*, const char* name, unsigned int);
        void (*SetInt)(Parameters*, const char* name, int);
        void (*SetFloat)(Parameters*, const char* name, float);
        void (*SetPointer)(Parameters*, const char* name, void*);
        Result (*GetUint)(Parameters*, const char* name, unsigned int*);
        Result (*GetInt)(Parameters*, const char* name, int*);
        Result (*GetPointer)(Parameters*, const char* name, void**);
        const wchar_t* (*Describe)(Result);

        // `find(name)`: the function's address. The first name missing, or null: all there.
        template <typename Find>
        const char* Load(Find&& find)
        {
            const char* missing = nullptr;
            const auto take = [&](auto& into, const char* name) {
                into = reinterpret_cast<std::remove_reference_t<decltype(into)>>(find(name));
                if (!into && !missing)
                    missing = name;
            };
            take(RequiredExtensions, "NVSDK_NGX_VULKAN_RequiredExtensions");
            take(Init, "NVSDK_NGX_VULKAN_Init_with_ProjectID");
            take(Shutdown, "NVSDK_NGX_VULKAN_Shutdown1");
            take(GetCapabilities, "NVSDK_NGX_VULKAN_GetCapabilityParameters");
            take(DestroyParameters, "NVSDK_NGX_VULKAN_DestroyParameters");
            take(CreateFeature, "NVSDK_NGX_VULKAN_CreateFeature1");
            take(EvaluateFeature, "NVSDK_NGX_VULKAN_EvaluateFeature_C");
            take(ReleaseFeature, "NVSDK_NGX_VULKAN_ReleaseFeature");
            take(SetUint, "NVSDK_NGX_Parameter_SetUI");
            take(SetInt, "NVSDK_NGX_Parameter_SetI");
            take(SetFloat, "NVSDK_NGX_Parameter_SetF");
            take(SetPointer, "NVSDK_NGX_Parameter_SetVoidPointer");
            take(GetUint, "NVSDK_NGX_Parameter_GetUI");
            take(GetInt, "NVSDK_NGX_Parameter_GetI");
            take(GetPointer, "NVSDK_NGX_Parameter_GetVoidPointer");
            take(Describe, "GetNGXResultAsString");
            return missing;
        }
    };
}
