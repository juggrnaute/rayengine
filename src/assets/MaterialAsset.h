// RayEngine - material assets: small readable JSON files in Assets/ (M_Rock.material) naming a
// surface shader (decision 0004, docs/shaders.md) and the material's values for its properties.
// Textures are referenced by GUID. Format and rules: docs/assets.md.
//
// Values are kept by property name, so switching a material to another shader keeps every value
// whose name (and type) the new shader shares; values the shader doesn't have are kept in the file
// too, for switching back. A property without a value uses the shader's default.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/SurfaceShaders.h"
#include "project/Guid.h"

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

namespace Json { class Value; }

namespace ray
{
    inline constexpr const char* kMaterialExtension = ".material";
    // 2: a shader's GUID and "properties" by name (step S2). 1: the Standard material's fixed keys,
    // read as the Standard shader's properties.
    inline constexpr int kMaterialVersion = 2;
    // Deform D3: bent copies per mesh by default (docs/research/deform.md: 8 cost about 0.1 ms), and the most.
    inline constexpr int kDefaultDeformCopies = 8;
    inline constexpr int kMaxDeformCopies = 32;
    // Deform D5: Per Instance gives each instance its own moving copy, up to this many per mesh
    // (a 32,768-triangle water tile is about 2.2 MB, docs/research/deform.md); past it, the rest
    // share the copies, with a warning.
    inline constexpr int kMaxDeformPerInstance = 256;

    // How rays treat a material's surfaces (the engine's, like HDRP's Surface Options; spec 03,
    // "Shading models and library"): Opaque, or Cutout (holes where the shader's Opacity is below
    // Alpha Clip; only for shaders marked `cutout`, and only Cutout materials pay for it).
    enum class SurfaceType { Opaque, Cutout };
    const char* SurfaceTypeName(SurfaceType type);

    // A decal material's Alpha Clip as its block holds it (word 1, where a Cutout surface's is; the
    // shaders' DecalShape reads it): 0 for Blend (Surface Opaque in the file), the material's for
    // Cutout, never quite 0 so the two stay apart.
    inline float DecalAlphaClip(SurfaceType surface, float alphaClip)
    {
        return surface == SurfaceType::Cutout ? std::clamp(alphaClip, 1.f / 255.f, 1.f) : 0.f;
    }

    struct MaterialAsset
    {
        Guid shader = kStandardShader;   // a shader this engine doesn't have draws as Standard
        SurfaceType surface = SurfaceType::Opaque;
        float alphaClip = 0.5f;          // Cutout: solid where Opacity is at least this
        // A shader with a Deform function (Deform D3): how many bent copies of each mesh with this
        // material its instances share (each a different moment of the sway; 1: all bend alike).
        int copies = kDefaultDeformCopies;
        // Deform D5: each instance its own copy instead (water tiles whose waves must meet at their
        // edges, a hero plant): `copies` is then unused. Costs one copy per instance.
        bool perInstance = false;
        // The scene's Surface Effect (the project's step after every surface's shader: rain, snow)
        // leaves this material alone: what's under cover, what shouldn't get wet.
        bool ignoreSurfaceEffect = false;
        MaterialValues values;

        // A value, set (typed as the property it's for).
        void Set(const std::string& property, const MaterialValue& value) { values[property] = value; }
    };

    // Reads a material file. On failure `error` names the problem (bad JSON, a value of the wrong
    // type, a newer version); fields that are missing keep their defaults.
    bool ReadMaterialFile(const std::filesystem::path& path, MaterialAsset& material, std::string& error);

    // Writes a material file (version 2), keeping any fields in an existing file that this engine
    // doesn't know, and dropping version 1's keys.
    bool WriteMaterialFile(const std::filesystem::path& path, const MaterialAsset& material, std::string& error);

    // The material file's "properties" object, and back (also used to show an edit in the log).
    Json::Value MaterialValuesJson(const MaterialValues& values);
    bool ReadMaterialValues(const Json::Value& properties, MaterialValues& values, std::string& error);

    // Version 1's keys and the Standard properties they became (the importers' colours use them too).
    struct LegacyMaterialKey
    {
        const char* key;        // "baseColorTexture"
        const char* property;   // "BaseColorMap"
        ShaderPropertyType type;
    };
    const std::vector<LegacyMaterialKey>& LegacyMaterialKeys();
}
