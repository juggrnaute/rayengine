// RayEngine - which channel of a texture a single-value map is in, from the texture's name (texture
// packing, 2026-11-18): a texture named as an ORM (occlusion, roughness, metallic: the glTF layout) or
// an ARM, or as a Mask Map (metallic in red, smoothness in alpha), put in a Roughness Map or Metallic
// Map fills both, each from its channel; a map named as smoothness or gloss is read inverted. Plain
// data, tested; the Inspector applies it when a texture is picked.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ray
{
    struct ChannelPick
    {
        std::string property;   // "RoughnessMap"
        uint8_t channel = 0;    // 0 red .. 3 alpha
        bool invert = false;
    };

    // The library shaders' names for the slots a packed texture fills.
    inline constexpr const char* kRoughnessMapProperty = "RoughnessMap";
    inline constexpr const char* kMetallicMapProperty = "MetallicMap";

    // For a texture called `fileName` put in the `property` slot: the channel that slot reads, and, for
    // a texture whose name says it's packed, the other slots it fills (first the slot itself). A plain
    // texture: red, inverted only if its name says smoothness or gloss.
    std::vector<ChannelPick> ChannelPicksForTexture(const std::string& fileName, const std::string& property);

    // A file name's words, lower case: without its folder and extension, split at _ - . space and
    // where lower case turns to upper ("T_Rock_MaskMap.png" is t, rock, mask, map).
    std::vector<std::string> TextureNameWords(const std::string& fileName);
}
