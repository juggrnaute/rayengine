// RayEngine - what the game's graphics settings cost, in words for the editor's tooltips (View >
// Quality, File > Build Settings > Graphics): Fog Quality's memory at the size being rendered. Frame times are relative where no firm figure exists (they vary with the GPU and
// the scene). No GPU, tested.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>
#include <string>

namespace ray
{
    // Choice names, as GameGraphics saves them.
    const char* FogQualityName(uint32_t quality);    // 0 Low to 3 Ultra

    // Light Picking at `samples` (2 to 32): what it does.
    std::string LightSamplesHelp(uint32_t samples);

    // Fog Quality `quality` (0 Low to 3 Ultra): what it is and its grid's memory at a render size of
    // `width` x `height` (0 x 0: left out).
    std::string FogQualityHelp(uint32_t quality, uint32_t width, uint32_t height);
    // Texture Quality `quality` (0 Full, 1 Half, 2 Quarter): its name, and what it does.
    const char* TextureQualityName(uint32_t quality);
    std::string TextureQualityHelp(uint32_t quality);
    // Bounces `bounces` (0 to 4): what it gives, and that it's expensive.
    std::string BouncesHelp(uint32_t bounces);
    // Resolution `mode` (QualityResolution: 0 Native to 3 Performance) for a view `width` x `height`:
    // the share rendered and its size. `applies` false: DLSS-RR isn't on, so it stays Native.
    std::string ResolutionHelp(uint32_t mode, uint32_t width, uint32_t height, bool applies);
    // Resolution Scale `percent` (50 to 100) for a view `width` x `height`: the picture's size and share
    // of the pixels, and that it's the biggest performance setting.
    std::string ResolutionScaleHelp(uint32_t percent, uint32_t width, uint32_t height);
}
