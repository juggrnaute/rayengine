// RayEngine - the Mac's denoiser (MetalFx.h). Written from Apple's headers and its two talks on it (WWDC25 211, WWDC26 359).
// Copyright (c) 2026 RayEngine contributors.

#include "render/mac/MetalFx.h"

#include "render/mac/NriBackend.h"

#include <donut/core/log.h>

#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>

#include <cstring>

using namespace donut::math;

namespace ray::mac
{
namespace
{
id<MTLTexture> Native(nvrhi::ITexture* texture)
{
    return texture ? (__bridge id<MTLTexture>)texture->getNativeObject(kMetalTexture).pointer : nil;
}

// Both are for vectors on the opposite side of the matrix and stored the other way about: the same 16 numbers in a row.
simd_float4x4 ToSimd(const float4x4& matrix)
{
    simd_float4x4 result;
    static_assert(sizeof(result) == sizeof(matrix));
    std::memcpy(&result, &matrix, sizeof(result));
    return result;
}

// Its classic Metal version. The Metal 4 one stops the program in macOS 26.5.1 ("Incompatible shape for parameter at index
// 0") at nearly every size: of 12 tried, only 960x540 to 1920x1080 recorded (2026-12-21).
class API_AVAILABLE(macos(26.0)) MetalFx final : public DenoiserPlugin
{
public:
    MetalFx()
    {
        m_name = "MetalFX";
        m_makers = "Apple's";
        m_status = "MetalFX: not started";
    }

    bool BuiltIn() const override { return true; }
    bool Enlarges() const override { return true; }

    void AfterDevice(nvrhi::IDevice* device) override
    {
        m_available = false;
        m_device = device ? (__bridge id<MTLDevice>)device->getNativeObject(kMetalDevice).pointer : nil;
        if (!m_device)
        {
            m_status = "MetalFX can't run: there is no graphics device";
            return;
        }
        if (![MTLFXTemporalDenoisedScalerDescriptor supportsDevice:m_device])
        {
            m_status = "MetalFX can't run: this Mac's graphics chip doesn't support its denoiser";
            return;
        }
        m_available = true;
        m_status = "MetalFX: ready";
    }

    bool Denoise(nvrhi::ICommandList* commandList, const Images& images, const DlssCamera& camera, const DlssCamera& previous,
        float2 jitter, bool reset, uint32_t) override
    {
        if (!m_available || !images.color || !images.output)
            return false;
        @autoreleasepool
        {
            const bool made = Fits(images) || Make(images);
            if (!made)
                return Fail("MetalFX couldn't make a denoiser for this picture size; the picture isn't denoised");
            reset = reset || m_new;

            for (nvrhi::ITexture* read : { images.color, images.diffuseAlbedo, images.specularAlbedo, images.normalRoughness, images.depth,
                     images.motionVectors, images.specularHitDistance, images.fogLayer })
                if (read)
                    commandList->setTextureState(read, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
            commandList->setTextureState(images.output, nvrhi::AllSubresources, nvrhi::ResourceStates::UnorderedAccess);

            id<MTLFXTemporalDenoisedScaler> scaler = m_scaler;
            scaler.colorTexture = Native(images.color);
            scaler.diffuseAlbedoTexture = Native(images.diffuseAlbedo);
            scaler.specularAlbedoTexture = Native(images.specularAlbedo);
            scaler.normalTexture = Native(images.normalRoughness);
            scaler.roughnessTexture = Roughness(scaler.normalTexture);
            scaler.depthTexture = Native(images.depth);
            scaler.depthReversed = NO;
            scaler.motionTexture = Native(images.motionVectors); // pixels to where it was last frame, as MetalFX counts them
            scaler.motionVectorScaleX = 1.f;
            scaler.motionVectorScaleY = 1.f;
            scaler.specularHitDistanceTexture = Native(images.specularHitDistance);
            scaler.transparencyOverlayTexture = Native(images.fogLayer);
            scaler.outputTexture = Native(images.output);
            scaler.jitterOffsetX = jitter.x;
            scaler.jitterOffsetY = jitter.y;
            const DlssMatrices matrices = MakeDlssMatrices(camera, previous);
            scaler.worldToViewMatrix = ToSimd(matrices.worldToView);
            scaler.viewToClipMatrix = ToSimd(matrices.viewToClip);
            scaler.shouldResetHistory = reset;

            const bool recorded = RecordClassic(commandList, [&](void* commands) {
                [scaler encodeToCommandBuffer:(__bridge id<MTLCommandBuffer>)commands];
            });
            if (!recorded)
                return Fail("MetalFX couldn't record its work; the picture isn't denoised");
            m_new = false;
        }
        return true;
    }

private:
    bool Fail(const char* why)
    {
        if (m_status != why)
            donut::log::warning("%s", why);
        m_status = why;
        return false;
    }

    // It wants roughness as a picture of its own: ours is the normals' alpha, seen as red.
    static id<MTLTexture> Roughness(id<MTLTexture> normals)
    {
        const MTLTextureSwizzle alpha = MTLTextureSwizzleAlpha;
        return [normals newTextureViewWithPixelFormat:normals.pixelFormat textureType:normals.textureType levels:NSMakeRange(0, 1)
            slices:NSMakeRange(0, 1) swizzle:MTLTextureSwizzleChannelsMake(alpha, alpha, alpha, alpha)];
    }

    bool Fits(const Images& images) const
    {
        const nvrhi::TextureDesc& from = images.color->getDesc();
        const nvrhi::TextureDesc& to = images.output->getDesc();
        return m_scaler && m_scaler.inputWidth == from.width && m_scaler.inputHeight == from.height && m_scaler.outputWidth == to.width
            && m_scaler.outputHeight == to.height && m_hasFog == (images.fogLayer != nullptr);
    }

    bool Make(const Images& images)
    {
        if (!images.diffuseAlbedo || !images.specularAlbedo || !images.normalRoughness || !images.depth || !images.motionVectors || !images.specularHitDistance)
            return false;
        MTLFXTemporalDenoisedScalerDescriptor* desc = [MTLFXTemporalDenoisedScalerDescriptor new];
        desc.colorTextureFormat = Native(images.color).pixelFormat;
        desc.diffuseAlbedoTextureFormat = Native(images.diffuseAlbedo).pixelFormat;
        desc.specularAlbedoTextureFormat = Native(images.specularAlbedo).pixelFormat;
        desc.normalTextureFormat = Native(images.normalRoughness).pixelFormat;
        desc.roughnessTextureFormat = desc.normalTextureFormat;
        desc.depthTextureFormat = Native(images.depth).pixelFormat;
        desc.motionTextureFormat = Native(images.motionVectors).pixelFormat;
        desc.specularHitDistanceTextureFormat = Native(images.specularHitDistance).pixelFormat;
        desc.specularHitDistanceTextureEnabled = YES;
        if (images.fogLayer)
        {
            desc.transparencyOverlayTextureFormat = Native(images.fogLayer).pixelFormat;
            desc.transparencyOverlayTextureEnabled = YES;
        }
        desc.outputTextureFormat = Native(images.output).pixelFormat;
        desc.inputWidth = images.color->getDesc().width;
        desc.inputHeight = images.color->getDesc().height;
        desc.outputWidth = images.output->getDesc().width;
        desc.outputHeight = images.output->getDesc().height;
        desc.autoExposureEnabled = YES;
        // (Its fastest shaders are left to compile behind the frames: resizing a window makes a denoiser for every size.)
        m_scaler = [desc newTemporalDenoisedScalerWithDevice:m_device];
        m_hasFog = images.fogLayer != nullptr;
        m_new = true;
        if (!m_scaler)
            return false;
        CheckUsage(images);
        m_status = "MetalFX: running";
        return true;
    }

    // Metal leaves it to us that each picture may be used the way MetalFX uses it, and draws garbage otherwise.
    void CheckUsage(const Images& images) const
    {
        const struct { const char* name; nvrhi::ITexture* image; MTLTextureUsage needs; } all[] = {
            { "colour", images.color, m_scaler.colorTextureUsage },
            { "diffuse albedo", images.diffuseAlbedo, m_scaler.diffuseAlbedoTextureUsage },
            { "specular albedo", images.specularAlbedo, m_scaler.specularAlbedoTextureUsage },
            { "normals", images.normalRoughness, m_scaler.normalTextureUsage | m_scaler.roughnessTextureUsage },
            { "depth", images.depth, m_scaler.depthTextureUsage },
            { "motion", images.motionVectors, m_scaler.motionTextureUsage },
            { "reflection distance", images.specularHitDistance, m_scaler.specularHitDistanceTextureUsage },
            { "fog", images.fogLayer, m_scaler.transparencyOverlayTextureUsage },
            { "output", images.output, m_scaler.outputTextureUsage },
        };
        for (const auto& one : all)
            if (one.image && (Native(one.image).usage & one.needs) != one.needs)
                donut::log::warning("MetalFX: the %s picture lacks a use it needs (has %u, needs %u)", one.name,
                    unsigned(Native(one.image).usage), unsigned(one.needs));
    }

    id<MTLDevice> m_device = nil;
    id<MTLFXTemporalDenoisedScaler> m_scaler = nil;
    bool m_hasFog = false;
    bool m_new = false; // it has no history yet
};

// On a macOS without it: listed, never available, and saying why.
class NoMetalFx final : public DenoiserPlugin
{
public:
    NoMetalFx()
    {
        m_name = "MetalFX";
        m_makers = "Apple's";
        m_status = "MetalFX can't run: it needs macOS 26 or later";
    }
    bool BuiltIn() const override { return true; }
    void AfterDevice(nvrhi::IDevice*) override {}
};
}

std::unique_ptr<DenoiserPlugin> MakeMetalFx()
{
    if (@available(macOS 26.0, *))
        return std::make_unique<MetalFx>();
    return std::make_unique<NoMetalFx>();
}
}
