// RayEngine - how big a pack's textures need to be (docs/plans/asset-import.md, phase 2): each texture's
// texel density on the meshes it covers (pixels per metre), and the size that meets a target density.
// The Import Assistant's Textures page applies it one of two ways: a Max Size (the file kept) or the
// files resized (permanent). No GPU: tested.
// Copyright (c) 2026 RayEngine contributors.

#pragma once

#include "assets/ImportGuess.h"

#include <cstdint>
#include <string>
#include <vector>

namespace ray
{
    // Pixels per metre of a width x height texture on a surface of that many square metres and UV units.
    // 0 when it can't be told (no area, no UVs).
    double TexelDensity(int width, int height, const MeshFacts::Surface& surface);

    // The size (its longer side) that gives at least `target` pixels per metre: the current size times
    // target over measured, up to the next power of two, never above the current size nor below
    // `smallest` (nor the current size, if that's smaller still). `current` when density is unknown (0).
    uint32_t SuggestedTextureSize(uint32_t current, double density, double target, uint32_t smallest = 256);

    struct TextureSizing
    {
        std::string path;
        int width = 0, height = 0;
        double density = 0.0;      // the lowest on the meshes it covers (where it's stretched most), px/m; 0 unknown
        std::string mesh;          // where that is ("" none)
        uint32_t suggested = 0;    // its longer side for the target (as it is when that's no smaller)
    };
    // Every texture the guessed materials use, with its density on the meshes their prefabs put those
    // materials on (by slot), biggest first. A texture on no mesh (a material-only pack) is listed with
    // no density and no suggestion.
    std::vector<TextureSizing> PlanTextureSizes(const std::vector<TextureInput>& textures, const std::vector<MaterialGuess>& materials,
        const std::vector<PrefabGuess>& prefabs, const std::vector<MeshFacts>& meshes, double target);

    // Typical targets, for the field's tooltip (2026-11-20).
    inline constexpr const char* kTexelDensityGuide =
        "Pixels per metre of surface. Typical targets:\n"
        "  Top-down or strategy: about 256 px/m (the camera is far away; a 2K texture covers 8 m)\n"
        "  Third person, open world: about 512 px/m (a common target for big environments)\n"
        "  Third person, detailed (most current games): about 1024 px/m, 10.24 px per cm (a 2 m door gets a 2K texture)\n"
        "  First person, close-up: about 1024 to 2048 px/m (walls you press your face against)\n"
        "  Hero assets, cinematics: 2048 px/m and up (weapons in first person, faces, cutscene props)";
}
