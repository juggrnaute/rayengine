// RayEngine - glTF 2.0 import (.gltf and .glb) with cgltf (MIT, bundled with Donut).
// glTF is already Y-up, right-handed and in metres, so no axis conversion is needed.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/MeshImport.h"
#include "assets/MeshBuilder.h"
#include "assets/PackedTextures.h"
#include "assets/Skeleton.h"
#include "assets/TextureCompress.h"
#include "project/AssetMeta.h"

#include <cgltf.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <unordered_map>
#include <cstring>
#include <fstream>
#include <functional>

using namespace donut::math;

namespace ray
{
    // cgltf opens files with fopen, which can't open non-ASCII paths on Windows; read through
    // std::filesystem instead. Also used for a .gltf's external .bin buffers.
    static cgltf_result ReadFile(const cgltf_memory_options*, const cgltf_file_options*, const char* path, cgltf_size* size, void** data)
    {
        std::ifstream file(FromUtf8(path), std::ios::binary | std::ios::ate);
        if (!file)
            return cgltf_result_file_not_found;
        const std::streamsize length = file.tellg();
        file.seekg(0);
        void* buffer = std::malloc(size_t(length > 0 ? length : 1));
        if (!buffer)
            return cgltf_result_out_of_memory;
        if (!file.read(static_cast<char*>(buffer), length))
        {
            std::free(buffer);
            return cgltf_result_io_error;
        }
        *size = cgltf_size(length);
        *data = buffer;
        return cgltf_result_success;
    }

    static void ReleaseFile(const cgltf_memory_options*, const cgltf_file_options*, void* data)
    {
        std::free(data);
    }

    static const char* ResultText(cgltf_result result)
    {
        switch (result)
        {
        case cgltf_result_data_too_short: return "the file is cut short";
        case cgltf_result_unknown_format: return "not a glTF file";
        case cgltf_result_invalid_json: return "invalid JSON";
        case cgltf_result_invalid_gltf: return "invalid glTF";
        case cgltf_result_file_not_found: return "a file it refers to was not found (missing .bin?)";
        case cgltf_result_io_error: return "couldn't read the file";
        case cgltf_result_out_of_memory: return "out of memory";
        case cgltf_result_legacy_gltf: return "glTF 1.0 is not supported; re-export as glTF 2.0";
        default: return "couldn't load it";
        }
    }

    // Whether a picture is inside the file: in one of its buffers (as nearly every .glb's), or as text.
    static bool IsPacked(const cgltf_image& image)
    {
        return image.buffer_view || (image.uri && std::strncmp(image.uri, "data:", 5) == 0);
    }

    static SlotMaterial ToSlot(const cgltf_material& material, size_t index, const cgltf_image* images)
    {
        SlotMaterial slot;
        slot.name = material.name ? material.name : "Material " + std::to_string(index);
        if (material.has_pbr_metallic_roughness)
        {
            const cgltf_pbr_metallic_roughness& pbr = material.pbr_metallic_roughness;
            slot.baseColor = float3(pbr.base_color_factor[0], pbr.base_color_factor[1], pbr.base_color_factor[2]);
            slot.metallic = pbr.metallic_factor;
            slot.roughness = pbr.roughness_factor;
        }
        else
        {
            // glTF's defaults for a material without metallic-roughness values.
            slot.baseColor = float3(1.f);
            slot.metallic = 1.f;
            slot.roughness = 1.f;
        }
        const float strength = material.has_emissive_strength ? material.emissive_strength.emissive_strength : 1.f;
        slot.emissive = float3(material.emissive_factor[0], material.emissive_factor[1], material.emissive_factor[2]) * strength;
        // Its pictures.
        auto link = [&](const char* map, const cgltf_texture_view& view) {
            if (!view.texture)
                return;
            // One inside the file: by which it is (PackedTextures.h).
            if (view.texture->image && IsPacked(*view.texture->image))
            {
                slot.textures.emplace_back(map, kPackedLink + std::to_string(view.texture->image - images));
                return;
            }
            // Only in a format for the web (Basis, WebP): noted, not read.
            if (!view.texture->image || !view.texture->image->uri)
            {
                slot.textures.emplace_back(map, "<not readable>");
                return;
            }
            std::string uri = view.texture->image->uri;
            cgltf_decode_uri(uri.data());
            uri.resize(std::strlen(uri.c_str()));
            slot.textures.emplace_back(map, uri);
        };
        if (material.has_pbr_metallic_roughness)
        {
            link("BaseColor", material.pbr_metallic_roughness.base_color_texture);
            link("MetallicRoughness", material.pbr_metallic_roughness.metallic_roughness_texture);
        }
        link("Normal", material.normal_texture);
        link("Emission", material.emissive_texture);
        return slot;
    }

    static affine3 ToAffine(const float m[16])
    {
        // cgltf gives a column-major matrix for column vectors; Donut uses row vectors.
        affine3 a;
        a.m_linear = float3x3(m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10]);
        a.m_translation = float3(m[12], m[13], m[14]);
        return a;
    }

    namespace
    {
        BoneTransform NodeRest(const cgltf_node& node)
        {
            if (node.has_matrix)
                return MatrixToBone(ToAffine(node.matrix));
            BoneTransform t;
            if (node.has_translation)
                t.translation = float3(node.translation[0], node.translation[1], node.translation[2]);
            if (node.has_rotation)
                t.rotation = float4(node.rotation[0], node.rotation[1], node.rotation[2], node.rotation[3]);
            if (node.has_scale)
                t.scale = float3(node.scale[0], node.scale[1], node.scale[2]);
            return t;
        }

        // The skeleton (animation A1): the skins' joints and the nodes animations move, with every
        // node above them, under an engine root (bone 0, never animated: what parts that follow no
        // bone stay with), parents before children.
        struct GltfSkeleton
        {
            std::vector<const cgltf_node*> nodes;   // [0] null: the root
            std::unordered_map<const cgltf_node*, int32_t> index;

            int32_t BoneAbove(const cgltf_node* node) const
            {
                for (; node; node = node->parent)
                    if (const auto found = index.find(node); found != index.end())
                        return found->second;
                return 0;
            }
        };

        GltfSkeleton FindSkeleton(const cgltf_data* data)
        {
            std::vector<const cgltf_node*> wanted;
            for (size_t s = 0; s < data->skins_count; ++s)
                for (size_t j = 0; j < data->skins[s].joints_count; ++j)
                    wanted.push_back(data->skins[s].joints[j]);
            for (size_t a = 0; a < data->animations_count; ++a)
                for (size_t c = 0; c < data->animations[a].channels_count; ++c)
                    if (data->animations[a].channels[c].target_node && data->animations[a].channels[c].target_path != cgltf_animation_path_type_weights)
                        wanted.push_back(data->animations[a].channels[c].target_node);
            GltfSkeleton skeleton;
            if (wanted.empty())
            {
                // (Blend shapes with no skeleton, a head on its own: the root alone, which stays put, so
                // they move through the same pass as a character's.)
                for (size_t m = 0; m < data->meshes_count; ++m)
                    for (size_t p = 0; p < data->meshes[m].primitives_count; ++p)
                        if (data->meshes[m].primitives[p].targets_count > 0 && skeleton.nodes.empty())
                            skeleton.nodes.push_back(nullptr);
                return skeleton;
            }
            std::vector<const cgltf_node*> all;
            std::unordered_map<const cgltf_node*, bool> seen;
            for (const cgltf_node* node : wanted)
                for (const cgltf_node* n = node; n && !seen[n]; n = n->parent)
                {
                    seen[n] = true;
                    all.push_back(n);
                }
            auto depth = [](const cgltf_node* n) { int d = 0; for (; n->parent; n = n->parent) ++d; return d; };
            std::stable_sort(all.begin(), all.end(), [&](const cgltf_node* a, const cgltf_node* b) {
                const int da = depth(a), db = depth(b);
                return da != db ? da < db : a < b;
            });
            skeleton.nodes.push_back(nullptr);
            for (const cgltf_node* node : all)
            {
                skeleton.index[node] = int32_t(skeleton.nodes.size());
                skeleton.nodes.push_back(node);
            }
            return skeleton;
        }

        // A morph target's name ("Smile"), as the file's targetNames has it.
        std::string ShapeName(const cgltf_mesh& mesh, size_t target)
        {
            const char* name = target < mesh.target_names_count ? mesh.target_names[target] : nullptr;
            return name && *name ? name : "Shape " + std::to_string(target + 1);
        }

        // Morph target `target`'s weight at `time`: a channel's keys each hold all `count` targets'.
        float SampleWeight(const cgltf_animation_sampler& sampler, float time, size_t target, size_t count)
        {
            const cgltf_accessor* input = sampler.input;
            const cgltf_accessor* output = sampler.output;
            if (!input || !output || input->count == 0)
                return 0.f;
            const bool cubic = sampler.interpolation == cgltf_interpolation_type_cubic_spline;
            auto value = [&](size_t key) {
                float v = 0.f;
                cgltf_accessor_read_float(output, (cubic ? key * 3 + 1 : key) * count + target, &v, 1);
                return std::isfinite(v) ? v : 0.f;
            };
            auto at = [&](size_t key) {
                float t = 0.f;
                cgltf_accessor_read_float(input, key, &t, 1);
                return t;
            };
            size_t next = 0;
            while (next < input->count && at(next) <= time)
                ++next;
            if (next == 0 || next == input->count)
                return value(next == 0 ? 0 : input->count - 1);
            if (sampler.interpolation == cgltf_interpolation_type_step)
                return value(next - 1);
            const float t0 = at(next - 1), t1 = at(next);
            const float a = value(next - 1);
            return a + (value(next) - a) * (t1 > t0 ? (time - t0) / (t1 - t0) : 0.f);
        }

        // A channel's value at `time`: `count` floats (3, or 4 for a rotation), between its keys.
        bool SampleChannel(const cgltf_animation_sampler& sampler, float time, int count, float* out)
        {
            const cgltf_accessor* input = sampler.input;
            const cgltf_accessor* output = sampler.output;
            if (!input || !output || input->count == 0)
                return false;
            const bool cubic = sampler.interpolation == cgltf_interpolation_type_cubic_spline;
            auto value = [&](size_t key, float* v) {
                // (A cubic spline's keys hold an in-tangent, the value and an out-tangent: the value, blended straight.)
                cgltf_accessor_read_float(output, cubic ? key * 3 + 1 : key, v, cgltf_size(count));
            };
            float first = 0.f, last = 0.f;
            cgltf_accessor_read_float(input, 0, &first, 1);
            cgltf_accessor_read_float(input, input->count - 1, &last, 1);
            if (input->count == 1 || time <= first)
            {
                value(0, out);
                return true;
            }
            if (time >= last)
            {
                value(input->count - 1, out);
                return true;
            }
            size_t lo = 0, hi = input->count - 1;
            while (hi - lo > 1)
            {
                const size_t mid = (lo + hi) / 2;
                float t = 0.f;
                cgltf_accessor_read_float(input, mid, &t, 1);
                (t <= time ? lo : hi) = mid;
            }
            float t0 = 0.f, t1 = 0.f;
            cgltf_accessor_read_float(input, lo, &t0, 1);
            cgltf_accessor_read_float(input, hi, &t1, 1);
            float a[4] = {}, b[4] = {};
            value(lo, a);
            value(hi, b);
            if (sampler.interpolation == cgltf_interpolation_type_step)
            {
                std::copy(a, a + count, out);
                return true;
            }
            const float f = t1 > t0 ? (time - t0) / (t1 - t0) : 0.f;
            if (count == 4)
            {
                BoneTransform ta, tb;
                ta.rotation = float4(a[0], a[1], a[2], a[3]);
                tb.rotation = float4(b[0], b[1], b[2], b[3]);
                const float4 q = BlendBones(ta, tb, f).rotation;
                out[0] = q.x; out[1] = q.y; out[2] = q.z; out[3] = q.w;
                return true;
            }
            for (int i = 0; i < count; ++i)
                out[i] = a[i] + (b[i] - a[i]) * f;
            return true;
        }
    }

    // A packed picture's bytes (none: it can't be had). `most`: only the first so many, to see what it is.
    static std::vector<uint8_t> PackedBytes(const cgltf_options& options, const cgltf_image& image, size_t most = SIZE_MAX)
    {
        if (image.buffer_view)
        {
            // (Checked against its buffer: a damaged file's can run past the end.)
            const cgltf_buffer_view& view = *image.buffer_view;
            const bool inside = view.data || (view.buffer && view.offset <= view.buffer->size && view.size <= view.buffer->size - view.offset);
            const uint8_t* bytes = inside ? cgltf_buffer_view_data(&view) : nullptr;
            return bytes ? std::vector<uint8_t>(bytes, bytes + std::min<size_t>(image.buffer_view->size, most)) : std::vector<uint8_t>();
        }
        const char* text = image.uri ? std::strstr(image.uri, ";base64,") : nullptr;
        if (!text)
            return {};
        text += 8;
        size_t letters = std::strlen(text);
        while (letters > 0 && text[letters - 1] == '=')
            --letters;
        const size_t size = std::min(letters * 3 / 4, most);
        void* data = nullptr;
        if (size == 0 || cgltf_load_buffer_base64(&options, size, text, &data) != cgltf_result_success)
            return {};
        std::vector<uint8_t> bytes(static_cast<uint8_t*>(data), static_cast<uint8_t*>(data) + size);
        std::free(data);
        return bytes;
    }

    // What to call one: its own name, else the material and map it's used for.
    static std::string PackedName(const cgltf_options& options, const cgltf_data* data, size_t image)
    {
        const std::vector<uint8_t> start = PackedBytes(options, data->images[image], 16);
        if (data->images[image].name && *data->images[image].name)
            return PackedTextureName(data->images[image].name, start);
        const std::string link = kPackedLink + std::to_string(image);
        for (size_t m = 0; m < data->materials_count; ++m)
        {
            const SlotMaterial slot = ToSlot(data->materials[m], m, data->images);
            for (const auto& [map, written] : slot.textures)
                if (written == link)
                    return PackedTextureName(slot.name + "_" + map, start);
        }
        return PackedTextureName("Texture " + std::to_string(image + 1), start);
    }

    bool ReadPackedTexturesGltf(const std::filesystem::path& path, std::vector<EmbeddedTexture>& textures, std::string& error)
    {
        cgltf_options options = {};
        options.file.read = ReadFile;
        options.file.release = ReleaseFile;
        const std::string utf8Path = ToUtf8(path);
        cgltf_data* data = nullptr;
        cgltf_result result = cgltf_parse_file(&options, utf8Path.c_str(), &data);
        if (result != cgltf_result_success)
        {
            error = ResultText(result);
            return false;
        }
        bool any = false;
        for (size_t i = 0; i < data->images_count; ++i)
            any = any || IsPacked(data->images[i]);
        if (any && cgltf_load_buffers(&options, data, utf8Path.c_str()) == cgltf_result_success)
            for (size_t i = 0; i < data->images_count; ++i)
            {
                if (!IsPacked(data->images[i]))
                    continue;
                EmbeddedTexture t;
                t.bytes = PackedBytes(options, data->images[i]);
                if (t.bytes.empty())
                    continue;
                t.name = PackedName(options, data, i);
                t.links.push_back(kPackedLink + std::to_string(i));
                t.readable = CanCompressTexture(t.name);
                textures.push_back(std::move(t));
            }
        cgltf_free(data);
        return true;
    }

    bool ImportGltf(const std::filesystem::path& path, MeshData& mesh, std::string& error, std::vector<std::string>& warnings)
    {
        cgltf_options options = {};
        options.file.read = ReadFile;
        options.file.release = ReleaseFile;

        const std::string utf8Path = ToUtf8(path);
        cgltf_data* data = nullptr;
        cgltf_result result = cgltf_parse_file(&options, utf8Path.c_str(), &data);
        if (result == cgltf_result_success)
            result = cgltf_load_buffers(&options, data, utf8Path.c_str());
        if (result != cgltf_result_success)
        {
            error = ResultText(result);
            cgltf_free(data);
            return false;
        }

        const GltfSkeleton skeleton = FindSkeleton(data);
        std::vector<Bone> bones(skeleton.nodes.size());
        std::vector<bool> bound(bones.size(), false);
        for (size_t b = 1; b < bones.size(); ++b)
        {
            const cgltf_node* node = skeleton.nodes[b];
            bones[b].name = node->name ? node->name : "Bone " + std::to_string(b);
            bones[b].parent = node->parent ? skeleton.BoneAbove(node->parent) : 0;
            bones[b].rest = NodeRest(*node);
        }
        if (!bones.empty())
            bones[0].name = "Root";

        MeshBuilder builder;
        if (!bones.empty())
            builder.SetHasSkin();
        for (size_t i = 0; i < data->materials_count; ++i)
            builder.AddSlot(ToSlot(data->materials[i], i, data->images));
        uint32_t defaultSlot = UINT32_MAX;   // added on first use

        bool skippedPrimitives = false;
        auto addMesh = [&](const cgltf_node& node) {
            // A skinned mesh's vertices are already where its skin binds them (glTF ignores its node's
            // transform); any other is placed by its node, and follows the bone above it (else the root).
            const cgltf_skin* skin = node.skin;
            float world[16];
            cgltf_node_transform_world(&node, world);
            builder.SetTransform(skin ? affine3::identity() : ToAffine(world));
            builder.BeginObject(node.name ? node.name : (node.mesh && node.mesh->name ? node.mesh->name : ""),
                skin ? float3(0.f) : float3(world[12], world[13], world[14]));
            std::vector<int32_t> jointBone;
            if (skin)
                for (size_t j = 0; j < skin->joints_count; ++j)
                {
                    const auto found = skeleton.index.find(skin->joints[j]);
                    const int32_t bone = found != skeleton.index.end() ? found->second : 0;
                    jointBone.push_back(bone);
                    if (bone > 0 && !bound[size_t(bone)] && skin->inverse_bind_matrices)
                    {
                        float m[16];
                        cgltf_accessor_read_float(skin->inverse_bind_matrices, j, m, 16);
                        bones[size_t(bone)].inverseBind = ToAffine(m);
                        bound[size_t(bone)] = true;
                    }
                }
            const int32_t rigidBone = skin || bones.empty() ? 0 : skeleton.BoneAbove(&node);

            for (size_t p = 0; p < node.mesh->primitives_count; ++p)
            {
                const cgltf_primitive& primitive = node.mesh->primitives[p];
                if (primitive.type != cgltf_primitive_type_triangles)
                {
                    skippedPrimitives = true;
                    continue;
                }
                const cgltf_accessor* positions = nullptr;
                const cgltf_accessor* normals = nullptr;
                const cgltf_accessor* uvs = nullptr;
                const cgltf_accessor* joints = nullptr;
                const cgltf_accessor* jointWeights = nullptr;
                for (size_t a = 0; a < primitive.attributes_count; ++a)
                {
                    const cgltf_attribute& attribute = primitive.attributes[a];
                    if (attribute.type == cgltf_attribute_type_position) positions = attribute.data;
                    else if (attribute.type == cgltf_attribute_type_normal) normals = attribute.data;
                    else if (attribute.type == cgltf_attribute_type_texcoord && attribute.index == 0) uvs = attribute.data;
                    else if (attribute.type == cgltf_attribute_type_joints && attribute.index == 0) joints = attribute.data;
                    else if (attribute.type == cgltf_attribute_type_weights && attribute.index == 0) jointWeights = attribute.data;
                }
                if (!positions)
                    continue;
                if (uvs)
                    builder.SetHasUvs();

                uint32_t slot;
                if (primitive.material)
                    slot = uint32_t(primitive.material - data->materials);
                else
                {
                    if (defaultSlot == UINT32_MAX)
                        defaultSlot = builder.AddSlot(SlotMaterial{ "Default" });
                    slot = defaultSlot;
                }

                // Its blend shapes (morph targets): each vertex's change at weight 1.
                uint32_t firstPoint = MeshBuilder::kNoPoint;
                if (primitive.targets_count > 0)
                {
                    firstPoint = builder.AddPoints(uint32_t(positions->count));
                    for (size_t t = 0; t < primitive.targets_count; ++t)
                    {
                        const cgltf_accessor* moved = nullptr;
                        const cgltf_accessor* turned = nullptr;
                        for (size_t a = 0; a < primitive.targets[t].attributes_count; ++a)
                        {
                            const cgltf_attribute& attribute = primitive.targets[t].attributes[a];
                            if (attribute.type == cgltf_attribute_type_position) moved = attribute.data;
                            else if (attribute.type == cgltf_attribute_type_normal) turned = attribute.data;
                        }
                        if (!moved)
                            continue;
                        const std::string name = ShapeName(*node.mesh, t);
                        for (size_t v = 0; v < std::min(moved->count, positions->count); ++v)
                        {
                            float3 position(0.f), normal(0.f);
                            cgltf_accessor_read_float(moved, v, &position.x, 3);
                            if (turned)
                                cgltf_accessor_read_float(turned, v, &normal.x, 3);
                            builder.AddShapeOffset(name, firstPoint + uint32_t(v), position, turned ? &normal : nullptr);
                        }
                    }
                }

                auto vertex = [&](size_t index) {
                    MeshBuilder::Vertex v;
                    if (firstPoint != MeshBuilder::kNoPoint)
                        v.point = firstPoint + uint32_t(index);
                    cgltf_accessor_read_float(positions, index, &v.position.x, 3);
                    v.normal = float3(0.f);   // no normals: the builder uses flat ones (glTF's rule)
                    if (normals)
                        cgltf_accessor_read_float(normals, index, &v.normal.x, 3);
                    if (uvs)
                        cgltf_accessor_read_float(uvs, index, &v.uv.x, 2);
                    if (bones.empty())
                        return v;
                    v.bones = uint4(uint32_t(rigidBone), 0, 0, 0);
                    v.weights = float4(1.f, 0.f, 0.f, 0.f);
                    if (skin && joints && jointWeights)
                    {
                        cgltf_uint j[4] = {};
                        float w[4] = {};
                        cgltf_accessor_read_uint(joints, index, j, 4);
                        cgltf_accessor_read_float(jointWeights, index, w, 4);
                        uint32_t ids[4] = {};
                        float sum = 0.f;
                        for (int k = 0; k < 4; ++k)
                        {
                            const bool known = j[k] < jointBone.size() && w[k] > 0.f;
                            ids[k] = known ? uint32_t(jointBone[j[k]]) : 0u;
                            w[k] = known ? w[k] : 0.f;
                            sum += w[k];
                        }
                        if (sum > 0.f)
                        {
                            v.bones = uint4(ids[0], ids[1], ids[2], ids[3]);
                            v.weights = float4(w[0], w[1], w[2], w[3]) / sum;
                        }
                    }
                    return v;
                };
                const size_t count = primitive.indices ? primitive.indices->count : positions->count;
                for (size_t t = 0; t + 2 < count; t += 3)
                {
                    size_t corner[3];
                    for (size_t c = 0; c < 3; ++c)
                        corner[c] = primitive.indices ? cgltf_accessor_read_index(primitive.indices, t + c) : t + c;
                    if (corner[0] >= positions->count || corner[1] >= positions->count || corner[2] >= positions->count)
                        continue;
                    builder.AddTriangle(slot, vertex(corner[0]), vertex(corner[1]), vertex(corner[2]));
                }
            }
        };

        // Walk the default scene (or every root node if the file has no scenes).
        std::function<void(const cgltf_node&)> visit = [&](const cgltf_node& node) {
            if (node.mesh)
                addMesh(node);
            for (size_t c = 0; c < node.children_count; ++c)
                visit(*node.children[c]);
        };
        const cgltf_scene* scene = data->scene ? data->scene : (data->scenes_count ? &data->scenes[0] : nullptr);
        if (scene)
        {
            for (size_t n = 0; n < scene->nodes_count; ++n)
                visit(*scene->nodes[n]);
        }
        else
        {
            for (size_t n = 0; n < data->nodes_count; ++n)
                if (!data->nodes[n].parent)
                    visit(data->nodes[n]);
        }
        // Bones no skin binds (followed by rigid parts): their own place at rest, in the mesh's space.
        if (!bones.empty())
        {
            std::vector<affine3> restToMesh(bones.size(), affine3::identity());
            for (size_t b = 1; b < bones.size(); ++b)
            {
                restToMesh[b] = BoneMatrix(bones[b].rest) * restToMesh[size_t(bones[b].parent)];
                if (!bound[b])
                    bones[b].inverseBind = inverse(restToMesh[b]);
            }
        }

        // Its animations: each bone sampled 30 times a second.
        std::vector<AnimationClip> clips;
        const std::string fileName = ToUtf8(path.stem());
        for (size_t a = 0; a < data->animations_count && !bones.empty(); ++a)
        {
            const cgltf_animation& animation = data->animations[a];
            float length = 0.f;
            for (size_t s = 0; s < animation.samplers_count; ++s)
                if (const cgltf_accessor* input = animation.samplers[s].input; input && input->count > 0)
                {
                    float last = 0.f;
                    cgltf_accessor_read_float(input, input->count - 1, &last, 1);
                    length = std::max(length, last);
                }
            AnimationClip clip;
            clip.name = animation.name && *animation.name ? animation.name
                : (data->animations_count == 1 ? fileName : fileName + " " + std::to_string(a + 1));
            clip.frameCount = uint32_t(std::lround(double(length) * double(clip.frameRate))) + 1;
            clip.frames.resize(size_t(clip.frameCount) * bones.size());
            for (uint32_t f = 0; f < clip.frameCount; ++f)
            {
                BoneTransform* frame = &clip.frames[size_t(f) * bones.size()];
                for (size_t b = 0; b < bones.size(); ++b)
                    frame[b] = bones[b].rest;
                const float time = float(f) / clip.frameRate;
                for (size_t c = 0; c < animation.channels_count; ++c)
                {
                    const cgltf_animation_channel& channel = animation.channels[c];
                    const auto found = channel.target_node ? skeleton.index.find(channel.target_node) : skeleton.index.end();
                    if (found == skeleton.index.end() || !channel.sampler)
                        continue;
                    BoneTransform& t = frame[size_t(found->second)];
                    float v[4] = {};
                    switch (channel.target_path)
                    {
                    case cgltf_animation_path_type_translation:
                        if (SampleChannel(*channel.sampler, time, 3, v)) t.translation = float3(v[0], v[1], v[2]);
                        break;
                    case cgltf_animation_path_type_rotation:
                        if (SampleChannel(*channel.sampler, time, 4, v)) t.rotation = normalize(float4(v[0], v[1], v[2], v[3]));
                        break;
                    case cgltf_animation_path_type_scale:
                        if (SampleChannel(*channel.sampler, time, 3, v)) t.scale = float3(v[0], v[1], v[2]);
                        break;
                    default:
                        break;
                    }
                }
            }
            // The blend shapes it moves, at the same moments.
            std::vector<std::vector<float>> tracks;
            for (size_t c = 0; c < animation.channels_count; ++c)
            {
                const cgltf_animation_channel& channel = animation.channels[c];
                if (channel.target_path != cgltf_animation_path_type_weights || !channel.target_node || !channel.target_node->mesh || !channel.sampler)
                    continue;
                const cgltf_mesh& target = *channel.target_node->mesh;
                const size_t count = target.primitives_count ? target.primitives[0].targets_count : 0;
                for (size_t t = 0; t < count; ++t)
                {
                    const std::string name = ShapeName(target, t);
                    if (std::find(clip.shapes.begin(), clip.shapes.end(), name) != clip.shapes.end())
                        continue;
                    std::vector<float> track(clip.frameCount);
                    bool moves = false;
                    for (uint32_t f = 0; f < clip.frameCount; ++f)
                    {
                        track[f] = SampleWeight(*channel.sampler, float(f) / clip.frameRate, t, count);
                        moves = moves || std::abs(track[f]) > 1e-4f;
                    }
                    if (!moves)
                        continue;
                    clip.shapes.push_back(name);
                    tracks.push_back(std::move(track));
                }
            }
            for (uint32_t f = 0; f < clip.frameCount; ++f)
                for (const std::vector<float>& track : tracks)
                    clip.shapeFrames.push_back(track[f]);
            clips.push_back(std::move(clip));
        }
        {
            std::vector<std::string> packed;
            for (size_t p = 0; p < data->images_count; ++p)
                if (IsPacked(data->images[p]))
                    packed.push_back(PackedName(options, data, p));
            if (std::string note = PackedTexturesNote(path, packed); !note.empty())
                warnings.push_back(std::move(note));
        }
        cgltf_free(data);

        if (skippedPrimitives)
            warnings.push_back("skipped lines, points or strips (only triangle lists are imported)");
        mesh = builder.Finish();
        if (!mesh.indices.empty() || !clips.empty())
        {
            mesh.bones = std::move(bones);
            mesh.clips = std::move(clips);
        }
        if (mesh.indices.empty())
        {
            mesh.boneIndices.clear();
            mesh.boneWeights.clear();
        }
        return true;
    }
}
