// RayEngine - NVRHI on NRI: work in the middle of a frame that needs Metal's classic command buffers, when NRI's are Metal
// 4's (NriBackend.h's RecordClassic). The frame is sent in parts, with the classic buffer on a queue of its own between
// two of them; an event both queues share holds each back until the one before is done.
// Copyright (c) 2026 RayEngine contributors.

#include "NriObjects.h"

#include "Extensions/NRIWrapperMetal.h"

#import <Metal/Metal.h>

namespace ray::mac
{
struct ClassicQueue
{
    id<MTLCommandQueue> queue = nil;
    id<MTLSharedEvent> event = nil;
    nri::Fence* fence = nullptr; // the same event, as NRI has it
    uint64_t last = 0;           // the event's last value handed out
};

ClassicQueue* Device::Classic()
{
    if (m_classic || pretend)
        return m_classic;
    id<MTLDevice> metal = (__bridge id<MTLDevice>)core.GetDeviceNativeObject(device);
    ClassicQueue made;
    made.queue = [metal newCommandQueue];
    made.event = [metal newSharedEvent];
    nri::WrapperMetalInterface wrapper = {};
    nri::FenceMetalDesc fence = {};
    fence.mtlSharedEvent = (__bridge void*)made.event;
    if (!made.queue || !made.event || !Ok(nri::nriGetInterface(*device, NRI_INTERFACE(nri::WrapperMetalInterface), &wrapper), "get its Metal functions")
        || !Ok(wrapper.CreateFenceMetal(*device, fence, made.fence), "share an event with a classic queue"))
        return nullptr;
    m_classic = new ClassicQueue(made);
    return m_classic;
}

void Device::DestroyClassic()
{
    if (m_classic)
        core.DestroyFence(m_classic->fence);
    delete m_classic;
    m_classic = nullptr;
}

bool CommandList::RecordClassic(const std::function<void(void*)>& record)
{
    ClassicQueue* classic = m_device.Classic();
    if (!classic)
        return false;
    EndRendering();
    commitBarriers();
    CopyTimers();
    m_boundSets.resize(0);
    m_indirect = nullptr;
    if (!m_device.Ok(m_device.core.EndCommandBuffer(*commands), "end a part of a command list"))
        return false;
    @autoreleasepool
    {
        id<MTLCommandBuffer> between = [classic->queue commandBuffer]; // it keeps what it uses until it's done
        ClassicWork work;
        work.afterPart = m_recording->partsUsed;
        work.start = ++classic->last;
        work.done = ++classic->last;
        [between encodeWaitForEvent:classic->event value:work.start];
        record((__bridge void*)between);
        [between encodeSignalEvent:classic->event value:work.done];
        work.commands = std::shared_ptr<void>((void*)CFBridgingRetain(between), [](void* held) { CFRelease(held); });
        m_recording->classic.push_back(work);
    }
    m_workSinceStamp = true;
    return BeginPart();
}

bool Device::SubmitWithClassic(const Recording& recording, const nri::FenceSubmitDesc& finished)
{
    size_t part = 0;
    nri::FenceSubmitDesc wait = {}, signal = {};
    wait.fence = signal.fence = m_classic->fence;
    wait.stages = signal.stages = nri::StageBits::ALL;
    for (size_t i = 0; i <= recording.classic.size(); i++)
    {
        const bool last = i == recording.classic.size();
        const size_t end = last ? recording.partsUsed : recording.classic[i].afterPart;
        nri::QueueSubmitDesc submit = {};
        submit.commandBuffers = recording.parts.data() + part;
        submit.commandBufferNum = uint32_t(end - part);
        submit.waitFences = &wait;
        submit.waitFenceNum = i > 0 ? 1 : 0;
        submit.signalFences = last ? &finished : &signal;
        submit.signalFenceNum = 1;
        if (!last)
            signal.value = recording.classic[i].start;
        if (!Ok(core.QueueSubmit(*queue, submit), "submit to the GPU"))
            return false;
        part = end;
        if (last)
            break;
        id<MTLCommandBuffer> between = (__bridge id<MTLCommandBuffer>)recording.classic[i].commands.get();
        nvrhi::IMessageCallback* say = messages;
        [between addCompletedHandler:^(id<MTLCommandBuffer> done) {
            if (done.status == MTLCommandBufferStatusError)
                say->message(nvrhi::MessageSeverity::Error,
                    (std::string("Work between two parts of a frame failed: ") + (done.error.localizedDescription.UTF8String ?: "no reason given")).c_str());
        }];
        [between commit];
        wait.value = recording.classic[i].done;
    }
    return true;
}
}
