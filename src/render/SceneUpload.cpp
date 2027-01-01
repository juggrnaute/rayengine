// RayEngine - imported meshes and materials to Donut's scene buffers.
// Copyright (c) 2026 RayEngine contributors.

#include "render/SceneUpload.h"
#include "assets/BlendShapes.h"

#include <donut/engine/DescriptorTableManager.h>
#include "project/AssetMeta.h"
#include "surface/EngineBlock.h"

#include <donut/engine/CommonRenderPasses.h>
#include <donut/engine/Scene.h>
#include <donut/engine/SceneGraph.h>
#include <donut/engine/SceneTypes.h>
#include <donut/engine/TextureCache.h>
#include <algorithm>
#include <map>
#include <array>
#include <cmath>
#include <cstring>
#include <unordered_map>

using namespace donut;
using namespace donut::math;

namespace ray
{
    // One small triangle with one slot, uploaded when there is nothing else (an empty scene).
    static const MeshData& PlaceholderMesh()
    {
        static const MeshData mesh = [] {
            MeshData data;
            data.positions = { float3(0.f, 0.f, 0.f), float3(0.01f, 0.f, 0.f), float3(0.f, 0.01f, 0.f) };
            data.normals = { float3(0.f, 0.f, 1.f), float3(0.f, 0.f, 1.f), float3(0.f, 0.f, 1.f) };
            data.indices = { 0, 1, 2 };
            data.parts = { MeshPart{ 0, 3, 0 } };
            data.slots = { SlotMaterial{ "Placeholder" } };
            data.bounds = box3(float3(0.f), float3(0.01f, 0.01f, 0.f));
            return data;
        }();
        return mesh;
    }

    void UploadMeshes(nvrhi::IDevice* device, engine::Scene& scene, engine::TextureCache& textureCache,
        engine::CommonRenderPasses& passes, const std::filesystem::path& textureRoot, const SurfaceShaderLibrary& shaders,
        const std::vector<UploadItem>& requested, std::vector<const engine::MeshInfo*>& uploaded,
        SurfaceUpload& surfaces, std::vector<std::string>& warnings, engine::DescriptorTableManager* descriptors,
        MicromapCache* micromaps, const TextureFileFor& textureFile, const PackedTextureFor& packedFile)
    {
        surfaces.deforms.clear();
        surfaces.editables.clear();
        surfaces.micromaps.clear();
        // Donut's scene creates its geometry and material buffers only when there is something to
        // put in them, but writes them regardless: an empty scene crashed there (the author,
        // 2026-10-12). So there is always at least one mesh: with nothing requested, a tiny hidden
        // placeholder that no entity places, so it is never drawn or hit. It isn't reported in
        // `uploaded`, which matches `requested` one to one.
        std::vector<UploadItem> items = requested;
        if (items.empty())
            items.push_back({ &PlaceholderMesh(), {} });

        // Textures load synchronously here, so their bindless indices exist before the material
        // constants are written.
        nvrhi::CommandListHandle commandList = device->createCommandList();
        commandList->open();
        std::unordered_map<std::string, std::shared_ptr<engine::LoadedTexture>> loaded;
        // Every 32 new textures, the work so far run and waited for: a texture's mips are made by blits,
        // each holding a sampler until the GPU has run them, and the GPU can see only 2048 samplers at
        // once (a pack's 380 new 2K textures, 2026-11-20: "Failed to grow a descriptor heap", then a
        // crash). A short wait while loading, never during frames.
        size_t sinceFlush = 0;
        auto flush = [&] {
            commandList->close();
            device->executeCommandList(commandList);
            device->waitForIdle();
            device->runGarbageCollection();
            commandList->open();
            sinceFlush = 0;
        };
        auto texture = [&](const std::string& path, bool srgb, bool normal) -> std::shared_ptr<engine::LoadedTexture> {
            if (path.empty())
                return nullptr;
            const std::string key = path + (srgb ? "|srgb" : "|linear");
            if (auto it = loaded.find(key); it != loaded.end())
                return it->second;
            if (++sinceFlush > 32)
                flush();
            std::shared_ptr<engine::LoadedTexture> result =
                textureCache.LoadTextureFromFile(textureFile ? textureFile(path, srgb ? TextureUse::Color : normal ? TextureUse::Normal : TextureUse::Data)
                        : textureRoot / FromUtf8(path),
                    engine::TextureLoadOptions{ engine::SRGBModeFromBool(srgb) }, &passes, commandList);
            if (!result || !result->texture)
            {
                warnings.push_back("Couldn't load texture " + path + " (PNG, TGA and JPG are supported).");
                result = nullptr;
            }
            loaded[key] = result;
            return result;
        };

        std::shared_ptr<engine::SceneGraph> graph = scene.CreateSceneGraph();
        auto root = std::make_shared<engine::SceneGraphNode>();
        root->SetName("Root");
        graph->SetRootNode(root);

        uploaded.clear();
        // Each material's block, placed by its material number once Donut has given the numbers.
        struct Made
        {
            std::shared_ptr<engine::Material> material;
            SurfaceBlock block;
            PlacedMaterial placed;
        };
        std::vector<Made> blocks;
        for (const UploadItem& item : items)
        {
            const MeshData& data = *item.mesh;
            auto buffers = std::make_shared<engine::BufferGroup>();
            buffers->positionData = data.positions;
            buffers->indexData = data.indices;
            buffers->normalData.reserve(data.normals.size());
            for (const float3& n : data.normals)
                buffers->normalData.push_back(vectorToSnorm8(n));
            buffers->texcoord1Data = data.uvs;
            // Tangents for normal maps (MeshTangents.h), packed as Donut packs them: four signed bytes.
            buffers->tangentData.reserve(data.tangents.size());
            for (const float4& t : data.tangents)
                buffers->tangentData.push_back(vectorToSnorm8(t));

            auto mesh = std::make_shared<engine::MeshInfo>();
            mesh->buffers = buffers;
            mesh->objectSpaceBounds = data.bounds;
            mesh->totalIndices = uint32_t(data.indices.size());
            mesh->totalVertices = uint32_t(data.positions.size());

            std::vector<std::shared_ptr<engine::Material>> materials;
            int deformShader = -1;                          // (Deform D2: the first material a part uses whose shader deforms)
            int deformCopies = 1;                           // (D3: its Copies)
            bool deformPerInstance = false;                 // (D5: a copy per instance)
            std::vector<bool> slotUsed(data.slots.size(), false);
            std::vector<bool> slotDeforms(data.slots.size(), false);   // (only those parts' vertices move: DeformVertexMask)
            std::vector<int> slotShader(data.slots.size(), 0);   // (an unused slot's material gets no number from Donut)
            struct OpacitySource
            {
                std::string path;
                uint32_t channel = 3;
                bool invert = false;
            };
            std::vector<OpacitySource> slotOpacity(data.slots.size());   // (P4: the opacity texture a Cutout slot's micromaps come from)
            std::vector<float> slotClip(data.slots.size(), 0.5f);
            // Animation A2: a skinned mesh gets a copy of its vertices per instance (each in its own pose),
            // moved by the skinning pass, instead of a material's Deform (both at once aren't made yet).
            const bool skinned = descriptors && data.Skinned() && data.bones.size() <= kMaxSkinBones;
            if (data.Skinned() && data.bones.size() > kMaxSkinBones)
                warnings.push_back("A mesh with " + std::to_string(data.bones.size()) + " bones is more than skinning takes ("
                    + std::to_string(kMaxSkinBones) + "); it stays in its rest pose.");
            if (skinned)
            {
                deformPerInstance = true;
                deformCopies = std::clamp(int(item.instances), 1, kMaxDeformPerInstance);
                if (item.instances > uint32_t(kMaxDeformPerInstance))
                    warnings.push_back("A skinned mesh is placed " + std::to_string(item.instances) + " times; "
                        + std::to_string(kMaxDeformPerInstance) + " get poses of their own, the rest share them.");
            }
            for (const MeshPart& part : data.parts)
                if (part.slot < slotUsed.size())
                    slotUsed[part.slot] = true;
            for (size_t s = 0; s < data.slots.size(); ++s)
            {
                const ResolvedMaterial resolved = s < item.materials.size() ? item.materials[s] : FromSlotMaterial(data.slots[s]);
                int shaderIndex = shaders.IndexOf(resolved.shader);
                if (shaderIndex < 0)
                {
                    if (!resolved.shader.IsNull() && resolved.shader != kStandardShader)
                        warnings.push_back("Material " + resolved.name + " uses a shader this engine doesn't have ("
                            + resolved.shader.ToString() + "); drawn with Standard.");
                    shaderIndex = shaders.StandardIndex();
                }
                // A Sky shader (lights and sky K3) on a mesh: it has no surface, so the mesh is drawn
                // with Standard, from the material's values by name (a material switched to a sky and
                // back keeps them). Its own block on a mesh would hand Standard the sky's numbers as
                // texture indices, far past the end of the texture table: garbage colours, and on
                // the author's laptop the GPU hung (2026-10-15).
                // A Decal shader's material keeps its own shader and block: Decal components read it
                // (decals D1; without this its block was Standard's and no decal ever showed, 2026-11-14).
                // On a mesh it is drawn plain: RunSurfaceShader gives a decal shader's number the
                // defaults, never Standard run on the decal's block.
                if (shaderIndex >= 0 && !IsSurfaceModel(shaders.Shaders()[size_t(shaderIndex)].header.model)
                    && shaders.Shaders()[size_t(shaderIndex)].header.model != ShadingModel::Decal)
                {
                    warnings.push_back("Material " + resolved.name + " uses the " + ShadingModelName(shaders.Shaders()[size_t(shaderIndex)].header.model)
                        + " shader " + shaders.Shaders()[size_t(shaderIndex)].header.name
                        + ", which is for a Sky or Clouds component, not a mesh; drawn with Standard.");
                    shaderIndex = shaders.StandardIndex();
                }
                const SurfaceShader* shader = shaderIndex >= 0 ? &shaders.Shaders()[size_t(shaderIndex)] : nullptr;

                auto material = std::make_shared<engine::Material>();
                material->name = resolved.name;
                // Cutout (a material that asks for it, with a shader that can): its geometry isn't
                // marked opaque in the BLAS (MeshLibrary), so rays test its Opacity; the rest stay
                // opaque and pay nothing.
                const bool cutout = resolved.surface == SurfaceType::Cutout && shader && shader->header.cutout;
                const bool isDecal = shader && shader->header.model == ShadingModel::Decal;
                if (resolved.surface == SurfaceType::Cutout && shader && !shader->header.cutout && !isDecal)
                    warnings.push_back("Material " + resolved.name + " is Cutout, but its shader " + shader->header.name
                        + " has no Opacity (no `cutout` on its [Shader] line); drawn opaque.");
                // Transparent (glass, S5b): not opaque either, so shadow and bounce rays can pass
                // smooth glass, tinted (SceneAccess.hlsli, RAY_QUERY_PROCEED_THROUGH_GLASS).
                const bool transparent = shader && shader->header.model == ShadingModel::Transparent;
                material->domain = cutout ? engine::MaterialDomain::AlphaTested
                    : transparent ? engine::MaterialDomain::Transmissive : engine::MaterialDomain::Opaque;
                // The shaders read the property block; Donut's material only marks the lights.
                const bool emits = shader && MaterialEmits(shader->header, resolved.values);
                material->emissiveColor = float3(emits ? 1.f : 0.f);
                material->emissiveIntensity = 1.f;
                if (data.uvs.empty() && !resolved.textures.empty())
                    warnings.push_back("Material " + material->name + " has textures, but a mesh using it has no texture "
                        "coordinates (UVs); the textures are ignored there.");

                SurfaceBlock block{};
                if (shader)
                {
                    // Its single-value maps from their packed texture, where it's made (texture packing B):
                    // those slots read it, each at the channel it went into, not inverted (baked in).
                    std::map<std::string, int> packedIndex;   // property -> the packed texture's index
                    MaterialValues values = resolved.values;
                    if (packedFile && !data.uvs.empty())
                        for (const PackedTexture& made : packedFile(shader->header, resolved.values))
                        {
                            const std::string key = made.file.generic_string() + "|packed";
                            std::shared_ptr<engine::LoadedTexture> packed;
                            if (auto it = loaded.find(key); it != loaded.end())
                                packed = it->second;
                            else
                            {
                                if (++sinceFlush > 32)
                                    flush();
                                packed = textureCache.LoadTextureFromFile(made.file,
                                    engine::TextureLoadOptions{ engine::SRGBModeFromBool(false) }, &passes, commandList);
                                if (packed && !packed->texture)
                                    packed = nullptr;
                                loaded[key] = packed;
                            }
                            if (!packed)
                                continue;
                            for (size_t i = 0; i < made.pack.sources.size(); ++i)
                            {
                                const TexturePackSource& source = made.pack.sources[i];
                                const int channel = i < made.layout.channels.size() ? made.layout.channels[i] : int(source.into);
                                if (channel < 0)
                                {
                                    // A uniform metallic: no map; its value as the number the map took over
                                    // (none on a terrain layer, where it's 0 without a map).
                                    values[source.property] = MaterialValue::MakeTexture(Guid());
                                    for (const ShaderProperty& property : shader->header.properties)
                                        if (property.ignoredWith == source.property && property.type == ShaderPropertyType::Float)
                                            values[property.name] = MaterialValue::MakeFloat(std::max(made.layout.metallic, 0.f));
                                    continue;
                                }
                                values[source.property] = MaterialValue::MakeTexture(values[source.property].texture, uint8_t(channel), false);
                                packedIndex[source.property] = int(packed->bindlessDescriptor.Get());
                            }
                        }
                    // What a Cutout's micromaps are baked from: the texture Opacity reads the alpha of, or the opacity map it reads
                    // instead (its own picture, even where it's drawn from a packed one). Only ones the GPU has: else Opacity
                    // reads the fallback, or the other.
                    const auto opacityFrom = [&](const ShaderProperty& property, const std::string& path) {
                        if (!cutout)
                            return;
                        if (!shader->header.opacityMap.empty() && property.name == shader->header.opacityMap)
                        {
                            const MaterialValue map = ValueOf(resolved.values, property);
                            slotOpacity[s] = { path, map.channel, map.invert };
                        }
                        else if (property.name == shader->header.opacityTexture && slotOpacity[s].path.empty())
                            slotOpacity[s] = { path, 3, false };
                    };
                    block = FillSurfaceBlock(shaderIndex, shader->header, values,
                        [&](const ShaderProperty& property, const MaterialValue&) -> int {
                            if (data.uvs.empty())
                                return -1;
                            auto path = resolved.textures.find(property.name);
                            if (const auto found = packedIndex.find(property.name); found != packedIndex.end())
                            {
                                if (path != resolved.textures.end())
                                    opacityFrom(property, path->second);
                                return found->second;
                            }
                            if (path == resolved.textures.end())
                                return -1;
                            std::shared_ptr<engine::LoadedTexture> image = texture(path->second, property.srgb,
                                property.fallback == TextureFallback::FlatNormal);
                            if (!image)
                                return -1;
                            opacityFrom(property, path->second);
                            return int(image->bindlessDescriptor.Get());
                        });
                }
                if (cutout)
                {
                    const float clip = std::clamp(resolved.alphaClip, 0.f, 1.f);
                    std::memcpy(&block[1], &clip, sizeof(float));
                    slotClip[s] = clip;
                }
                else if (isDecal && block.size() > 1)
                {
                    const float clip = DecalAlphaClip(resolved.surface, resolved.alphaClip);   // (a decal's Blend or Cutout)
                    std::memcpy(&block[1], &clip, sizeof(float));
                }
                if (resolved.ignoreSurfaceEffect && !isDecal)
                    block[1] |= kSurfaceIgnoresEffectBit;   // (the Alpha Clip's sign: SurfaceShaders.h)
                PlacedMaterial placed{ 0, shaderIndex < 0 ? 0 : shaderIndex, resolved.material, resolved.values, cutout };
                placed.alphaClip = cutout ? slotClip[s] : 0.f;
                placed.copies = shader && shader->header.deform ? std::clamp(resolved.copies, 1, kMaxDeformCopies) : 1;
                placed.perInstance = shader && shader->header.deform && resolved.perInstance;
                blocks.push_back({ material, block, placed });
                materials.push_back(material);
                slotDeforms[s] = shader && shader->header.deform;
                slotShader[s] = shaderIndex;
                if (deformShader < 0 && shader && shader->header.deform && slotUsed[s] && !skinned)
                {
                    deformShader = shaderIndex;
                    deformCopies = placed.copies;
                    deformPerInstance = placed.perInstance;
                    if (placed.perInstance)
                    {
                        deformCopies = std::clamp(int(item.instances), 1, kMaxDeformPerInstance);
                        if (item.instances > uint32_t(kMaxDeformPerInstance))
                            warnings.push_back("Material " + resolved.name + " is Per Instance on " + std::to_string(item.instances)
                                + " instances; " + std::to_string(kMaxDeformPerInstance) + " get copies of their own, the rest share them "
                                "(their edges won't line up).");
                    }
                }
            }


            for (const MeshPart& part : data.parts)
            {
                auto geometry = std::make_shared<engine::MeshGeometry>();
                geometry->material = materials[part.slot];
                geometry->indexOffsetInMesh = part.firstIndex;
                geometry->numIndices = part.indexCount;
                // Indices address the whole mesh's vertices, so every part starts at vertex 0.
                geometry->vertexOffsetInMesh = 0;
                geometry->numVertices = uint32_t(data.positions.size());
                geometry->objectSpaceBounds = data.bounds;
                mesh->geometries.push_back(geometry);
                // P4: its opacity micromaps, where its material can have them.
                if (micromaps && part.slot < slotOpacity.size() && !slotOpacity[part.slot].path.empty() && !data.uvs.empty()
                    && uint64_t(part.firstIndex) + part.indexCount <= data.indices.size())
                    if (std::shared_ptr<const MicromapBake> bake = micromaps->Get(data.uvs, data.indices.data() + part.firstIndex,
                            part.indexCount / 3, slotOpacity[part.slot].path, slotClip[part.slot],
                            slotOpacity[part.slot].channel, slotOpacity[part.slot].invert))
                        surfaces.micromaps.push_back({ geometry->material.get(), part.firstIndex, std::move(bake) });
            }

            // A deforming mesh (Deform D2, copies D3): its vertex buffer made here, so Donut uses it as
            // it is (it makes one only for a mesh without), writable by the deform pass, with a range
            // for last frame's positions; its rest pose in a second buffer of the same layout, shared
            // by its copies. Copies after the first are meshes of their own (their own geometry
            // entries and BLAS), with the same materials and indices; the GPU scene gives each
            // instance one of them (GpuScene::SetCopies).
            if ((deformShader >= 0 || skinned) && descriptors && !data.positions.empty())
            {
                if (skinned && std::find(slotDeforms.begin(), slotDeforms.end(), true) != slotDeforms.end())
                    warnings.push_back("A skinned mesh has a material whose shader deforms; its vertices follow its bones and "
                        "the shader's Deform is ignored.");
                const int copyCount = std::clamp(deformCopies, 1, deformPerInstance ? kMaxDeformPerInstance : kMaxDeformCopies);
                DeformUpload layout;
                uint64_t size = 0;
                std::array<nvrhi::BufferRange, size_t(engine::VertexAttribute::Count)> ranges{};
                auto append = [&](engine::VertexAttribute attribute, size_t bytes, uint32_t& offset) {
                    nvrhi::BufferRange& range = ranges[size_t(attribute)];
                    range.byteOffset = size;
                    range.byteSize = (bytes + 15) / 16 * 16;   // (16-byte aligned, as Donut lays out its own)
                    offset = uint32_t(size);
                    size += range.byteSize;
                };
                append(engine::VertexAttribute::Position, buffers->positionData.size() * sizeof(float3), layout.positionOffset);
                append(engine::VertexAttribute::PrevPosition, buffers->positionData.size() * sizeof(float3), layout.prevPositionOffset);
                if (!buffers->normalData.empty())
                    append(engine::VertexAttribute::Normal, buffers->normalData.size() * sizeof(uint32_t), layout.normalOffset);
                if (!buffers->tangentData.empty())
                    append(engine::VertexAttribute::Tangent, buffers->tangentData.size() * sizeof(uint32_t), layout.tangentOffset);
                if (!buffers->texcoord1Data.empty())
                    append(engine::VertexAttribute::TexCoord1, buffers->texcoord1Data.size() * sizeof(float2), layout.texCoordOffset);
                std::vector<uint8_t> bytes(size_t(size), 0);
                auto put = [&](uint32_t offset, const void* source, size_t length) {
                    if (offset != ~0u && length)
                        std::memcpy(bytes.data() + offset, source, length);
                };
                put(layout.positionOffset, buffers->positionData.data(), buffers->positionData.size() * sizeof(float3));
                put(layout.prevPositionOffset, buffers->positionData.data(), buffers->positionData.size() * sizeof(float3));
                put(layout.normalOffset, buffers->normalData.data(), buffers->normalData.size() * sizeof(uint32_t));
                put(layout.tangentOffset, buffers->tangentData.data(), buffers->tangentData.size() * sizeof(uint32_t));
                put(layout.texCoordOffset, buffers->texcoord1Data.data(), buffers->texcoord1Data.size() * sizeof(float2));

                // Which vertices each deforming material moves, after the rest pose (in the rest buffer
                // only): its own parts' (a tree's bark and leaves, each by its own Deform); the parts of
                // materials that don't deform keep their vertices as written here.
                std::vector<uint8_t> restBytes = bytes;
                std::vector<DeformUpload::Pass> passes;
                for (size_t s = 0; s < data.slots.size() && !skinned; ++s)
                {
                    if (!slotDeforms[s] || !slotUsed[s] || s >= slotShader.size())
                        continue;
                    std::vector<bool> only(data.slots.size(), false);
                    only[s] = true;
                    DeformUpload::Pass pass;
                    pass.shaderIndex = slotShader[s];
                    pass.material = materials[s];
                    const std::vector<uint32_t> mask = DeformVertexMask(data, only);
                    if (!mask.empty())
                    {
                        pass.maskOffset = uint32_t(restBytes.size());
                        restBytes.resize(restBytes.size() + mask.size() * sizeof(uint32_t));
                        std::memcpy(restBytes.data() + pass.maskOffset, mask.data(), mask.size() * sizeof(uint32_t));
                    }
                    passes.push_back(std::move(pass));
                }
                layout.passes = passes;
                layout.bounds = data.bounds;
                // A skinned mesh's bones and weights, after the rest pose (in the rest buffer only): per
                // vertex, four bone numbers (16 bits each) then four weights (16 bits each, 0 to 1).
                if (skinned)
                {
                    const size_t count = data.positions.size();
                    std::vector<uint32_t> packed(count * 4);
                    for (size_t v = 0; v < count; ++v)
                    {
                        const uint4 b = data.boneIndices[v];
                        const float4 w = data.boneWeights[v];
                        auto unorm16 = [](float x) { return uint32_t(std::lround(std::clamp(x, 0.f, 1.f) * 65535.f)); };
                        packed[v * 4 + 0] = (b.x & 0xFFFF) | ((b.y & 0xFFFF) << 16);
                        packed[v * 4 + 1] = (b.z & 0xFFFF) | ((b.w & 0xFFFF) << 16);
                        packed[v * 4 + 2] = unorm16(w.x) | (unorm16(w.y) << 16);
                        packed[v * 4 + 3] = unorm16(w.z) | (unorm16(w.w) << 16);
                    }
                    restBytes.resize((restBytes.size() + 15) / 16 * 16);
                    layout.skinOffset = uint32_t(restBytes.size());
                    restBytes.resize(restBytes.size() + packed.size() * sizeof(uint32_t));
                    std::memcpy(restBytes.data() + layout.skinOffset, packed.data(), packed.size() * sizeof(uint32_t));
                    layout.skinned = true;
                    layout.inverseBind.reserve(data.bones.size());
                    for (const Bone& bone : data.bones)
                        layout.inverseBind.push_back(bone.inverseBind);
                    if (const PackedShapes shapes = PackShapes(data); !shapes.words.empty())
                    {
                        layout.shapeOffset = uint32_t(restBytes.size());
                        restBytes.resize(restBytes.size() + shapes.words.size() * sizeof(uint32_t));
                        std::memcpy(restBytes.data() + layout.shapeOffset, shapes.words.data(), shapes.words.size() * sizeof(uint32_t));
                        layout.shapePoints = shapes.points;
                        for (size_t i = 0; i < std::min(data.shapes.size(), kMaxBlendShapes); ++i)
                            layout.shapeScales.push_back(data.shapes[i].scale);
                    }
                }

                nvrhi::BufferDesc desc;
                desc.byteSize = restBytes.size();
                desc.debugName = "RestVertices";
                desc.canHaveRawViews = true;
                desc.initialState = nvrhi::ResourceStates::ShaderResource;
                desc.keepInitialState = true;
                nvrhi::BufferHandle rest = device->createBuffer(desc);
                commandList->writeBuffer(rest, restBytes.data(), restBytes.size());
                desc.byteSize = size;
                desc.debugName = "DeformedVertices";
                desc.isVertexBuffer = true;
                desc.canHaveUAVs = true;
                desc.isAccelStructBuildInput = true;

                for (int copy = 0; copy < copyCount; ++copy)
                {
                    std::shared_ptr<engine::MeshInfo> target = mesh;
                    std::shared_ptr<engine::BufferGroup> group = buffers;
                    if (copy > 0)
                    {
                        group = std::make_shared<engine::BufferGroup>();
                        group->indexData = data.indices;
                        target = std::make_shared<engine::MeshInfo>();
                        target->name = mesh->name;
                        target->buffers = group;
                        target->objectSpaceBounds = mesh->objectSpaceBounds;
                        target->totalIndices = mesh->totalIndices;
                        target->totalVertices = mesh->totalVertices;
                        for (const auto& source : mesh->geometries)
                        {
                            auto geometry = std::make_shared<engine::MeshGeometry>();
                            geometry->material = source->material;
                            geometry->indexOffsetInMesh = source->indexOffsetInMesh;
                            geometry->numIndices = source->numIndices;
                            geometry->vertexOffsetInMesh = source->vertexOffsetInMesh;
                            geometry->numVertices = source->numVertices;
                            geometry->objectSpaceBounds = source->objectSpaceBounds;
                            target->geometries.push_back(geometry);
                        }
                        auto copyNode = std::make_shared<engine::SceneGraphNode>();
                        copyNode->SetLeaf(std::make_shared<engine::MeshInstance>(target));
                        graph->Attach(root, copyNode);
                    }
                    group->vertexBufferRanges = ranges;
                    DeformUpload deform = layout;
                    deform.mesh = target;
                    deform.base = mesh;
                    deform.copy = uint32_t(copy);
                    deform.copyCount = uint32_t(copyCount);
                    deform.perInstance = deformPerInstance;
                    deform.vertexCount = uint32_t(data.positions.size());
                    deform.rest = rest;
                    deform.vertices = device->createBuffer(desc);
                    commandList->writeBuffer(deform.vertices, bytes.data(), bytes.size());
                    group->vertexBuffer = deform.vertices;
                    group->vertexBufferDescriptor = std::make_shared<engine::DescriptorHandle>(
                        descriptors->CreateDescriptorHandle(nvrhi::BindingSetItem::RawBuffer_SRV(0, deform.vertices)));
                    surfaces.deforms.push_back(std::move(deform));
                }
                // (Donut's copies of the data are dropped when it makes its buffers; ours are made.)
                std::vector<float3>().swap(buffers->positionData);
                std::vector<uint32_t>().swap(buffers->normalData);
                std::vector<uint32_t>().swap(buffers->tangentData);
                std::vector<float2>().swap(buffers->texcoord1Data);
            }
            else if (item.editable && descriptors && !data.positions.empty())
            {
                // A terrain tile (terrain T2): Donut's layout, in a buffer the engine can write
                // again (Viewer::UpdateSculptedTerrain). Written and read only between frames'
                // uses, so its state returns to ShaderResource after each write.
                EditableUpload editable;
                std::array<nvrhi::BufferRange, size_t(engine::VertexAttribute::Count)> ranges{};
                uint64_t size = 0;
                auto append = [&](engine::VertexAttribute attribute, size_t bytes) {
                    nvrhi::BufferRange& range = ranges[size_t(attribute)];
                    range.byteOffset = size;
                    range.byteSize = (bytes + 15) / 16 * 16;
                    size += range.byteSize;
                    return uint32_t(range.byteOffset);
                };
                editable.positionOffset = append(engine::VertexAttribute::Position, buffers->positionData.size() * sizeof(float3));
                if (!buffers->normalData.empty())
                    editable.normalOffset = append(engine::VertexAttribute::Normal, buffers->normalData.size() * sizeof(uint32_t));
                if (!buffers->tangentData.empty())
                    editable.tangentOffset = append(engine::VertexAttribute::Tangent, buffers->tangentData.size() * sizeof(uint32_t));
                uint32_t texCoordOffset = ~0u;
                if (!buffers->texcoord1Data.empty())
                    texCoordOffset = append(engine::VertexAttribute::TexCoord1, buffers->texcoord1Data.size() * sizeof(float2));
                std::vector<uint8_t> bytes(size_t(size), 0);
                auto put = [&](uint32_t offset, const void* source, size_t length) {
                    if (offset != ~0u && length)
                        std::memcpy(bytes.data() + offset, source, length);
                };
                put(editable.positionOffset, buffers->positionData.data(), buffers->positionData.size() * sizeof(float3));
                put(editable.normalOffset, buffers->normalData.data(), buffers->normalData.size() * sizeof(uint32_t));
                put(editable.tangentOffset, buffers->tangentData.data(), buffers->tangentData.size() * sizeof(uint32_t));
                put(texCoordOffset, buffers->texcoord1Data.data(), buffers->texcoord1Data.size() * sizeof(float2));

                nvrhi::BufferDesc desc;
                desc.byteSize = size;
                desc.debugName = "EditableVertices";
                desc.canHaveRawViews = true;
                desc.isVertexBuffer = true;
                desc.isAccelStructBuildInput = true;
                desc.initialState = nvrhi::ResourceStates::ShaderResource;
                desc.keepInitialState = true;
                editable.vertices = device->createBuffer(desc);
                commandList->writeBuffer(editable.vertices, bytes.data(), bytes.size());
                buffers->vertexBufferRanges = ranges;
                buffers->vertexBuffer = editable.vertices;
                buffers->vertexBufferDescriptor = std::make_shared<engine::DescriptorHandle>(
                    descriptors->CreateDescriptorHandle(nvrhi::BindingSetItem::RawBuffer_SRV(0, editable.vertices)));
                editable.mesh = mesh;
                editable.item = size_t(&item - items.data());
                editable.vertexCount = uint32_t(data.positions.size());
                surfaces.editables.push_back(std::move(editable));
                std::vector<float3>().swap(buffers->positionData);
                std::vector<uint32_t>().swap(buffers->normalData);
                std::vector<uint32_t>().swap(buffers->tangentData);
                std::vector<float2>().swap(buffers->texcoord1Data);
            }

            auto node = std::make_shared<engine::SceneGraphNode>();
            node->SetLeaf(std::make_shared<engine::MeshInstance>(mesh));
            graph->Attach(root, node);
            if (uploaded.size() < requested.size())
                uploaded.push_back(mesh.get());
        }

        commandList->close();
        device->executeCommandList(commandList);
        scene.FinishedLoading(0);

        // The property blocks, at the numbers the shaders find them by (GeometryData.materialIndex).
        // Donut numbers the materials itself when the scene graph is first refreshed (in
        // FinishedLoading), in the order of its own hash table, not the order they were made: a
        // block placed by our own count ended up on another material (every material showed the
        // one edited, 2026-10-14). Unused materials get no number, so only the ones a mesh
        // part uses count.
        std::unordered_map<const engine::Material*, const Made*> byMaterial;
        for (const Made& made : blocks)
            byMaterial[made.material.get()] = &made;
        std::vector<std::pair<uint32_t, SurfaceBlock>> numbered;
        surfaces.materials.clear();
        surfaces.skin = surfaces.hair = false;
        for (const std::shared_ptr<engine::Material>& material : graph->GetMaterials())
            if (auto found = byMaterial.find(material.get()); found != byMaterial.end())
            {
                numbered.push_back({ uint32_t(material->materialID), found->second->block });
                surfaces.materials.push_back(found->second->placed);
                surfaces.materials.back().number = uint32_t(material->materialID);
                const size_t shader = size_t(std::max(found->second->placed.shaderIndex, 0));
                surfaces.skin = surfaces.skin || (shader < shaders.Shaders().size() && shaders.Shaders()[shader].header.model == ShadingModel::Skin);
                surfaces.hair = surfaces.hair || (shader < shaders.Shaders().size() && shaders.Shaders()[shader].header.model == ShadingModel::Hair);
            }
        surfaces.blocks = PlaceSurfaceBlocks(numbered);
        const std::vector<SurfaceBlock>& placed = surfaces.blocks;
        nvrhi::BufferDesc desc;
        desc.byteSize = SurfaceBlockOffset(uint32_t(placed.size())) + kDecalRoomBytes;   // (the engine's block first: Time; the decals' room last)
        surfaces.decalsAt = uint32_t(SurfaceBlockOffset(uint32_t(placed.size())));
        desc.canHaveRawViews = true;
        desc.initialState = nvrhi::ResourceStates::ShaderResource;
        desc.keepInitialState = true;
        desc.debugName = "SurfaceProperties";
        surfaces.buffer = device->createBuffer(desc);
        nvrhi::CommandListHandle blockList = device->createCommandList();
        blockList->open();
        SurfaceBlock frame = {};
        frame[12] = CLOUD_SHADER_NONE;   // (no clouds until the frame writes the block: EngineBlock.h)
        frame[15] = uint32_t(-1);        // (no sky without clouds either)
        blockList->writeBuffer(surfaces.buffer, &frame, sizeof(SurfaceBlock), 0);
        const SurfaceBlock noEffect = NoSurfaceEffectBlock();   // (no Surface Effect until the frame writes its block)
        blockList->writeBuffer(surfaces.buffer, &noEffect, sizeof(SurfaceBlock), kSurfaceEffectOffset);
        const SurfaceBlock noSky = NoSkyDetailBlock();   // (no sky detail until the frame writes the Sky's block)
        blockList->writeBuffer(surfaces.buffer, &noSky, sizeof(SurfaceBlock), kSkyBlockOffset);
        const SurfaceBlock noCompute = NoComputeTexturesBlock();   // (no compute textures until the frame writes their block)
        blockList->writeBuffer(surfaces.buffer, &noCompute, sizeof(SurfaceBlock), kComputeBlockOffset);
        if (!placed.empty())
            blockList->writeBuffer(surfaces.buffer, placed.data(), placed.size() * sizeof(SurfaceBlock), SurfaceBlockOffset(0));
        blockList->close();
        device->executeCommandList(blockList);
    }
}
