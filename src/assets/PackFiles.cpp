// RayEngine - reading a pack's own material files (see PackFiles.h). The files are YAML as one
// engine writes it, read line by line for the few keys needed: no general YAML reader.
// Copyright (c) 2026 RayEngine contributors.

#include "assets/PackFiles.h"
#include "assets/MeshData.h"
#include "project/AssetMeta.h"
#include "project/ContentFiles.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <set>
#include <sstream>

namespace fs = std::filesystem;
using namespace donut::math;

namespace ray
{
    namespace
    {
        std::string Trim(const std::string& s)
        {
            const size_t a = s.find_first_not_of(" \t\r");
            if (a == std::string::npos)
                return {};
            const size_t b = s.find_last_not_of(" \t\r");
            return s.substr(a, b - a + 1);
        }

        size_t Indent(const std::string& line)
        {
            const size_t a = line.find_first_not_of(' ');
            return a == std::string::npos ? line.size() : a;
        }

        std::vector<std::string> Lines(const std::string& text)
        {
            std::vector<std::string> lines;
            std::istringstream in(text);
            std::string line;
            while (std::getline(in, line))
            {
                if (!line.empty() && line.back() == '\r')
                    line.pop_back();
                lines.push_back(line);
            }
            return lines;
        }

        // "{fileID: 2800000, guid: 4178..., type: 3}" -> its guid, "" when none or the fileID is 0.
        std::string GuidIn(const std::string& s)
        {
            const size_t file = s.find("fileID:");
            if (file != std::string::npos && std::atoll(s.c_str() + file + 7) == 0)
                return {};
            const size_t at = s.find("guid:");
            if (at == std::string::npos)
                return {};
            std::string guid = Trim(s.substr(at + 5));
            const size_t end = guid.find_first_of(",} ");
            if (end != std::string::npos)
                guid.resize(end);
            // The engine's built-in objects (a default material) aren't the pack's.
            if (guid.size() != 32 || guid == "0000000000000000f000000000000000" || guid == "0000000000000000e000000000000000")
                return {};
            return guid;
        }

        float ColorPart(const std::string& s, const char* part)
        {
            const size_t at = s.find(std::string(part) + ":");
            return at == std::string::npos ? 0.f : float(std::atof(s.c_str() + at + 2));
        }
    }

    PackMaterialText ParsePackMaterial(const std::string& text)
    {
        PackMaterialText m;
        std::string pending;   // a texture slot's key, waiting for its m_Texture line
        for (const std::string& raw : Lines(text))
        {
            const std::string line = Trim(raw);
            if (m.name.empty() && line.rfind("m_Name:", 0) == 0)
                m.name = Trim(line.substr(7));
            else if (line.rfind("- _", 0) == 0)
            {
                const size_t colon = line.find(':');
                if (colon == std::string::npos)
                    continue;
                const std::string key = line.substr(2, colon - 2);
                const std::string value = Trim(line.substr(colon + 1));
                pending.clear();
                if (value.empty())
                    pending = key;
                else if (value[0] == '{')
                    m.colors[key] = float4(ColorPart(value, "r"), ColorPart(value, "g"), ColorPart(value, "b"), ColorPart(value, "a"));
                else
                    m.floats[key] = float(std::atof(value.c_str()));
            }
            else if (!pending.empty() && line.rfind("m_Texture:", 0) == 0)
            {
                const std::string guid = GuidIn(line);
                if (!guid.empty())
                    m.textures.push_back({ pending, guid });
                pending.clear();
            }
        }
        return m;
    }

    PackPrefabText ParsePackPrefab(const std::string& text)
    {
        // Per object: its class (33 a mesh filter, 23 a mesh renderer, 137 a skinned renderer: both),
        // the game object it's on, and its mesh or materials. A filter and a renderer on the same game
        // object make one drawn mesh.
        struct Part { int type = 0; std::string object; std::string mesh, meshId; std::vector<std::string> materials; };
        PackPrefabText prefab;
        std::vector<Part> parts;
        Part* part = nullptr;
        bool inMaterials = false;
        size_t materialsIndent = 0;
        for (const std::string& raw : Lines(text))
        {
            if (raw.rfind("--- !u!", 0) == 0)
            {
                parts.push_back({});
                part = &parts.back();
                part->type = std::atoi(raw.c_str() + 7);
                inMaterials = false;
                continue;
            }
            const std::string line = Trim(raw);
            if (line == "PrefabInstance:")
                prefab.nested = true;
            if (!part)
                continue;
            if (inMaterials)
            {
                if (line.rfind("- ", 0) == 0 && Indent(raw) >= materialsIndent)
                {
                    part->materials.push_back(GuidIn(line));
                    continue;
                }
                inMaterials = false;
            }
            if (line.rfind("m_GameObject:", 0) == 0)
            {
                const size_t at = line.find("fileID:");
                part->object = at == std::string::npos ? std::string() : Trim(line.substr(at + 7, line.find_first_of(",}", at) - at - 7));
            }
            else if (line.rfind("m_Mesh:", 0) == 0)
            {
                part->mesh = GuidIn(line);
                const size_t at = line.find("fileID:");
                part->meshId = at == std::string::npos ? std::string() : Trim(line.substr(at + 7, line.find_first_of(",}", at) - at - 7));
            }
            else if (line == "m_Materials:")
            {
                inMaterials = true;
                materialsIndent = Indent(raw);
            }
        }
        for (const Part& filter : parts)
        {
            if ((filter.type != 33 && filter.type != 137) || filter.mesh.empty())
                continue;
            PackRendererText renderer;
            renderer.meshGuid = filter.mesh;
            renderer.meshFileId = filter.meshId;
            if (filter.type == 137)
                renderer.materialGuids = filter.materials;
            else
                for (const Part& r : parts)
                    if (r.type == 23 && r.object == filter.object)
                        renderer.materialGuids = r.materials;
            prefab.renderers.push_back(renderer);
        }
        return prefab;
    }

    PackSidecarText ParsePackSidecar(const std::string& text)
    {
        PackSidecarText s;
        bool inRemaps = false, inTable = false, inRecycle = false;
        std::string type, name, tableId;
        for (const std::string& raw : Lines(text))
        {
            const std::string line = Trim(raw);
            const size_t indent = Indent(raw);
            if (indent == 0 && line.rfind("guid:", 0) == 0)
                s.guid = Trim(line.substr(5));
            if (indent <= 2 && !line.empty() && line[0] != '-')
            {
                inRemaps = line == "externalObjects:";
                inTable = line == "internalIDToNameTable:";
                inRecycle = line == "fileIDToRecycleName:";
                continue;
            }
            // "- first:\n    43: -2934...\n  second: SM_Arch" (43: a mesh); older: "4300002: SM_Arch".
            if (inTable)
            {
                if (line.rfind("43:", 0) == 0)
                    tableId = Trim(line.substr(3));
                else if (line.rfind("second:", 0) == 0)
                {
                    if (!tableId.empty())
                        s.meshNames[tableId] = Trim(line.substr(7));
                    tableId.clear();
                }
                else if (line.rfind("- first:", 0) == 0 && line.size() > 8)
                {
                    // ("- first: {43: -2934...}" on one line)
                    const size_t at = line.find("43:");
                    tableId = at == std::string::npos ? std::string() : Trim(line.substr(at + 3, line.find('}', at) - at - 3));
                }
                continue;
            }
            if (inRecycle)
            {
                const size_t colon = line.find(':');
                if (colon != std::string::npos && line.rfind("43", 0) == 0 && line.size() > 7)
                    s.meshNames[Trim(line.substr(0, colon))] = Trim(line.substr(colon + 1));
                continue;
            }
            if (inRemaps)
            {
                if (line.rfind("type:", 0) == 0)
                    type = Trim(line.substr(5));
                else if (line.rfind("name:", 0) == 0)
                    name = Trim(line.substr(5));
                else if (line.rfind("second:", 0) == 0)
                {
                    const std::string guid = GuidIn(line);
                    if (type.find("Material") != std::string::npos && !name.empty() && !guid.empty())
                        s.materialRemaps.push_back({ name, guid });
                    type.clear();
                    name.clear();
                }
            }
        }
        return s;
    }

    PackFiles ReadPackFiles(const fs::path& assetsFolder, const std::string& folder)
    {
        PackFiles pack;
        std::error_code ec;
        const fs::path root = assetsFolder / FromUtf8(folder);
        std::map<std::string, std::string> pathOf;          // guid -> the pack's path
        std::map<std::string, PackSidecarText> sidecarOf;   // the pack's path -> its sidecar
        std::vector<std::string> mats, prefabs;
        for (const auto& item : fs::recursive_directory_iterator(root, ec))
        {
            if (!item.is_regular_file(ec))
                continue;
            const std::string name = ToUtf8(item.path().filename());
            const bool aside = name.size() > 6 && name.compare(name.size() - 6, 6, std::string(kMetaExtension) + kSetAsideSidecarSuffix) == 0;
            const bool meta = item.path().extension() == kMetaExtension;
            if (aside || (meta && IsOtherEngineSidecar(item.path())))
            {
                std::string text;
                if (!ReadTextFile(item.path(), text))
                    continue;
                std::string asset = ToUtf8(fs::relative(item.path(), assetsFolder, ec));
                pack.sidecars.push_back(asset);
                asset.resize(asset.size() - (aside ? 6 : 5));
                PackSidecarText sidecar = ParsePackSidecar(text);
                if (!sidecar.guid.empty())
                    pathOf[sidecar.guid] = asset;
                sidecarOf[asset] = std::move(sidecar);
                continue;
            }
            std::string ext = item.path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            const std::string asset = ToUtf8(fs::relative(item.path(), assetsFolder, ec));
            if (ext == ".mat")
                mats.push_back(asset);
            else if (ext == ".prefab" && IsOtherEngineFile(item.path()))
                prefabs.push_back(asset);
        }
        std::sort(pack.sidecars.begin(), pack.sidecars.end());
        std::sort(mats.begin(), mats.end());
        std::sort(prefabs.begin(), prefabs.end());
        auto read = [&](const std::string& asset) {
            std::string text;
            ReadTextFile(assetsFolder / FromUtf8(asset), text);
            return text;
        };
        auto pathFor = [&](const std::string& guid) {
            const auto found = pathOf.find(guid);
            return found == pathOf.end() ? std::string() : found->second;
        };

        for (const std::string& file : mats)
        {
            const PackMaterialText text = ParsePackMaterial(read(file));
            PackMaterial m;
            m.path = file;
            m.name = text.name.empty() ? fs::path(FromUtf8(file)).stem().string() : text.name;
            for (const auto& [key, guid] : text.textures)
                if (const std::string texture = pathFor(guid); !texture.empty())
                    m.textures.push_back({ key, texture });
                else
                    m.missing.push_back(key);
            m.floats = text.floats;
            m.colors = text.colors;
            pack.materials.push_back(std::move(m));
        }

        std::set<std::pair<std::string, std::string>> seen;   // (mesh, materials): a mesh in many prefabs the same way, once
        for (const std::string& file : prefabs)
        {
            const PackPrefabText text = ParsePackPrefab(read(file));
            if (text.nested)
                ++pack.nestedPrefabs;
            // Per mesh file: the material lists of its meshes in this prefab.
            std::map<std::string, std::vector<std::vector<std::string>>> listsOf;
            std::vector<std::string> order;
            for (const PackRendererText& r : text.renderers)
            {
                const std::string mesh = pathFor(r.meshGuid);
                if (mesh.empty())
                    continue;
                std::vector<std::string> list;
                for (const std::string& guid : r.materialGuids)
                    list.push_back(pathFor(guid));
                // Which object of the file it draws (Split objects): named by the file's sidecar if it can.
                PackObject object;
                object.mesh = mesh;
                object.prefab = file;
                object.objectId = r.meshFileId;
                object.materials = list;
                if (const auto sidecar = sidecarOf.find(mesh); sidecar != sidecarOf.end())
                    if (const auto named = sidecar->second.meshNames.find(r.meshFileId); named != sidecar->second.meshNames.end())
                        object.object = named->second;
                pack.objects.push_back(std::move(object));
                if (!listsOf.count(mesh))
                    order.push_back(mesh);
                listsOf[mesh].push_back(std::move(list));
            }
            for (const std::string& mesh : order)
            {
                PackMeshSlots slots;
                slots.mesh = mesh;
                slots.prefab = file;
                std::vector<std::vector<std::string>>& lists = listsOf[mesh];
                std::string all;
                for (const auto& list : lists)
                    for (const std::string& m : list)
                    {
                        slots.materials.push_back(m);
                        all += m + "|";
                    }
                if (lists.size() > 1)
                    slots.parts = std::move(lists);
                if (seen.insert({ slots.mesh, all }).second)
                    pack.meshes.push_back(std::move(slots));
            }
        }
        for (const auto& [asset, sidecar] : sidecarOf)
        {
            if (sidecar.materialRemaps.empty())
                continue;
            PackMeshSlots slots;
            slots.mesh = asset;
            for (const auto& [slot, guid] : sidecar.materialRemaps)
                if (const std::string mat = pathFor(guid); !mat.empty())
                    slots.bySlotName[slot] = mat;
            if (!slots.bySlotName.empty())
                pack.meshes.push_back(std::move(slots));
        }
        return pack;
    }

    std::string FindLinkedTexture(const std::string& meshFile, const std::string& written, const std::vector<std::string>& packFiles)
    {
        auto lower = [](std::string text) {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            return text;
        };
        std::string link = written;
        std::replace(link.begin(), link.end(), '\\', '/');
        // Beside the mesh file, as written (".." followed).
        const bool absolute = link.find(':') != std::string::npos || (!link.empty() && link[0] == '/');
        if (!absolute)
        {
            const size_t slash = meshFile.find_last_of('/');
            std::vector<std::string> parts;
            std::stringstream joined((slash == std::string::npos ? std::string() : meshFile.substr(0, slash + 1)) + link);
            for (std::string part; std::getline(joined, part, '/');)
            {
                if (part.empty() || part == ".")
                    continue;
                if (part == ".." && !parts.empty())
                    parts.pop_back();
                else
                    parts.push_back(part);
            }
            std::string path;
            for (const std::string& part : parts)
                path += (path.empty() ? "" : "/") + part;
            for (const std::string& file : packFiles)
                if (lower(file) == lower(path))
                    return file;
        }
        // By its file name (then its name without the extension): the one sharing most of the link's
        // folders when several do.
        const std::string name = lower(link.substr(link.find_last_of('/') + 1));
        auto isPicture = [](const std::string& n) {
            const size_t dot = n.find_last_of('.');
            const std::string ext = dot == std::string::npos ? std::string() : n.substr(dot);
            for (const char* e : { ".png", ".jpg", ".jpeg", ".tga", ".dds", ".exr", ".hdr", ".bmp", ".psd", ".tif", ".tiff" })
                if (ext == e)
                    return true;
            return false;
        };
        auto stem = [](const std::string& n) { const size_t dot = n.find_last_of('.'); return dot == std::string::npos ? n : n.substr(0, dot); };
        const std::string lowLink = lower(link);
        for (const bool byStem : { false, true })
        {
            std::string best;
            size_t bestShared = 0;
            for (const std::string& file : packFiles)
            {
                const std::string low = lower(file);
                const std::string own = low.substr(low.find_last_of('/') + 1);
                if (byStem ? stem(own) != stem(name) : own != name)
                    continue;
                if (byStem && !isPicture(own))
                    continue;
                size_t shared = 0;
                while (shared < low.size() && shared < lowLink.size() && low[low.size() - 1 - shared] == lowLink[lowLink.size() - 1 - shared])
                    ++shared;
                if (best.empty() || shared > bestShared)
                {
                    best = file;
                    bestShared = shared;
                }
            }
            if (!best.empty())
                return best;
        }
        return {};
    }

    void AddModelMaterials(PackFiles& pack, const std::string& meshFile, const std::vector<SlotMaterial>& slots,
        const std::vector<std::string>& packFiles, std::vector<std::string>* problems, const std::map<std::string, std::string>* unpacked)
    {
        auto unread = [](const std::string& written) { return !written.empty() && (written[0] == '<' || written[0] == '*'); };
        auto find = [&](const std::string& written) {
            if (unpacked)
                if (const auto found = unpacked->find(written); found != unpacked->end())
                    return found->second;
            return unread(written) ? std::string() : FindLinkedTexture(meshFile, written, packFiles);
        };
        // What couldn't be followed, said once for the file (2026-11-29: a glTF whose materials
        // all came in empty, with nothing to say why).
        size_t links = 0, cannot = 0;
        std::vector<std::string> notFound;
        for (const SlotMaterial& slot : slots)
            for (const auto& [map, written] : slot.textures)
            {
                ++links;
                if (!find(written).empty())
                    continue;
                if (unread(written))
                    ++cannot;
                else
                    notFound.push_back(written);
            }
        if (problems && (cannot || !notFound.empty()))
        {
            std::string line = meshFile + ": of its " + std::to_string(links) + " texture links,";
            if (!notFound.empty())
                line += " " + std::to_string(notFound.size()) + " weren't found in the pack (" + notFound.front() + (notFound.size() > 1 ? ", ..." : "") + ")";
            if (cannot)
                line += std::string(notFound.empty() ? "" : ";") + " " + std::to_string(cannot) + " are pictures this engine can't read (a kind made for the web or for an art program)";
            problems->push_back(line + ". Those maps are guessed from names instead.");
        }
        // Its materials, where it links any picture the pack has; then all of them, those without pictures
        // (a bulb, ice) by their colours. A file linking none says nothing: names decide, as before.
        std::vector<PackMaterial> found(slots.size());
        bool any = false;
        for (size_t i = 0; i < slots.size(); ++i)
            for (const auto& [map, written] : slots[i].textures)
            {
                if (const std::string path = find(written); !path.empty())
                {
                    found[i].textures.emplace_back(map, path);
                    any = true;
                }
                else
                    found[i].missing.push_back(map);
            }
        if (!any)
            return;
        auto toSrgb = [](float c) {   // (a material file's colours are written as seen; a mesh file's are light)
            c = std::clamp(c, 0.f, 1.f);
            return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.f / 2.4f) - 0.055f;
        };
        PackMeshSlots mesh;
        mesh.mesh = meshFile;
        for (size_t i = 0; i < slots.size(); ++i)
        {
            const SlotMaterial& slot = slots[i];
            PackMaterial m = std::move(found[i]);
            m.name = slot.name;
            m.fromModel = true;
            if (std::none_of(m.textures.begin(), m.textures.end(), [](const auto& t) { return t.first == "BaseColor"; }))
                m.colors["_BaseColor"] = float4(toSrgb(slot.baseColor.x), toSrgb(slot.baseColor.y), toSrgb(slot.baseColor.z), 1.f);
            m.floats["_Metallic"] = slot.metallic;
            m.floats["_Smoothness"] = 1.f - slot.roughness;
            // The same material in another of the pack's files: one.
            const PackMaterial* same = nullptr;
            for (const PackMaterial& other : pack.materials)
                if (other.fromModel && other.name == m.name && other.textures == m.textures)
                    same = &other;
            if (same)
                m.path = same->path;
            else
            {
                m.path = meshFile + "|" + m.name;
                pack.materials.push_back(m);
            }
            mesh.bySlotName.emplace(slot.name, m.path);
        }
        if (!mesh.bySlotName.empty())
            pack.meshes.push_back(std::move(mesh));
    }

    std::string PackBaseColorTexture(const PackMaterial& material)
    {
        for (const char* key : { "BaseColor", "_BaseColorMap", "_BaseMap", "_MainTex", "_Albedo", "_AlbedoMap" })
            for (const auto& [k, path] : material.textures)
                if (k == key)
                    return path;
        return {};
    }

    bool PackMaterialAsksCutout(const PackMaterial& material)
    {
        auto is = [&](const char* key, float value) {
            const auto found = material.floats.find(key);
            return found != material.floats.end() && found->second == value;
        };
        // (A mesh file's own material: cut out wherever its base colour has clear pixels, as its maker's
        // renderer would; the scan looks at every picture a mesh file links.)
        return is("_AlphaCutoffEnable", 1.f) || is("_Mode", 1.f) || (material.fromModel && !PackBaseColorTexture(material).empty());
    }
}
