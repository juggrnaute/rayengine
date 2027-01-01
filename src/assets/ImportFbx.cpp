// RayEngine - FBX import with ufbx (MIT, external/ufbx). ufbx converts the file to the engine's
// convention (Y-up, right-handed, metres) whatever axes and units it was exported with, so a
// Blender export arrives standing upright at the right size.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/MeshImport.h"
#include "assets/MeshBuilder.h"
#include "assets/PackedTextures.h"
#include "assets/TextureCompress.h"
#include "project/AssetMeta.h"

#include <ufbx.h>
#include <algorithm>
#include <cstring>
#include <cmath>
#include <unordered_map>

using namespace donut::math;

namespace ray
{
    static float3 ToFloat3(const ufbx_vec3& v) { return float3(float(v.x), float(v.y), float(v.z)); }

    static affine3 ToAffine(const ufbx_matrix& m)
    {
        // ufbx's columns are the basis vectors and the translation; Donut uses row vectors.
        affine3 a;
        a.m_linear = float3x3(ToFloat3(m.cols[0]), ToFloat3(m.cols[1]), ToFloat3(m.cols[2]));
        a.m_translation = ToFloat3(m.cols[3]);
        return a;
    }

    // How a material's link to a picture is written down: its path as the file has it, or, for one packed
    // inside with no name, "*" and which. "": neither.
    static std::string TextureLink(const ufbx_texture* t)
    {
        const ufbx_string& file = t->relative_filename.length ? t->relative_filename : t->filename;
        if (file.length)
            return std::string(file.data, file.length);
        return t->content.size ? kPackedLink + std::to_string(t->typed_id) : std::string();
    }

    static SlotMaterial ToSlot(const ufbx_material* material)
    {
        SlotMaterial slot;
        if (!material)
        {
            slot.name = "Default";
            return slot;
        }
        slot.name = material->name.length ? std::string(material->name.data, material->name.length) : "Material";
        const ufbx_material_pbr_maps& pbr = material->pbr;
        if (pbr.base_color.has_value)
            slot.baseColor = ToFloat3(pbr.base_color.value_vec3) * (pbr.base_factor.has_value ? float(pbr.base_factor.value_real) : 1.f);
        if (pbr.roughness.has_value)
            slot.roughness = std::clamp(float(pbr.roughness.value_real), 0.f, 1.f);
        if (pbr.metalness.has_value)
            slot.metallic = std::clamp(float(pbr.metalness.value_real), 0.f, 1.f);
        if (pbr.emission_color.has_value)
            slot.emissive = ToFloat3(pbr.emission_color.value_vec3) * (pbr.emission_factor.has_value ? float(pbr.emission_factor.value_real) : 1.f);
        // Its pictures, as the file links them (a texture made of layers or a procedure: none).
        auto link = [&](const char* map, const ufbx_material_map& source) {
            const ufbx_texture* t = source.texture;
            if (!t || t->type != UFBX_TEXTURE_FILE)
                return;
            const std::string path = TextureLink(t);
            if (path.empty())
            {
                slot.textures.emplace_back(map, "<not readable>");
                return;
            }
            for (const auto& [m, p] : slot.textures)
                if (p == path && std::string(m) != "BaseColor")
                    return;   // (one picture for two maps: roughness read from the specular map, say)
            slot.textures.emplace_back(map, path);
        };
        link("BaseColor", pbr.base_color);
        link("Normal", pbr.normal_map.texture ? pbr.normal_map : material->fbx.normal_map);
        link("Specular", pbr.specular_color);
        link("Roughness", pbr.roughness);
        link("Metalness", pbr.metalness);
        link("Emission", pbr.emission_color);
        // (The older kind of material, Phong's and Lambert's, keeps its cut-out map as its transparent colour:
        // most characters' hair cards and lashes.)
        link("Opacity", pbr.opacity.texture ? pbr.opacity
            : material->fbx.transparency_color.texture ? material->fbx.transparency_color : material->fbx.transparency_factor);
        return slot;
    }

    static BoneTransform ToBone(const ufbx_transform& t)
    {
        BoneTransform b;
        b.translation = ToFloat3(t.translation);
        b.rotation = float4(float(t.rotation.x), float(t.rotation.y), float(t.rotation.z), float(t.rotation.w));
        b.scale = ToFloat3(t.scale);
        return b;
    }

    namespace
    {
        // The skeleton (animation A1): the nodes skins bind to (or, in a file of animations only, its
        // bones), and every node above them up to the root (whose transform carries the file's axis
        // and unit conversion), parents before children.
        struct FbxSkeleton
        {
            std::vector<const ufbx_node*> nodes;
            std::unordered_map<const ufbx_node*, int32_t> index;

            int32_t BoneAbove(const ufbx_node* node) const
            {
                for (; node; node = node->parent)
                    if (const auto found = index.find(node); found != index.end())
                        return found->second;
                return -1;
            }
        };

        FbxSkeleton FindSkeleton(const ufbx_scene* scene)
        {
            std::vector<const ufbx_node*> wanted;
            for (size_t s = 0; s < scene->skin_deformers.count; ++s)
                for (size_t c = 0; c < scene->skin_deformers.data[s]->clusters.count; ++c)
                    if (const ufbx_node* bone = scene->skin_deformers.data[s]->clusters.data[c]->bone_node)
                        wanted.push_back(bone);
            // (Bones no skin binds to: the rest of a rig, or a file of animations only.)
            for (size_t n = 0; n < scene->nodes.count; ++n)
                if (scene->nodes.data[n]->bone)
                    wanted.push_back(scene->nodes.data[n]);
            FbxSkeleton skeleton;
            if (wanted.empty())
                return skeleton;
            std::vector<const ufbx_node*> all;
            std::unordered_map<const ufbx_node*, bool> seen;
            for (const ufbx_node* node : wanted)
                for (const ufbx_node* n = node; n && !seen[n]; n = n->parent)
                {
                    seen[n] = true;
                    all.push_back(n);
                }
            std::stable_sort(all.begin(), all.end(), [](const ufbx_node* a, const ufbx_node* b) {
                return a->node_depth != b->node_depth ? a->node_depth < b->node_depth : a->typed_id < b->typed_id;
            });
            for (const ufbx_node* node : all)
            {
                skeleton.index[node] = int32_t(skeleton.nodes.size());
                skeleton.nodes.push_back(node);
            }
            return skeleton;
        }
    }

    // A blend shape's name, without the deformer's that some programs put before it ("blendShape1.Smile").
    static std::string ShapeName(const ufbx_blend_channel* channel)
    {
        std::string name(channel->name.data, channel->name.length);
        if (name.empty() && channel->target_shape)
            name.assign(channel->target_shape->name.data, channel->target_shape->name.length);
        if (const size_t dot = name.find_last_of('.'); dot != std::string::npos && dot + 1 < name.size())
            name = name.substr(dot + 1);
        return name.empty() ? "Shape" : name;
    }

    // The names of the pictures packed inside, one each (a file links one picture from many materials).
    static std::vector<std::pair<const ufbx_texture*, std::vector<const ufbx_texture*>>> PackedPictures(const ufbx_scene* scene)
    {
        std::vector<std::pair<const ufbx_texture*, std::vector<const ufbx_texture*>>> pictures;
        for (size_t i = 0; i < scene->textures.count; ++i)
        {
            const ufbx_texture* t = scene->textures.data[i];
            if (t->type != UFBX_TEXTURE_FILE || !t->content.size)
                continue;
            auto same = std::find_if(pictures.begin(), pictures.end(), [&](const auto& p) {
                return p.first->content.size == t->content.size
                    && (p.first->content.data == t->content.data || std::memcmp(p.first->content.data, t->content.data, t->content.size) == 0);
            });
            if (same == pictures.end())
                same = pictures.insert(pictures.end(), { t, {} });
            same->second.push_back(t);
        }
        return pictures;
    }

    static std::vector<uint8_t> BytesOf(const ufbx_blob& blob, size_t most = SIZE_MAX)
    {
        const uint8_t* data = static_cast<const uint8_t*>(blob.data);
        return std::vector<uint8_t>(data, data + std::min(blob.size, most));
    }

    // What to call a packed picture: its own file name, else the material and map it's used for.
    static std::string PackedName(const ufbx_scene* scene, const ufbx_texture* t)
    {
        const ufbx_string& file = t->relative_filename.length ? t->relative_filename : t->filename;
        if (file.length)
            return PackedTextureName(std::string(file.data, file.length), BytesOf(t->content, 16));
        for (size_t m = 0; m < scene->materials.count; ++m)
            for (const auto& [map, link] : ToSlot(scene->materials.data[m]).textures)
                if (link == TextureLink(t))
                    return PackedTextureName(ToSlot(scene->materials.data[m]).name + "_" + map, BytesOf(t->content, 16));
        const std::string own(t->name.data, t->name.length);
        return PackedTextureName(own.empty() ? "Texture " + std::to_string(t->typed_id + 1) : own, BytesOf(t->content, 16));
    }

    bool ReadPackedTexturesFbx(const std::filesystem::path& path, std::vector<EmbeddedTexture>& textures, std::string& error)
    {
        ufbx_load_opts options = {};
        options.ignore_geometry = true;
        options.ignore_animation = true;
        ufbx_error ufbxError = {};
        ufbx_scene* scene = ufbx_load_file(ToUtf8(path).c_str(), &options, &ufbxError);
        if (!scene)
        {
            error = std::string(ufbxError.description.data, ufbxError.description.length);
            return false;
        }
        for (const auto& [picture, users] : PackedPictures(scene))
        {
            EmbeddedTexture t;
            t.bytes = BytesOf(picture->content);
            t.name = PackedName(scene, picture);
            for (const ufbx_texture* user : users)
                if (const std::string link = TextureLink(user); std::find(t.links.begin(), t.links.end(), link) == t.links.end())
                    t.links.push_back(link);
            t.readable = CanCompressTexture(t.name);
            textures.push_back(std::move(t));
        }
        ufbx_free_scene(scene);
        return true;
    }

    bool ImportFbx(const std::filesystem::path& path, MeshData& mesh, std::string& error, std::vector<std::string>& warnings)
    {
        ufbx_load_opts options = {};
        options.target_axes = ufbx_axes_right_handed_y_up;
        options.target_unit_meters = 1.0;
        options.space_conversion = UFBX_SPACE_CONVERSION_TRANSFORM_ROOT;
        options.generate_missing_normals = true;

        ufbx_error ufbxError = {};
        const std::string utf8Path = ToUtf8(path);   // ufbx opens UTF-8 paths correctly on Windows
        ufbx_scene* scene = ufbx_load_file(utf8Path.c_str(), &options, &ufbxError);
        if (!scene)
        {
            error = std::string(ufbxError.description.data, ufbxError.description.length);
            return false;
        }

        const FbxSkeleton skeleton = FindSkeleton(scene);
        std::vector<Bone> bones(skeleton.nodes.size());
        for (size_t b = 0; b < skeleton.nodes.size(); ++b)
        {
            const ufbx_node* node = skeleton.nodes[b];
            bones[b].name = node->name.length ? std::string(node->name.data, node->name.length) : (node->is_root ? "Root" : "Bone " + std::to_string(b));
            bones[b].parent = node->parent ? skeleton.BoneAbove(node->parent) : -1;
            bones[b].rest = ToBone(node->local_transform);
        }
        // Blend shapes with no skeleton (a head on its own): one bone that stays put, so they move through
        // the same pass as a character's.
        const bool onlyShapes = bones.empty() && scene->blend_channels.count > 0;
        if (onlyShapes)
            bones.push_back({ "Root" });
        std::vector<bool> bound(bones.size(), false);

        MeshBuilder builder;
        if (!bones.empty())
            builder.SetHasSkin();
        std::unordered_map<const ufbx_material*, uint32_t> slots;
        auto slotFor = [&](const ufbx_material* material) {
            auto [it, inserted] = slots.try_emplace(material, 0);
            if (inserted)
                it->second = builder.AddSlot(ToSlot(material));
            return it->second;
        };

        bool inBetweens = false;
        std::vector<uint32_t> triangles;
        for (size_t n = 0; n < scene->nodes.count; ++n)
        {
            const ufbx_node* node = scene->nodes.data[n];
            const ufbx_mesh* source = node->mesh;
            if (!source || !node->visible)
                continue;
            builder.SetTransform(ToAffine(node->geometry_to_world));
            builder.BeginObject(node->name.length ? std::string(node->name.data, node->name.length) : std::string(),
                ToFloat3(node->node_to_world.cols[3]));
            if (source->vertex_uv.exists)
                builder.SetHasUvs();
            // Its skin: each cluster's bone, and the bind (from the mesh's space, as baked here, to the
            // bone's). A mesh without one, under a bone (a helmet on a head), follows that bone whole.
            const ufbx_skin_deformer* skin = source->skin_deformers.count ? source->skin_deformers.data[0] : nullptr;
            std::vector<int32_t> clusterBone;
            if (skin)
            {
                const ufbx_matrix worldToGeometry = ufbx_matrix_invert(&node->geometry_to_world);
                for (size_t c = 0; c < skin->clusters.count; ++c)
                {
                    const ufbx_skin_cluster* cluster = skin->clusters.data[c];
                    const auto found = cluster->bone_node ? skeleton.index.find(cluster->bone_node) : skeleton.index.end();
                    const int32_t bone = found != skeleton.index.end() ? found->second : -1;
                    clusterBone.push_back(bone);
                    if (bone >= 0 && !bound[size_t(bone)])
                    {
                        const ufbx_matrix meshToBone = ufbx_matrix_mul(&cluster->geometry_to_bone, &worldToGeometry);
                        bones[size_t(bone)].inverseBind = ToAffine(meshToBone);
                        bound[size_t(bone)] = true;
                    }
                }
            }
            const int32_t rigidBone = skin ? -1 : skeleton.BoneAbove(node);

            // Its blend shapes: each channel's last shape (one part way, an in-between, is left out).
            uint32_t firstPoint = MeshBuilder::kNoPoint;
            for (size_t d = 0; d < source->blend_deformers.count; ++d)
                for (size_t c = 0; c < source->blend_deformers.data[d]->channels.count; ++c)
                {
                    const ufbx_blend_channel* channel = source->blend_deformers.data[d]->channels.data[c];
                    const ufbx_blend_shape* shape = channel->target_shape;
                    if (!shape)
                        continue;
                    if (channel->keyframes.count > 1)
                        inBetweens = true;
                    if (firstPoint == MeshBuilder::kNoPoint)
                        firstPoint = builder.AddPoints(uint32_t(source->num_vertices));
                    const std::string name = ShapeName(channel);
                    // (Some programs write the normals' changes as all zeros: the same as not writing them.)
                    bool normals = false;
                    if (shape->normal_offsets.count == shape->num_offsets)
                        for (size_t o = 0; o < shape->num_offsets && !normals; ++o)
                        {
                            const ufbx_vec3 n = shape->normal_offsets.data[o];
                            normals = n.x != 0.0 || n.y != 0.0 || n.z != 0.0;
                        }
                    for (size_t o = 0; o < shape->num_offsets; ++o)
                    {
                        const uint32_t vertex = shape->offset_vertices.data[o];
                        if (vertex >= source->num_vertices)
                            continue;
                        const float3 normal = normals ? ToFloat3(shape->normal_offsets.data[o]) : float3(0.f);
                        builder.AddShapeOffset(name, firstPoint + vertex, ToFloat3(shape->position_offsets.data[o]), normals ? &normal : nullptr);
                    }
                }

            // Materials can be assigned per instance (node) or on the mesh itself.
            const ufbx_material_list& materials = node->materials.count ? node->materials : source->materials;

            triangles.resize(source->max_face_triangles * 3);
            for (size_t f = 0; f < source->faces.count; ++f)
            {
                const ufbx_face face = source->faces.data[f];
                uint32_t materialIndex = source->face_material.count ? source->face_material.data[f] : 0;
                const ufbx_material* material = materialIndex < materials.count ? materials.data[materialIndex] : nullptr;
                const uint32_t slot = slotFor(material);

                const uint32_t count = ufbx_triangulate_face(triangles.data(), triangles.size(), source, face);
                for (uint32_t t = 0; t < count; ++t)
                {
                    MeshBuilder::Vertex corners[3];
                    for (int c = 0; c < 3; ++c)
                    {
                        const uint32_t index = triangles[t * 3 + uint32_t(c)];
                        MeshBuilder::Vertex& v = corners[c];
                        if (firstPoint != MeshBuilder::kNoPoint)
                            v.point = firstPoint + source->vertex_indices.data[index];
                        v.position = ToFloat3(source->vertex_position.values.data[source->vertex_position.indices.data[index]]);
                        if (source->vertex_normal.exists)
                            v.normal = ToFloat3(source->vertex_normal.values.data[source->vertex_normal.indices.data[index]]);
                        else
                            v.normal = float3(0.f);
                        if (source->vertex_uv.exists)
                        {
                            const ufbx_vec2 uv = source->vertex_uv.values.data[source->vertex_uv.indices.data[index]];
                            v.uv = float2(float(uv.x), 1.f - float(uv.y));   // FBX's V points up; ours points down
                        }
                        if (skin)
                        {
                            // Its four strongest bones (ufbx sorts them), made to sum to 1.
                            const uint32_t vertex = source->vertex_indices.data[index];
                            const ufbx_skin_vertex sv = vertex < skin->vertices.count ? skin->vertices.data[vertex] : ufbx_skin_vertex{};
                            uint32_t ids[4] = {};
                            float w[4] = {};
                            float sum = 0.f;
                            for (uint32_t k = 0, used = 0; k < sv.num_weights && used < 4; ++k)
                            {
                                const ufbx_skin_weight weight = skin->weights.data[sv.weight_begin + k];
                                const int32_t bone = weight.cluster_index < clusterBone.size() ? clusterBone[weight.cluster_index] : -1;
                                if (bone < 0 || !(weight.weight > 0.0))
                                    continue;
                                ids[used] = uint32_t(bone);
                                w[used] = float(weight.weight);
                                sum += w[used];
                                ++used;
                            }
                            if (sum > 0.f)
                            {
                                v.bones = uint4(ids[0], ids[1], ids[2], ids[3]);
                                v.weights = float4(w[0], w[1], w[2], w[3]) / sum;
                            }
                            else
                            {
                                // (No weights: with the bone the mesh hangs under, else the root.)
                                v.bones = uint4(uint32_t(std::max(skeleton.BoneAbove(node), 0)), 0, 0, 0);
                                v.weights = float4(1.f, 0.f, 0.f, 0.f);
                            }
                        }
                        else if (!bones.empty())
                        {
                            // (Rigid: with the bone it hangs under, else the root, which stays put.)
                            v.bones = uint4(uint32_t(std::max(rigidBone, 0)), 0, 0, 0);
                            v.weights = float4(1.f, 0.f, 0.f, 0.f);
                        }
                    }
                    builder.AddTriangle(slot, corners[0], corners[1], corners[2]);
                }
            }
        }
        // A bone a rigid part follows has no cluster's bind: its own place at rest, in the mesh's space.
        if (!bones.empty() && !onlyShapes)
        {
            std::vector<affine3> restToMesh(bones.size());
            for (size_t b = 0; b < bones.size(); ++b)
            {
                const affine3 local = ToAffine(skeleton.nodes[b]->node_to_parent);
                restToMesh[b] = bones[b].parent >= 0 ? local * restToMesh[size_t(bones[b].parent)] : ToAffine(skeleton.nodes[b]->node_to_world);
                if (!bound[b])
                    bones[b].inverseBind = inverse(restToMesh[b]);
            }
        }

        // Its animations: each bone sampled 30 times a second over each take.
        std::vector<AnimationClip> clips;
        const std::string fileName = ToUtf8(path.stem());
        for (size_t s = 0; s < scene->anim_stacks.count && !bones.empty(); ++s)
        {
            const ufbx_anim_stack* stack = scene->anim_stacks.data[s];
            AnimationClip clip;
            std::string name = stack->name.length ? std::string(stack->name.data, stack->name.length) : std::string();
            // (Mixamo names every take "mixamo.com"; others "Take 001": the file's name says more.)
            if (name.empty() || name == "mixamo.com" || name.rfind("Take 0", 0) == 0 || name == "Default Take")
                name = scene->anim_stacks.count == 1 ? fileName : fileName + " " + std::to_string(s + 1);
            clip.name = name;
            const double length = std::max(stack->time_end - stack->time_begin, 0.0);
            clip.frameCount = uint32_t(std::lround(length * double(clip.frameRate))) + 1;
            clip.frames.resize(size_t(clip.frameCount) * bones.size());
            for (uint32_t f = 0; f < clip.frameCount; ++f)
            {
                const double time = stack->time_begin + double(f) / double(clip.frameRate);
                for (size_t b = 0; b < skeleton.nodes.size(); ++b)
                    clip.frames[size_t(f) * bones.size() + b] = ToBone(ufbx_evaluate_transform(stack->anim, skeleton.nodes[b], time));
            }
            // The blend shapes it moves: each channel's weight at the same moments.
            std::vector<std::vector<float>> tracks;
            for (size_t c = 0; c < scene->blend_channels.count; ++c)
            {
                const ufbx_blend_channel* channel = scene->blend_channels.data[c];
                const std::string shapeName = ShapeName(channel);
                if (std::find(clip.shapes.begin(), clip.shapes.end(), shapeName) != clip.shapes.end())
                    continue;   // (the same shape on another object: moved the same)
                std::vector<float> track(clip.frameCount);
                bool moves = false;
                for (uint32_t f = 0; f < clip.frameCount; ++f)
                {
                    const float weight = float(ufbx_evaluate_blend_weight(stack->anim, channel, stack->time_begin + double(f) / double(clip.frameRate)));
                    track[f] = std::isfinite(weight) ? weight : 0.f;
                    moves = moves || std::abs(track[f]) > 1e-4f;
                }
                if (!moves)
                    continue;
                clip.shapes.push_back(shapeName);
                tracks.push_back(std::move(track));
            }
            clip.shapeFrames.reserve(size_t(clip.frameCount) * tracks.size());
            for (uint32_t f = 0; f < clip.frameCount; ++f)
                for (const std::vector<float>& track : tracks)
                    clip.shapeFrames.push_back(track[f]);
            clips.push_back(std::move(clip));
        }
        {
            std::vector<std::string> packed;
            for (const auto& [picture, users] : PackedPictures(scene))
                packed.push_back(PackedName(scene, picture));
            if (std::string note = PackedTexturesNote(path, packed); !note.empty())
                warnings.push_back(std::move(note));
        }
        ufbx_free_scene(scene);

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
        if (inBetweens)
            warnings.push_back("some blend shapes have in-between shapes (one part way): only each one's last is imported");
        return true;
    }
}
