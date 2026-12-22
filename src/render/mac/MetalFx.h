// RayEngine - the Mac's denoiser: Apple's MetalFX, built in (docs/plans/mac.md, "The denoiser: MetalFX"). It is part of
// macOS, so nothing is installed or shipped for it. It stands where a denoiser plugin stands on other systems.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "render/DenoiserPlugin.h"

namespace ray::mac
{
std::unique_ptr<DenoiserPlugin> MakeMetalFx();
}
