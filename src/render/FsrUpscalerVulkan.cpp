// RayEngine - FSR 3.1's Vulkan side.
// Copyright (c) 2026 RayEngine contributors.

#if defined(RAYENGINE_WITH_FSR) && DONUT_WITH_VULKAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "render/FsrUpscalerVulkan.h"
#include "render/DeviceFeatures.h"

#include <nvrhi/vulkan.h>   // (the Vulkan headers, before AMD's)
#include <ffx_api/vk/ffx_api_vk.h>

#include <string>

namespace ray
{
    static PFN_vkGetDeviceProcAddr g_deviceFunction = nullptr;

    // What AMD's library finds Vulkan's functions with. It asks for some by the name they had as an extension
    // (vkGetBufferMemoryRequirements2KHR) and calls them unchecked; a device where that extension isn't turned on has
    // them only by the name they have in Vulkan itself, as the engine's has: given those.
    static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL DeviceFunction(VkDevice device, const char* name)
    {
        if (const PFN_vkVoidFunction found = g_deviceFunction(device, name))
            return found;
        const std::string plain = name;
        return plain.ends_with("KHR") ? g_deviceFunction(device, plain.substr(0, plain.size() - 3).c_str()) : nullptr;
    }

    std::shared_ptr<ffxApiHeader> FsrVulkanBackend(nvrhi::IDevice* device)
    {
        auto backend = std::make_shared<ffxCreateBackendVKDesc>();
        backend->header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK;
        backend->vkDevice = device->getNativeObject(nvrhi::ObjectTypes::VK_Device);
        backend->vkPhysicalDevice = device->getNativeObject(nvrhi::ObjectTypes::VK_PhysicalDevice);
        g_deviceFunction = reinterpret_cast<PFN_vkGetDeviceProcAddr>(VulkanFunction(device, "vkGetDeviceProcAddr"));
        if (!g_deviceFunction)
            return nullptr;
        backend->vkDeviceProcAddr = &DeviceFunction;
        return { backend, &backend->header };
    }

    FfxApiResource FsrVulkanImage(nvrhi::ITexture* texture, uint32_t state)
    {
        // (Vulkan can't be asked what an image is: told, as nvrhi made it.)
        const nvrhi::TextureDesc& desc = texture->getDesc();
        VkImageCreateInfo info{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = VkFormat(nvrhi::vulkan::convertFormat(desc.format));
        info.extent = { desc.width, desc.height, 1 };
        info.mipLevels = desc.mipLevels;
        info.arrayLayers = desc.arraySize;
        info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | (desc.isUAV ? VK_IMAGE_USAGE_STORAGE_BIT : 0);
        const VkImage image = texture->getNativeObject(nvrhi::ObjectTypes::VK_Image);
        return ffxApiGetResourceVK(reinterpret_cast<void*>(image), ffxApiGetImageResourceDescriptionVK(image, info, 0), state);
    }
}
#endif
