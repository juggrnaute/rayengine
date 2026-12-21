// RayEngine - FSR 3.1's library for Linux: AMD ships none, so it is built from AMD's source (the FidelityFX SDK v1.1.4,
// downloaded when the build is set up: cmake/FsrLinux.cmake). This file is what takes the place of the parts that are
// Windows' or not needed: the library's functions (AMD's ffx_api.cpp and ffx_provider.cpp also choose among FSR 2, frame
// generation and what a driver offers), the compiled shaders, and finding Vulkan.
// The functions are AMD's API, so the engine calls this library as it calls AMD's own on Windows (render/FsrUpscaler).
// Copyright (c) 2026 RayEngine contributors.

#include "backends.h"
#include "ffx_provider_fsr3upscale.h"

#include <FidelityFX/host/ffx_interface.h>
#include <dlfcn.h>

// The shaders (tools/fsr/pack_shaders.py), as they are in the file.
asm(".section .rodata\n"
    ".balign 16\n"
    ".global ray_fsr_shaders\n"
    ".hidden ray_fsr_shaders\n"
    "ray_fsr_shaders:\n"
    ".incbin \"" RAY_FSR_SHADERS "\"\n"
    ".previous\n");

#define RAY_EXPORT extern "C" __attribute__((visibility("default")))

static const ffxProvider& Upscaler() { return ffxProvider_FSR3Upscale::Instance; }

RAY_EXPORT ffxReturnCode_t ffxCreateContext(ffxContext* context, ffxCreateContextDescHeader* desc, const ffxAllocationCallbacks* memory)
{
    VERIFY(context && desc, FFX_API_RETURN_ERROR_PARAMETER);
    *context = nullptr;
    VERIFY(Upscaler().CanProvide(desc->type), FFX_API_RETURN_NO_PROVIDER);
    Allocator allocator{ memory };
    return Upscaler().CreateContext(context, desc, allocator);
}

RAY_EXPORT ffxReturnCode_t ffxDestroyContext(ffxContext* context, const ffxAllocationCallbacks* memory)
{
    Allocator allocator{ memory };
    return Upscaler().DestroyContext(context, allocator);
}

RAY_EXPORT ffxReturnCode_t ffxConfigure(ffxContext* context, const ffxConfigureDescHeader* desc)
{
    return Upscaler().Configure(context, desc);
}

RAY_EXPORT ffxReturnCode_t ffxQuery(ffxContext* context, ffxQueryDescHeader* desc)
{
    VERIFY(desc, FFX_API_RETURN_ERROR_PARAMETER);
    return Upscaler().Query(context, desc);
}

RAY_EXPORT ffxReturnCode_t ffxDispatch(ffxContext* context, const ffxDispatchDescHeader* desc)
{
    return Upscaler().Dispatch(context, desc);
}

// Frame generation's, named by the Vulkan side's table of functions: not built, never called.
extern "C" FfxErrorCode ffxSetFrameGenerationConfigToSwapchainVK(FfxFrameGenerationConfig const*) { return FFX_ERROR_INVALID_ARGUMENT; }

// The few Vulkan functions AMD's code calls by name (the rest it asks the device for): from the Vulkan loader the engine has
// open already, so building this needs no Vulkan library installed.
template <class Function>
static Function FromLoader(const char* name)
{
    static void* const loader = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    return loader ? reinterpret_cast<Function>(dlsym(loader, name)) : nullptr;
}
#define RAY_FROM_LOADER(name) static const PFN_##name function = FromLoader<PFN_##name>(#name)

extern "C"
{
VKAPI_ATTR VkResult VKAPI_CALL vkCreateBuffer(VkDevice device, const VkBufferCreateInfo* info, const VkAllocationCallbacks* memory, VkBuffer* buffer)
{
    RAY_FROM_LOADER(vkCreateBuffer);
    return function(device, info, memory, buffer);
}
VKAPI_ATTR VkResult VKAPI_CALL vkEnumerateDeviceExtensionProperties(VkPhysicalDevice device, const char* layer, uint32_t* count, VkExtensionProperties* properties)
{
    RAY_FROM_LOADER(vkEnumerateDeviceExtensionProperties);
    return function(device, layer, count, properties);
}
VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vkGetDeviceProcAddr(VkDevice device, const char* name)
{
    RAY_FROM_LOADER(vkGetDeviceProcAddr);
    return function(device, name);
}
VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceFeatures(VkPhysicalDevice device, VkPhysicalDeviceFeatures* features)
{
    RAY_FROM_LOADER(vkGetPhysicalDeviceFeatures);
    function(device, features);
}
VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceFeatures2(VkPhysicalDevice device, VkPhysicalDeviceFeatures2* features)
{
    RAY_FROM_LOADER(vkGetPhysicalDeviceFeatures2);
    function(device, features);
}
VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceMemoryProperties(VkPhysicalDevice device, VkPhysicalDeviceMemoryProperties* properties)
{
    RAY_FROM_LOADER(vkGetPhysicalDeviceMemoryProperties);
    function(device, properties);
}
VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceProperties(VkPhysicalDevice device, VkPhysicalDeviceProperties* properties)
{
    RAY_FROM_LOADER(vkGetPhysicalDeviceProperties);
    function(device, properties);
}
VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceProperties2(VkPhysicalDevice device, VkPhysicalDeviceProperties2* properties)
{
    RAY_FROM_LOADER(vkGetPhysicalDeviceProperties2);
    function(device, properties);
}
}
