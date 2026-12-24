// RayEngine - the surface shaders the engine knows (decision 0004, docs/shaders.md), and how a
// material's values reach the GPU: one block of numbers per material, laid out from its shader's
// header, and the HLSL that binds each shader's property names to its block (generated, so a new
// shader needs no hand-written glue). No GPU, so it is covered by tests.
//
// Today the engine's read-only library (shaders/library/*.surface.hlsl, shipped beside the
// executable); a project's own shaders join it in step S3.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/ShaderHeader.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace ray
{
    // A material's value for one property, of a property type (the shader's header says which it
    // should be): a Float's or Toggle's (0/1) is number.x, a Color's is number, a Texture's is
    // texture (null: none set).
    struct MaterialValue
    {
        ShaderPropertyType type = ShaderPropertyType::Float;
        donut::math::float3 number = { 0.f, 0.f, 0.f };
        Guid texture;
        // A texture for a `channel` property: which of its channels holds the value (0 red, 1 green,
        // 2 blue, 3 alpha) and whether it's inverted (smoothness read as roughness).
        uint8_t channel = 0;
        bool invert = false;

        static MaterialValue MakeFloat(float value) { MaterialValue v; v.number.x = value; return v; }
        static MaterialValue MakeToggle(bool value) { MaterialValue v; v.type = ShaderPropertyType::Toggle; v.number.x = value ? 1.f : 0.f; return v; }
        static MaterialValue MakeColor(donut::math::float3 value) { MaterialValue v; v.type = ShaderPropertyType::Color; v.number = value; return v; }
        static MaterialValue MakeTexture(Guid value, uint8_t channel = 0, bool invert = false)
        {
            MaterialValue v;
            v.type = ShaderPropertyType::Texture;
            v.texture = value;
            v.channel = uint8_t(channel & 3u);
            v.invert = invert;
            return v;
        }

        bool operator==(const MaterialValue& other) const
        {
            return type == other.type && number.x == other.number.x && number.y == other.number.y && number.z == other.number.z
                && texture == other.texture && channel == other.channel && invert == other.invert;
        }
        bool operator!=(const MaterialValue& other) const { return !(*this == other); }
    };
    using MaterialValues = std::map<std::string, MaterialValue>;

    // A texture property's word in a material's block: the texture's bindless index (-1 none), with a
    // `channel` property's channel and invert in its top bits (surface/Surface.hlsli's
    // MakeSurfaceTexture reads them back). Indices go up to 2^28.
    inline constexpr uint32_t kTextureWordIndexMask = 0x0FFFFFFFu;
    inline int32_t TextureWord(int index, uint8_t channel = 0, bool invert = false)
    {
        if (index < 0)
            return -1;
        return int32_t((uint32_t(index) & kTextureWordIndexMask) | (uint32_t(channel & 3u) << 28) | (invert ? 1u << 30 : 0u));
    }
    inline int TextureWordIndex(int32_t word)
    {
        return word < 0 ? -1 : int(uint32_t(word) & kTextureWordIndexMask);
    }

    // A property's default, as its header gives it.
    MaterialValue DefaultValue(const ShaderProperty& property);
    // A material's value for a property: its own if set and of the right type (a number for a Float
    // or Toggle, either way round), else the default; a Float clamped to its range.
    MaterialValue ValueOf(const MaterialValues& values, const ShaderProperty& property);

    struct SurfaceShader
    {
        std::string include;        // as the generated HLSL includes it: "library/Standard.surface.hlsl", or a project shader's full path
        ShaderHeader header;
        std::string asset;          // a project's shader: its path in Assets/ ("" for the engine's library)
    };

    // A project's shader file, as the asset database lists it.
    struct ProjectShaderFile
    {
        std::string asset;              // its path in Assets/
        std::filesystem::path file;     // on disk
        Guid guid;                      // from its sidecar: the shader's id
    };

    class SurfaceShaderLibrary
    {
    public:
        // Every `*.surface.hlsl` in `folder`: Standard first, then by file name (the order the
        // generated HLSL's switch numbers them in, so the engine and the compiled shaders agree). A file whose header
        // can't be read is left out, with the reason in `warnings`.
        void Load(const std::filesystem::path& folder, const std::string& includePrefix, std::vector<std::string>& warnings);

        // A project's own shaders (step S3), after the library's, by path. Each takes its sidecar's
        // GUID as its id (an `id` in its header is ignored: a copy of a library shader keeps
        // working). A file whose header can't be read is left out, with the reason in `warnings`.
        void AddProjectShaders(const std::vector<ProjectShaderFile>& files, std::vector<std::string>& warnings);

        // A list made elsewhere (a compile's: what the running passes were built with).
        void Set(std::vector<SurfaceShader> shaders) { m_shaders = std::move(shaders); }

        [[nodiscard]] const std::vector<SurfaceShader>& Shaders() const { return m_shaders; }
        // A shader's number in the switch, or -1.
        [[nodiscard]] int IndexOf(const Guid& id) const;
        [[nodiscard]] const SurfaceShader* Find(const Guid& id) const;
        // Standard: what a material without a known shader is drawn with.
        [[nodiscard]] int StandardIndex() const;

    private:
        std::vector<SurfaceShader> m_shaders;
    };

    // The library's Standard shader's fixed id (from its header).
    extern const Guid kStandardShader;
    extern const Guid kTransparentShader;   // the library's Transparent (S5a)
    extern const Guid kDecalShader;         // the library's Decal (decals D1)
    extern const Guid kTranslucentShader;   // the library's Translucent (S4b)
    extern const Guid kGrassShader;       // the library's Grass (Deform D4; Foliage until 2026-10-19)
    extern const Guid kWaterSimpleShader;         // the library's Water Simple (water plan W1; named Water until 2026-10-21)
    extern const Guid kWaterRealisticShader; // the library's Water (Water Realistic until 2026-10-21; decision 0014, R1)
    extern const Guid kSkyAtmosphereShader; // the library's Sky Atmosphere (lights and sky K3)
    extern const Guid kCloudsShader;          // the library's Clouds (volumetric: lights and sky K4b, decision 0016)
    extern const Guid kCloudsSimpleShader;    // the library's Clouds Simple (lights and sky K4a)
    extern const Guid kClothShader;           // the library's Cloth (decision 0026)
    extern const Guid kHairShader;            // the library's Hair (decision 0029)
    extern const Guid kHairSimpleShader;      // the library's Hair Simple: cards (decision 0029)
    extern const Guid kSkinShader;            // the library's Skin (decision 0027)
    extern const Guid kEyeShader;             // the library's Eye, on Standard
    extern const Guid kMistShader;      // the library's Mist: a Fog's Shader to start from (none until one is picked)
    extern const Guid kWeatherShader;         // the library's Weather: a Surface Effect's shader until another is picked
    extern const Guid kTerrainShader;       // the library's Terrain (terrain T1)
    extern const Guid kParticlesSharpShader;  // the library's Particles Sharp (particles P1)
    extern const Guid kParticlesSoftShader;   // the library's Particles Soft (particles P3: smoke)
    extern const Guid kParticlesSolidShader;  // the library's Particles Solid (particles P4: meshes)
    // The shader a component with a Shader field uses while none is set (decision 0006): the Sky's
    // Sky Atmosphere, the Clouds' Clouds (the volumetric one since 2026-10-24, "set Clouds as
    // the default shader rather than Clouds simple"), the Water's Water Simple, the Terrain's
    // Terrain, the Particle Emitter's Particles Sharp; null for other types.
    Guid ComponentOwnShader(const std::string& componentType);

    // ---- Property blocks: one per material, SURFACE_BLOCK_WORDS 32-bit words ----
    // Word 0 is the shader's number, word 1 the material's Alpha Clip (Cutout; 0 when opaque); then
    // each property in header order: a Float or Toggle one
    // word, a Color three, a Texture one (its bindless index, -1 none).
    constexpr uint32_t kSurfaceBlockWords = 128;   // (128 since terrain T1: a Terrain shader's 8 layers take 65)
    constexpr uint32_t kSurfaceEngineWords = 2;   // the shader's number and the Alpha Clip, before the properties
    // A material's Ignore Surface Effect: the top bit of its block's word 1 (the Alpha Clip, a number
    // from 0 to 1 whose sign is otherwise unused; shaders/surface/SurfaceProperties.hlsli reads the
    // clip without it). There, not in a word of its own: the clouds' block (kCloudBlockWords) is laid
    // out as a material's and the library's Clouds shader fills it to the last word.
    constexpr uint32_t kSurfaceIgnoresEffectBit = 0x80000000u;
    using SurfaceBlock = std::array<uint32_t, kSurfaceBlockWords>;
    // On the GPU the buffer starts with one block of the engine's own values for every shader
    // (word 0: Time, in seconds; SurfaceProperties.hlsli), then the materials' blocks by number.
    // (Four blocks between: the Surface Effect's, the Sky's, the Compute Passes' textures and the Fog's Shader's, below.)
    // A buffer built from a list starts with LeadingSurfaceBlocks, so its own blocks land where this says.
    inline constexpr uint32_t kLeadingSurfaceBlocks = 5;   // (SurfaceProperties.hlsli's SurfaceBlockOf counts the same; tests/SurfaceShaderTests.cpp)
    inline uint64_t SurfaceBlockOffset(uint32_t number) { return (uint64_t(number) + kLeadingSurfaceBlocks) * sizeof(SurfaceBlock); }
    // The block between the engine's and the first material's: the scene's Surface Effect's (its
    // shader's number in word 0, kNoSurfaceEffect for none, then its settings as a material's). In
    // every property buffer, so the blocks after it are where SurfaceBlockOffset says in each.
    inline constexpr uint64_t kSurfaceEffectOffset = sizeof(SurfaceBlock);
    inline constexpr uint32_t kNoSurfaceEffect = 0xFFFFFFFFu;
    // That block with no effect (never all zeros: 0 is Standard's number).
    inline SurfaceBlock NoSurfaceEffectBlock()
    {
        SurfaceBlock block{};
        block[0] = kNoSurfaceEffect;
        return block;
    }
    // The block after that: the Sky's shader's settings, as a material's (sky detail, 2026-11-26). In the
    // scene's buffer for the Sky shader's SkyDetail, run for each ray that reaches the sky: its shader's
    // number in word 0, kNoSkyDetail when the shader has none (no `detail` on its [Shader] line) or there
    // is no sky. In the sky pass's own buffer it is what the Sky function reads. In every property
    // buffer, as the Surface Effect's.
    inline constexpr uint64_t kSkyBlockOffset = 2 * sizeof(SurfaceBlock);
    inline constexpr uint32_t kNoSkyDetail = 0xFFFFFFFFu;
    inline SurfaceBlock NoSkyDetailBlock()
    {
        SurfaceBlock block{};
        block[0] = kNoSkyDetail;
        return block;
    }
    // The block after that: the project's Compute Passes' textures and buffers (decision 0024), one word
    // each: textures in the order ComputeTextureSlots gives, then buffers from kComputeBufferWord, its bindless index (-1: none made yet; it reads as black). Every
    // shader's ComputeTexture(Name) reads its word. In every property buffer, as the Sky's.
    inline constexpr uint64_t kComputeBlockOffset = 3 * sizeof(SurfaceBlock);
    inline constexpr uint32_t kComputeBufferWord = 96;   // the first buffer's word (so at most 96 textures and 32 buffers)
    // The block after that: the Fog's Shader's (a Volume shader, decision 0025), its number in word 0, then
    // its settings as a material's. Read only while the fog has one (FogConstants.shaded), so any numbers do
    // without. In every property buffer, as the Sky's.
    inline constexpr uint64_t kVolumeBlockOffset = 4 * sizeof(SurfaceBlock);
    inline SurfaceBlock NoComputeTexturesBlock()
    {
        SurfaceBlock block;
        block.fill(0xFFFFFFFFu);
        return block;
    }
    // The blocks before a buffer's own, in order: the engine's, no Surface Effect, no sky detail, the compute passes' textures,
    // and the Fog's Shader's place (never read outside the scene's buffer). For passes with a buffer of their own (the particles',
    // the Volumes'): a block added to the layout above is added here and nowhere else. (The particles' list was once built by hand, and
    // two blocks added since had every emitter reading another's settings: 2026-12-23.)
    inline std::vector<SurfaceBlock> LeadingSurfaceBlocks(const SurfaceBlock& engine, const SurfaceBlock& compute)
    {
        std::vector<SurfaceBlock> blocks(kLeadingSurfaceBlocks);
        blocks[0] = engine;
        blocks[size_t(kSurfaceEffectOffset / sizeof(SurfaceBlock))] = NoSurfaceEffectBlock();
        blocks[size_t(kSkyBlockOffset / sizeof(SurfaceBlock))] = NoSkyDetailBlock();
        blocks[size_t(kComputeBlockOffset / sizeof(SurfaceBlock))] = compute;
        return blocks;
    }
    // A Compute shader's texture that other shaders can read: shader `shader`'s texture number `texture`,
    // `name` its name (ComputeTexture(name)). A name is the first Compute shader's that has it (in the
    // shaders' order); a later one with the same name isn't readable by name (`warnings` says so), and
    // r32ui textures aren't (whole numbers, not something to sample). At most kComputeBufferWord.
    struct ComputeTextureSlot
    {
        size_t shader = 0;
        size_t texture = 0;
        std::string name;
    };
    // The same for its buffers (ComputeBuffer(name, index)): `texture` the buffer's number among the
    // shader's; its word is kComputeBufferWord + its place in the list.
    std::vector<ComputeTextureSlot> ComputeBufferSlots(const std::vector<SurfaceShader>& shaders,
        std::vector<std::string>* warnings = nullptr);
    std::vector<ComputeTextureSlot> ComputeTextureSlots(const std::vector<SurfaceShader>& shaders,
        std::vector<std::string>* warnings = nullptr);

    // A Sky shader's block as the sky's map depends on it: the properties marked `detail` (read only by
    // SkyDetail, each ray) left out, so changing one doesn't draw the map again.
    SurfaceBlock SkyMapBlock(const ShaderHeader& header, const SurfaceBlock& block);

    // Whether a shader's look changes with time for these values: `animated` on its [Shader] line, and
    // every property marked `motion` not zero (Clouds Simple with Wind Speed 0 stands still).
    bool ShaderMoves(const ShaderHeader& header, const MaterialValues& values);

    // Each property's first word in the block, in header order; false if they don't fit.
    bool PropertyWords(const ShaderHeader& header, std::vector<uint32_t>& words);

    // The shader a mesh's material is drawn with: its own, or Standard when it's missing or a Sky
    // shader (no surface: its block would hand Standard a sky's numbers as texture indices). -1 when
    // there's no Standard either.
    int MeshShaderIndex(const SurfaceShaderLibrary& library, const Guid& shader);

    // A material's block. `textureIndex` turns a texture property's value into the GPU's index for it
    // (-1 when it has none or isn't loaded).
    SurfaceBlock FillSurfaceBlock(int shaderIndex, const ShaderHeader& header, const MaterialValues& values,
        const std::function<int(const ShaderProperty&, const MaterialValue&)>& textureIndex);

    // The property buffer's contents: each block at its material's number (Donut's materialID,
    // which the shaders index by), gaps empty (Standard at its defaults would need the header; an
    // empty block runs Standard with zeros, and no geometry uses a gap). At least one block.
    std::vector<SurfaceBlock> PlaceSurfaceBlocks(const std::vector<std::pair<uint32_t, SurfaceBlock>>& numbered);

    // A material's block rewritten for new values in place, when only its numbers changed: the same
    // shader, the same textures, and giving off light or not as before (anything else needs the
    // scene uploaded again: textures loaded, the light list rebuilt). The block's texture indices
    // are kept. False, and `block` untouched, when it can't be done in place.
    bool UpdateBlockInPlace(int shaderIndex, const ShaderHeader& header, const MaterialValues& current,
        const MaterialValues& next, SurfaceBlock& block);

    // Whether a material gives off light (every property marked `emission` above zero): its meshes'
    // triangles go into the light list.
    bool MaterialEmits(const ShaderHeader& header, const MaterialValues& values);

    // Whether a Particles shader's particles take the scene's light with these values (every property
    // marked `lit` above zero; none marked: never): the fog's grid then lights where they are (P2a).
    bool ParticlesLit(const ShaderHeader& header, const MaterialValues& values);

    // A library shader's text for a project's copy of it, named `name`: its [Shader] line's name
    // replaced and its id left out (the copy gets its own, from its sidecar).
    std::string DuplicateShaderText(const std::string& text, const std::string& name);
    // The same text with its [Shader] line's name replaced (a project's shader renamed in the
    // Explorer: the Shader list follows its file name).
    std::string ShaderTextWithName(const std::string& text, const std::string& name, bool keepId = true);

    // The HLSL that binds every shader's property names to the material's block and calls the right
    // one (shaders/surface/SurfaceShaders.generated.hlsli).
    std::string GenerateSurfaceShaders(const std::vector<SurfaceShader>& shaders);
}
