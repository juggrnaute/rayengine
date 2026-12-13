// RayEngine - DirectX 12's own checks, in the log.
// Copyright (c) 2026 RayEngine contributors.

#include "render/D3D12Messages.h"

#include <donut/core/log.h>

#if defined(_WIN32)
#include <d3d12.h>
#include <mutex>
#include <string>
#include <unordered_map>
#endif

namespace ray
{
#if defined(_WIN32) && defined(__ID3D12InfoQueue1_INTERFACE_DEFINED__)
    namespace
    {
        std::mutex g_mutex;
        std::unordered_map<std::string, uint64_t> g_seen;   // each message's text, and how often it came

        void CALLBACK OnMessage(D3D12_MESSAGE_CATEGORY, D3D12_MESSAGE_SEVERITY severity, D3D12_MESSAGE_ID id, LPCSTR description, void*)
        {
            if (severity == D3D12_MESSAGE_SEVERITY_INFO || severity == D3D12_MESSAGE_SEVERITY_MESSAGE || !description)
                return;
            uint64_t count = 0;
            {
                std::lock_guard lock(g_mutex);
                count = ++g_seen[std::string(description)];
            }
            const char* level = severity == D3D12_MESSAGE_SEVERITY_WARNING ? "warning" : "error";
            if (count == 1)
                donut::log::warning("D3D12 %s (id %d): %s", level, int(id), description);
            else if (count % 100 == 0)
                donut::log::warning("D3D12 %s (id %d) again, %llu times so far: %.200s", level, int(id), (unsigned long long)count, description);
        }
    }

    bool ForwardD3D12Messages(nvrhi::IDevice* device)
    {
        if (!device || device->getGraphicsAPI() != nvrhi::GraphicsAPI::D3D12)
            return false;
        ID3D12Device* d3d = device->getNativeObject(nvrhi::ObjectTypes::D3D12_Device);
        if (!d3d)
            return false;
        ID3D12InfoQueue1* queue = nullptr;
        if (FAILED(d3d->QueryInterface(IID_PPV_ARGS(&queue))) || !queue)
            return false;
        DWORD cookie = 0;
        const bool ok = SUCCEEDED(queue->RegisterMessageCallback(&OnMessage, D3D12_MESSAGE_CALLBACK_FLAG_NONE, nullptr, &cookie));
        queue->Release();
        return ok;
    }
#else
    bool ForwardD3D12Messages(nvrhi::IDevice*)
    {
        return false;
    }
#endif
}
