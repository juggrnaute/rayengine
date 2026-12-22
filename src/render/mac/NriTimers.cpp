// RayEngine - NVRHI on NRI: how long the GPU takes over parts of a frame (the Stats panel's GPU rows).
// Copyright (c) 2026 RayEngine contributors.

#include "NriObjects.h"

#include <algorithm>
#include <cstring>

using nvrhi::checked_cast;

namespace ray::mac
{
// Timers come in blocks: a pool the GPU writes its clock into, twice a timer, and a buffer the CPU reads.
static constexpr uint32_t kTimersPerBlock = 256, kStampsPerBlock = kTimersPerBlock * 2;

TimerQuery::~TimerQuery()
{
    m_device.FreeTimer(slot);
}

nvrhi::TimerQueryHandle Device::createTimerQuery()
{
    if (m_freeTimers.empty())
    {
        TimerBlock block;
        const nri::QueryPoolDesc pool = { nri::QueryType::TIMESTAMP, kTimersPerBlock * 2 };
        if (!Ok(core.CreateQueryPool(*device, pool, block.pool), "create GPU timers"))
            return nullptr;
        block.stampSize = std::max(core.GetQuerySize(*block.pool), uint32_t(sizeof(uint64_t))); // (the stand-in device says 0)
        nri::BufferDesc buffer = {};
        buffer.size = uint64_t(block.stampSize) * kTimersPerBlock * 2;
        if (!Ok(core.CreateCommittedBuffer(*device, nri::MemoryLocation::HOST_READBACK, 0.0f, buffer, block.results), "create the GPU timers' results"))
        {
            core.DestroyQueryPool(block.pool);
            return nullptr;
        }
        nri::BufferDesc scratch = {};
        scratch.size = 16;
        if (!Ok(core.CreateCommittedBuffer(*device, nri::MemoryLocation::DEVICE, 0.0f, scratch, block.scratch), "create the GPU timers' scratch"))
        {
            core.DestroyBuffer(block.results);
            core.DestroyQueryPool(block.pool);
            return nullptr;
        }
        const uint32_t first = uint32_t(m_timerBlocks.size()) * kTimersPerBlock;
        m_timerBlocks.push_back(block);
        for (uint32_t i = kTimersPerBlock; i-- > 0;)
            m_freeTimers.push_back(first + i);
    }
    const uint32_t slot = m_freeTimers.back();
    m_freeTimers.pop_back();
    return nvrhi::TimerQueryHandle::Create(new TimerQuery(*this, slot));
}

void Device::DestroyTimers()
{
    for (const TimerBlock& block : m_timerBlocks)
    {
        core.DestroyBuffer(block.scratch);
        core.DestroyBuffer(block.results);
        core.DestroyQueryPool(block.pool);
    }
    m_timerBlocks.clear();
}

bool Device::pollTimerQuery(nvrhi::ITimerQuery* query)
{
    const TimerQuery* timer = checked_cast<TimerQuery*>(query);
    return timer->lastInstance && timer->lastInstance <= Finished();
}

float Device::getTimerQueryTime(nvrhi::ITimerQuery* query)
{
    TimerQuery* timer = checked_cast<TimerQuery*>(query);
    if (!timer->lastInstance)
        return 0.0f;
    WaitFor(timer->lastInstance);
    const uint64_t frequency = core.GetDeviceDesc(*device).other.timestampFrequencyHz;
    auto read = [&](uint32_t stamp) {
        const TimerBlock& block = m_timerBlocks[stamp / kStampsPerBlock];
        uint64_t value = 0;
        if (const void* found = core.MapBuffer(*block.results, uint64_t(stamp % kStampsPerBlock) * block.stampSize, block.stampSize))
        {
            std::memcpy(&value, found, sizeof(value));
            core.UnmapBuffer(*block.results);
        }
        return value; // (the stand-in device has no memory: 0)
    };
    const uint64_t begin = read(timer->begin), end = read(timer->end);
    // A timestamp Metal didn't write holds nothing, or an earlier frame's: never a time worked out from half a pair.
    const bool old = begin == timer->readBegin && timer->lastInstance != timer->readInstance;
    timer->readBegin = begin;
    timer->readInstance = timer->lastInstance;
    if (!begin || !end || old)
    {
        if (!pretend && !unsent && !m_saidEmptyTimer)
        {
            messages->message(nvrhi::MessageSeverity::Warning, "A GPU timer came back empty; its time is shown as 0.");
            m_saidEmptyTimer = true;
        }
        return 0.0f;
    }
    return frequency && end > begin ? float(double(end - begin) / double(frequency)) : 0.0f;
}

void Device::resetTimerQuery(nvrhi::ITimerQuery* query)
{
    checked_cast<TimerQuery*>(query)->lastInstance = 0;
}

// Returns the timestamp to use. Metal sometimes writes none where there's no work beside it, and several in a row with
// nothing between them go missing. So when nothing was recorded since the last one, that one is used again (it is the
// same moment), and each new one comes with the smallest work there is.
uint32_t CommandList::Stamp(const TimerQuery& timer, uint32_t which)
{
    if (m_lastStamp != UINT32_MAX && !m_workSinceStamp)
        return m_lastStamp;
    const Device::TimerBlock& block = m_device.m_timerBlocks[timer.slot / kTimersPerBlock];
    m_device.core.CmdCopyBuffer(*commands, *block.scratch, 8, *block.scratch, 0, 8);
    m_device.core.CmdEndQuery(*commands, *block.pool, timer.slot % kTimersPerBlock * 2 + which);
    m_workSinceStamp = false;
    m_lastStamp = timer.slot * 2 + which;
    m_newStamps.push_back(m_lastStamp);
    return m_lastStamp;
}

void CommandList::beginTimerQuery(nvrhi::ITimerQuery* query)
{
    TimerQuery* timer = checked_cast<TimerQuery*>(query);
    Keep(timer);
    timer->lastInstance = 0;
    EndRendering(); // a tiled GPU has no one moment inside a render pass
    timer->begin = Stamp(*timer, 0);
}

void CommandList::endTimerQuery(nvrhi::ITimerQuery* query)
{
    TimerQuery* timer = checked_cast<TimerQuery*>(query);
    Keep(timer);
    EndRendering();
    timer->end = Stamp(*timer, 1);
    m_timers.push_back(timer);
}

// All at once as the command buffer closes: on Metal each copy splits the GPU's work in two.
void CommandList::CopyTimers()
{
    std::vector<uint32_t> stamps;
    stamps.swap(m_newStamps);
    std::sort(stamps.begin(), stamps.end());
    stamps.erase(std::unique(stamps.begin(), stamps.end()), stamps.end());
    for (size_t i = 0; i < stamps.size();)
    {
        size_t next = i + 1;
        while (next < stamps.size() && stamps[next] == stamps[next - 1] + 1 && stamps[next] % kStampsPerBlock != 0)
            next++;
        const Device::TimerBlock& block = m_device.m_timerBlocks[stamps[i] / kStampsPerBlock];
        const uint32_t first = stamps[i] % kStampsPerBlock;
        m_device.core.CmdCopyQueries(*commands, *block.pool, first, uint32_t(next - i), *block.results, uint64_t(first) * block.stampSize);
        i = next;
    }
}
}
