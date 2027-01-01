// RayEngine - the mesh cache.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/MeshCache.h"
#include "project/ContentFiles.h"
#include "assets/MeshImport.h"

#include <cstring>
#include <fstream>
#include <system_error>

namespace fs = std::filesystem;

namespace ray
{
    static constexpr char kMagic[8] = { 'R', 'A', 'Y', 'M', 'E', 'S', 'H', '\0' };
    static constexpr uint32_t kFormatVersion = 5;   // 2: tangents (normal maps, 2026-10-15); 3: bones, skin, clips (animation A1); 4: objects (Split objects); 5: blend shapes

    fs::path MeshCachePath(const fs::path& cacheFolder, const Guid& guid)
    {
        return cacheFolder / "Meshes" / (guid.ToString() + ".mesh");
    }

    namespace
    {
        struct Writer
        {
            std::string bytes;
            template <typename T> void Put(const T& value) { bytes.append(reinterpret_cast<const char*>(&value), sizeof(T)); }
            template <typename T> void PutArray(const std::vector<T>& values)
            {
                bytes.append(reinterpret_cast<const char*>(values.data()), values.size() * sizeof(T));
            }
        };

        struct Reader
        {
            const std::string& bytes;
            size_t offset = 0;
            bool ok = true;
            template <typename T> T Get()
            {
                T value{};
                if (offset + sizeof(T) > bytes.size()) { ok = false; return value; }
                std::memcpy(&value, bytes.data() + offset, sizeof(T));
                offset += sizeof(T);
                return value;
            }
            template <typename T> void GetArray(std::vector<T>& values, size_t count)
            {
                if (count > (bytes.size() - offset) / sizeof(T)) { ok = false; return; }
                values.resize(count);
                std::memcpy(values.data(), bytes.data() + offset, count * sizeof(T));
                offset += count * sizeof(T);
            }
        };
    }

    bool WriteMeshCache(const fs::path& file, const MeshData& mesh, const MeshCacheKey& key)
    {
        Writer w;
        w.bytes.append(kMagic, sizeof(kMagic));
        w.Put(kFormatVersion);
        w.Put(key.importerVersion);
        w.Put(key.sourceHash);
        w.Put(key.sourceSize);
        w.Put(uint32_t(mesh.positions.size()));
        w.Put(uint32_t(mesh.indices.size()));
        w.Put(uint32_t((mesh.uvs.empty() ? 0 : 1) | (mesh.tangents.empty() ? 0 : 2)));
        w.Put(uint32_t(mesh.parts.size()));
        w.Put(uint32_t(mesh.slots.size()));
        w.PutArray(mesh.positions);
        w.PutArray(mesh.normals);
        w.PutArray(mesh.uvs);
        w.PutArray(mesh.tangents);
        w.PutArray(mesh.indices);
        for (const MeshPart& part : mesh.parts)
        {
            w.Put(part.firstIndex);
            w.Put(part.indexCount);
            w.Put(part.slot);
        }
        for (const SlotMaterial& slot : mesh.slots)
        {
            w.Put(uint32_t(slot.name.size()));
            w.bytes += slot.name;
            w.Put(slot.baseColor);
            w.Put(slot.metallic);
            w.Put(slot.roughness);
            w.Put(slot.emissive);
        }
        // Animation (A1): the skeleton, the skin (per vertex, when skinned), the clips.
        w.Put(uint32_t(mesh.bones.size()));
        for (const Bone& bone : mesh.bones)
        {
            w.Put(uint32_t(bone.name.size()));
            w.bytes += bone.name;
            w.Put(bone.parent);
            w.Put(bone.rest);
            w.Put(bone.inverseBind);
        }
        w.Put(uint32_t(mesh.Skinned() ? 1 : 0));
        w.PutArray(mesh.boneIndices);
        w.PutArray(mesh.boneWeights);
        w.Put(uint32_t(mesh.clips.size()));
        for (const AnimationClip& clip : mesh.clips)
        {
            w.Put(uint32_t(clip.name.size()));
            w.bytes += clip.name;
            w.Put(clip.frameRate);
            w.Put(clip.frameCount);
            w.PutArray(clip.frames);
            w.Put(uint32_t(clip.shapes.size()));
            for (const std::string& shape : clip.shapes)
            {
                w.Put(uint32_t(shape.size()));
                w.bytes += shape;
            }
            w.PutArray(clip.shapeFrames);
        }
        // Split objects: the file's objects and each triangle's.
        w.Put(uint32_t(mesh.objects.size()));
        for (const MeshData::Object& object : mesh.objects)
        {
            w.Put(uint32_t(object.name.size()));
            w.bytes += object.name;
            w.Put(object.origin);
        }
        w.PutArray(mesh.triangleObjects);
        w.Put(uint32_t(mesh.shapes.size()));
        for (const BlendShape& shape : mesh.shapes)
        {
            w.Put(uint32_t(shape.name.size()));
            w.bytes += shape.name;
            w.Put(shape.scale);
            w.Put(uint32_t(shape.offsets.size()));
            w.PutArray(shape.offsets);
        }
        w.PutArray(mesh.shapePoints);

        std::error_code ec;
        fs::create_directories(file.parent_path(), ec);
        fs::path temp = file;
        temp += ".tmp";
        {
            std::ofstream out(temp, std::ios::binary | std::ios::trunc);
            if (!out || !out.write(w.bytes.data(), std::streamsize(w.bytes.size())))
                return false;
        }
        fs::rename(temp, file, ec);
        return !ec;
    }

    bool ReadMeshCache(const fs::path& file, const MeshCacheKey& key, MeshData& mesh)
    {
        std::string bytes;
        if (!ContentFiles::ReadText(file, bytes))   // (a built game's meshes come from its pack)
            return false;
        if (bytes.size() < sizeof(kMagic) || std::memcmp(bytes.data(), kMagic, sizeof(kMagic)) != 0)
            return false;

        Reader r{ bytes, sizeof(kMagic) };
        MeshCacheKey stored;
        const uint32_t format = r.Get<uint32_t>();
        stored.importerVersion = r.Get<uint32_t>();
        stored.sourceHash = r.Get<uint64_t>();
        stored.sourceSize = r.Get<uint64_t>();
        if (!r.ok || format != kFormatVersion || !(stored == key))
            return false;

        MeshData result;
        const uint32_t vertexCount = r.Get<uint32_t>();
        const uint32_t indexCount = r.Get<uint32_t>();
        const uint32_t has = r.Get<uint32_t>();
        const bool hasUvs = (has & 1) != 0;
        const bool hasTangents = (has & 2) != 0;
        const uint32_t partCount = r.Get<uint32_t>();
        const uint32_t slotCount = r.Get<uint32_t>();
        r.GetArray(result.positions, vertexCount);
        r.GetArray(result.normals, vertexCount);
        r.GetArray(result.uvs, hasUvs ? vertexCount : 0);
        r.GetArray(result.tangents, hasTangents ? vertexCount : 0);
        r.GetArray(result.indices, indexCount);
        for (uint32_t i = 0; r.ok && i < partCount; ++i)
        {
            MeshPart part;
            part.firstIndex = r.Get<uint32_t>();
            part.indexCount = r.Get<uint32_t>();
            part.slot = r.Get<uint32_t>();
            result.parts.push_back(part);
        }
        for (uint32_t i = 0; r.ok && i < slotCount; ++i)
        {
            SlotMaterial slot;
            const uint32_t nameLength = r.Get<uint32_t>();
            if (!r.ok || nameLength > bytes.size() - r.offset)
                return false;
            slot.name.assign(bytes.data() + r.offset, nameLength);
            r.offset += nameLength;
            slot.baseColor = r.Get<donut::math::float3>();
            slot.metallic = r.Get<float>();
            slot.roughness = r.Get<float>();
            slot.emissive = r.Get<donut::math::float3>();
            result.slots.push_back(slot);
        }
        auto getName = [&](std::string& name) {
            const uint32_t length = r.Get<uint32_t>();
            if (!r.ok || length > bytes.size() - r.offset)
                return false;
            name.assign(bytes.data() + r.offset, length);
            r.offset += length;
            return true;
        };
        const uint32_t boneCount = r.Get<uint32_t>();
        for (uint32_t i = 0; r.ok && i < boneCount; ++i)
        {
            Bone bone;
            if (!getName(bone.name))
                return false;
            bone.parent = r.Get<int32_t>();
            bone.rest = r.Get<BoneTransform>();
            bone.inverseBind = r.Get<donut::math::affine3>();
            result.bones.push_back(std::move(bone));
        }
        const bool skinned = r.Get<uint32_t>() != 0;
        r.GetArray(result.boneIndices, skinned ? vertexCount : 0);
        r.GetArray(result.boneWeights, skinned ? vertexCount : 0);
        const uint32_t clipCount = r.Get<uint32_t>();
        for (uint32_t i = 0; r.ok && i < clipCount; ++i)
        {
            AnimationClip clip;
            if (!getName(clip.name))
                return false;
            clip.frameRate = r.Get<float>();
            clip.frameCount = r.Get<uint32_t>();
            r.GetArray(clip.frames, size_t(clip.frameCount) * result.bones.size());
            const uint32_t shapes = r.Get<uint32_t>();
            for (uint32_t s = 0; r.ok && s < shapes; ++s)
                if (!getName(clip.shapes.emplace_back()))
                    return false;
            r.GetArray(clip.shapeFrames, size_t(clip.frameCount) * clip.shapes.size());
            result.clips.push_back(std::move(clip));
        }
        const uint32_t objectCount = r.Get<uint32_t>();
        for (uint32_t i = 0; r.ok && i < objectCount; ++i)
        {
            MeshData::Object object;
            if (!getName(object.name))
                return false;
            object.origin = r.Get<donut::math::float3>();
            result.objects.push_back(std::move(object));
        }
        r.GetArray(result.triangleObjects, objectCount > 0 ? size_t(result.TriangleCount()) : 0);
        const uint32_t shapeCount = r.Get<uint32_t>();
        for (uint32_t i = 0; r.ok && i < shapeCount; ++i)
        {
            BlendShape shape;
            if (!getName(shape.name))
                return false;
            shape.scale = r.Get<float>();
            const uint32_t offsets = r.Get<uint32_t>();
            r.GetArray(shape.offsets, offsets);
            result.shapes.push_back(std::move(shape));
        }
        r.GetArray(result.shapePoints, shapeCount > 0 ? vertexCount : 0);
        if (!r.ok || r.offset != bytes.size() || !ValidateMesh(result).empty())
            return false;

        ComputeBounds(result);
        mesh = std::move(result);
        return true;
    }

    bool LoadMeshAsset(const fs::path& source, const fs::path& cacheFile, const MeshCacheKey& key, MeshData& mesh,
        std::string& error, std::vector<std::string>& warnings, bool& fromCache)
    {
        fromCache = key.sourceHash != 0 && ReadMeshCache(cacheFile, key, mesh);
        if (fromCache)
            return true;
        if (!ImportMeshFile(source, mesh, error, warnings))
            return false;
        if (key.sourceHash != 0)
            WriteMeshCache(cacheFile, mesh, key);   // a failed cache write only costs time next start
        return true;
    }
}
