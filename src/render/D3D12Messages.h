// RayEngine - DirectX 12's own checks, in the Console and the log file (--gpu-validation): the debug
// layer (and its GPU-based validation, which checks every resource a shader reads, bindless ones too,
// is in the state it should be) report through the debugger only; this passes each kind of message on
// once, so a run on another machine can say what went wrong there (the author's laptop's water, 2026-10-28).
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <nvrhi/nvrhi.h>

namespace ray
{
    // Sends the device's debug-layer messages (warnings and errors) to the log, each distinct one once
    // (and a count every 100 repeats). False if there's nothing to listen to: not DirectX 12, no debug
    // layer, or a Windows too old for message callbacks.
    bool ForwardD3D12Messages(nvrhi::IDevice* device);
}
