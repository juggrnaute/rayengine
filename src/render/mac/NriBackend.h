// RayEngine - NVRHI on top of NRI, for the Mac (decision 0023, docs/plans/mac.md). Not finished: a call it can't do yet
// stops the program and names what's missing, so nothing is skipped quietly.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <nvrhi/nvrhi.h>

#include <functional>
#include <string>

namespace ray::mac
{
enum class Gpu
{
    Metal,
    // The real device, which makes everything for real (every shader goes through Apple's converter) and records every
    // command, but never sends the GPU any of it. For trying the whole engine out safely; what's read back is empty.
    MetalUnsent,
    None // NRI's stand-in that does nothing. NVRHI's checks still run; NRI turns its own off for this device
};

// Null on failure (the reason goes to the callback, which must outlive the device).
// Release every object made by the device before the device itself.
nvrhi::DeviceHandle CreateNriDevice(Gpu gpu, nvrhi::IMessageCallback* messages);
// How much of the memory it shares with the CPU the graphics card holds for this program, and how much macOS suggests at most.
// Of the device made last; false without one.
bool VideoMemory(uint64_t& used, uint64_t& budget);
// getNativeObject's names for Metal's own objects (NVRHI has none). Null on the stand-in device.
constexpr nvrhi::ObjectType kMetalDevice = 0x004d0001;  // id<MTLDevice>, of a device
constexpr nvrhi::ObjectType kMetalTexture = 0x004d0002; // id<MTLTexture>, of a texture
constexpr nvrhi::ObjectType kMacCommandList = 0x004d0003; // for RecordClassic
// In the middle of a command list: `record` is given a classic Metal command buffer (id<MTLCommandBuffer>), for what Metal 4
// or NRI can't do. It runs after everything recorded so far and before everything after. Barriers asked for are placed
// first; what was bound before must be bound again. False: nothing was recorded.
bool RecordClassic(nvrhi::ICommandList* commandList, const std::function<void(void*)>& record);
std::string GpuName(nvrhi::IDevice* device); // a device from CreateNriDevice
}
