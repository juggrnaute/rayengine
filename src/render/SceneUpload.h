// RayEngine - hands our imported meshes and their materials to Donut, which owns the geometry
// and material tables and the bindless vertex/index buffers and textures the shaders read
// (decision 0001). The renderer is unchanged: it sees the same kind of buffers Donut's own glTF
// loader used to make.
//
// Instances still come from the ECS (GpuScene); the Donut scene graph here only registers each
// mesh once, at the origin, so Donut builds its buffers.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/MaterialResolve.h"
#include "assets/OpacityMicromap.h"
#include "assets/MeshData.h"
#include "assets/SurfaceShaders.h"

#include <nvrhi/nvrhi.h>
#include "assets/TextureCompress.h"
#include "assets/TexturePack.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace donut::engine { class Scene; class TextureCache; class CommonRenderPasses; class DescriptorTableManager; struct MeshInfo; class Material; }

namespace ray
{
    // A material as placed on the GPU: where its block is, and what it was made from, so a change
    // to its numbers alone can be written in place (UpdateBlockInPlace) instead of uploading again.
    struct PlacedMaterial
    {
        uint32_t number = 0;        // Donut's materialID: its block's place
        int shaderIndex = 0;
        std::string asset;          // the material asset's path; "" for a mesh file's own colours
        MaterialValues values;      // as resolved
        bool cutout = false;        // drawn as Cutout (its BLAS geometry isn't opaque)
        float alphaClip = 0.f;      // as drawn (a Cutout's opacity micromaps were baked with it)
        int copies = 1;             // Deform D3: bent copies of its meshes (only for a shader that deforms)
        bool perInstance = false;   // Deform D5: one copy per instance instead
    };

    // A mesh whose material's shader has a Deform function (Deform D2): its vertex buffer is the
    // engine's own, writable, with a range for last frame's positions (Donut's PrevPosition, which
    // the geometry table points at for motion vectors), and its rest pose is kept beside it, in
    // the same layout, for the deform pass to start from every frame.
    struct DeformUpload
    {
        std::shared_ptr<donut::engine::MeshInfo> mesh;      // this copy's mesh (copy 0: the mesh itself)
        std::shared_ptr<donut::engine::MeshInfo> base;      // the mesh the scene places (its copy 0)
        uint32_t copy = 0;                      // Deform D3: which copy, of copyCount
        uint32_t copyCount = 1;
        bool perInstance = false;               // Deform D5: each copy belongs to one instance (GpuScene says which)
        nvrhi::BufferHandle vertices;           // written every frame (position, previous position, normal, tangent)
        nvrhi::BufferHandle rest;               // as imported, never written (shared by the copies)
        uint32_t vertexCount = 0;
        uint32_t positionOffset = ~0u;          // byte offsets in both buffers (~0: none)
        uint32_t prevPositionOffset = ~0u;
        uint32_t normalOffset = ~0u;
        uint32_t tangentOffset = ~0u;
        uint32_t texCoordOffset = ~0u;
        // Each of its materials whose shader deforms moves its own parts (a tree: the bark's and the
        // leaves'), one after the other, each with its own settings.
        struct Pass
        {
            int shaderIndex = 0;
            std::shared_ptr<donut::engine::Material> material;   // (its number: material->materialID)
            uint32_t maskOffset = ~0u;          // in `rest`: a bit per vertex, its parts' (~0: every vertex; DeformVertexMask)
        };
        std::vector<Pass> passes;
        donut::math::box3 bounds;               // the mesh's own bounds (a tree's height and crown, for its sway)
        // Animation A2: a skinned mesh (no passes: the skinning pass moves it by its instance's pose).
        bool skinned = false;
        uint32_t skinOffset = ~0u;              // in `rest`: per vertex, 4 bone numbers then 4 weights, 16 bits each
        std::vector<donut::math::affine3> inverseBind;   // each bone's (MeshData's Bone::inverseBind)
        // Its blend shapes: in `rest`, which move each vertex (SkinParameters.h; ~0: none), and each one's
        // size (BlendShape::scale).
        uint32_t shapeOffset = ~0u;
        std::vector<float> shapeScales;
        uint32_t shapePoints = 0;
    };

    // The most bones a skinned mesh may have (its bone numbers are 16 bits; this keeps a pose's upload small).
    inline constexpr size_t kMaxSkinBones = 1024;

    // A mesh whose vertices the engine writes again while it is drawn (terrain T2: a terrain tile,
    // as it is sculpted): its vertex buffer is the engine's own, in the layout Donut gives its own
    // (position, normal, tangent, texture coordinates), so it can be written after it is made (Donut
    // fixes its own buffers' state for good). Its BLAS is built so it can be built again
    // (MeshLibrary::Build's `rebuildable`).
    struct EditableUpload
    {
        std::shared_ptr<donut::engine::MeshInfo> mesh;
        size_t item = 0;                        // its UploadItem
        nvrhi::BufferHandle vertices;
        uint32_t vertexCount = 0;
        uint32_t positionOffset = ~0u;          // byte offsets (~0: none)
        uint32_t normalOffset = ~0u;
        uint32_t tangentOffset = ~0u;
    };

    // A mesh part's opacity micromaps (performance P4): a Cutout material whose shader says what its
    // Opacity reads (`cutout from`). Found again by its material and first index (a mesh's deforming
    // copies share both, and so share the micromaps).
    struct MicromapUpload
    {
        const donut::engine::Material* material = nullptr;
        uint32_t firstIndex = 0;                // the part's (MeshGeometry::indexOffsetInMesh)
        std::shared_ptr<const MicromapBake> bake;
    };

    // The materials' property blocks: on the GPU, and the CPU's copy of them.
    // Room kept in the properties' buffer, after the materials' blocks, for the scene's decals
    // (decals D1: scene/DecalGrid's PackDecalGrid, written when they change): about 7,000 small
    // decals. More than fit aren't drawn (the Console says so).
    constexpr uint32_t kDecalRoomBytes = 1024 * 1024;

    struct SurfaceUpload
    {
        nvrhi::BufferHandle buffer;
        uint32_t decalsAt = 0;                  // where the decals' room starts in `buffer`, in bytes (0: no buffer)
        std::vector<SurfaceBlock> blocks;
        std::vector<PlacedMaterial> materials;
        bool hair = false;                      // one of them is hair (decision 0029)
        bool skin = false;                      // one of them is skin (its own lighting pass runs: decision 0027)
        std::vector<DeformUpload> deforms;      // the meshes that deform (Deform D2)
        std::vector<EditableUpload> editables;  // the meshes written again while drawn (terrain T2)
        std::vector<MicromapUpload> micromaps;  // the parts with opacity micromaps (P4)
    };

    struct UploadItem
    {
        const MeshData* mesh = nullptr;
        // One per slot of the mesh; empty means "the mesh file's own colours, no textures".
        std::vector<ResolvedMaterial> materials;
        // How many instances draw it (Deform D5: a Per Instance material makes one copy each). A
        // guess is fine: the GPU scene asks for an upload again when it finds more.
        uint32_t instances = 0;
        // Its vertices are written again while it is drawn (terrain T2: a terrain tile): see
        // EditableUpload. (Not for a mesh whose material deforms: that one has its own buffer.)
        bool editable = false;
    };

    // Builds the scene graph in `scene` (freshly constructed), loads every texture the materials
    // use through `textures` (paths are Assets-relative, read from `textureRoot` in Donut's
    // virtual file system), and uploads it all. `uploaded[i]` is Donut's mesh for items[i], for
    // MeshLibrary::IndexOf. Textures that fail to load are left out, with a warning.
    //
    // Each material's values go into `surfaces`, one block per material at its number
    // (shaders/surface/SurfaceProperties.hlsli), laid out from its shader's header in `shaders`; a
    // material whose shader isn't there draws as Standard. Donut's own material only says whether
    // it gives off light (the light list's CPU side reads that).
    // Meshes whose material deforms get their vertex buffers made here (registered in
    // `descriptors`, the scene's bindless table) and are listed in surfaces.deforms.
    // With `micromaps` (a GPU that has opacity micromaps), each part of a Cutout material whose
    // shader names its opacity texture (`cutout from`) gets its micromaps, listed in surfaces.micromaps.
    // `textureFile` (when given) gives the file to load for a texture (its Assets-relative path, and
    // what it holds: colour, data or a normal map): its compressed copy when there is one
    // (assets/TextureCompress.h); else `textureRoot` / the path.
    using TextureFileFor = std::function<std::filesystem::path(const std::string& path, TextureUse use)>;
    // `packedFiles` (when given; texture packing B and C, assets/TexturePack.h) gives, for a material,
    // the packed textures of its single-value maps that are made (a material's one; a terrain's, one a
    // layer): each file to load and the pack it was made from (its maps' channels in it). Maps in none
    // (no pack, not made yet, or packing switched off) are read from their sources, as before.
    struct PackedTexture
    {
        std::filesystem::path file;
        TexturePack pack;
        TexturePackLayout layout;   // where each source went (-1: a uniform metallic, used as its number)
    };
    using PackedTextureFor = std::function<std::vector<PackedTexture>(const ShaderHeader& header, const MaterialValues& values)>;
    void UploadMeshes(nvrhi::IDevice* device, donut::engine::Scene& scene, donut::engine::TextureCache& textures,
        donut::engine::CommonRenderPasses& passes, const std::filesystem::path& textureRoot,
        const SurfaceShaderLibrary& shaders, const std::vector<UploadItem>& items,
        std::vector<const donut::engine::MeshInfo*>& uploaded, SurfaceUpload& surfaces,
        std::vector<std::string>& warnings, donut::engine::DescriptorTableManager* descriptors = nullptr,
        MicromapCache* micromaps = nullptr, const TextureFileFor& textureFile = {}, const PackedTextureFor& packedFile = {});
}
