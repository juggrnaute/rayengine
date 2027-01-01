// RayEngine - the Import Assistant's last step: making what the user confirmed.
// Copyright (c) 2026 RayEngine contributors.

#include "ImportMake.h"
#include "SystemWords.h"

#define STB_IMAGE_WRITE_STATIC
#define STBIW_WINDOWS_UTF8   // (paths given as UTF-8)
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>
#define STB_IMAGE_RESIZE_STATIC
#define STB_IMAGE_RESIZE_IMPLEMENTATION
#include <stb_image_resize2.h>
#include "assets/MaterialAsset.h"
#include "assets/MeshImport.h"
#include "assets/PackedTextures.h"
#include "assets/TextureCompress.h"
#include "project/AssetDatabase.h"
#include "project/AssetMeta.h"
#include "project/ContentFiles.h"
#include "scene/SceneFiles.h"
#include "scene/ValueComponents.h"

#include <json/json.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <thread>
#include <optional>
#include <atomic>
#include <chrono>
#include <set>

namespace fs = std::filesystem;
using namespace donut::math;

namespace ray
{
    namespace
    {
        std::string Lower(std::string s)
        {
            for (char& c : s)
                c = char(std::tolower(static_cast<unsigned char>(c)));
            return s;
        }

        // Safe as a file or folder name on Windows: no < > : " / \ | ? * and no trailing dot or space.
        std::string SafeName(const std::string& name)
        {
            std::string out;
            for (char c : name)
                out.push_back(std::string("<>:\"/\\|?*").find(c) == std::string::npos && static_cast<unsigned char>(c) >= 32 ? c : '-');
            while (!out.empty() && (out.back() == '.' || out.back() == ' '))
                out.pop_back();
            return out;
        }

        std::string Join(const std::string& folder, const std::string& name)
        {
            if (name.empty())
                return folder;
            return folder.empty() ? name : folder + "/" + name;
        }

        // Moves a file and its sidecar (made first if missing, so its GUID goes with it).
        bool MoveWithSidecar(const fs::path& from, const fs::path& to, std::string& error)
        {
            std::error_code ec;
            if (!fs::exists(MetaPathFor(from), ec) && !WriteMetaGuid(MetaPathFor(from), Guid::Generate(), error))
                return false;
            fs::create_directories(to.parent_path(), ec);
            // Tried again for a few seconds: on Windows a file can't move while another thread has it open
            // (the editor compressing new textures in the background reads them; the author's pack, 2026-11-20:
            // two textures left behind in their old folders). Make runs on a worker, so the wait is unseen.
            for (int attempt = 0; attempt < 30; ++attempt)
            {
                fs::rename(from, to, ec);
                if (!ec)
                    break;
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            if (ec)
            {
                error = ec.message();
                return false;
            }
            fs::rename(MetaPathFor(from), MetaPathFor(to), ec);
            return true;
        }

        Guid GuidOf(const fs::path& file)
        {
            Guid guid;
            std::string error;
            std::error_code ec;
            if (!fs::exists(MetaPathFor(file), ec))
                WriteMetaGuid(MetaPathFor(file), Guid::Generate(), error);
            ReadMetaGuid(MetaPathFor(file), guid, error);
            return guid;
        }

        // A free path: "<stem><ext>", else "<stem> 2<ext>" and so on.
        fs::path FreePath(const fs::path& folder, const std::string& stem, const std::string& ext)
        {
            std::error_code ec;
            for (int n = 1; n < 10000; ++n)
            {
                const fs::path p = folder / FromUtf8(n == 1 ? stem + ext : stem + " " + std::to_string(n) + ext);
                if (!fs::exists(p, ec))
                    return p;
            }
            return folder / (stem + ext);
        }

        Json::Value Vector(const float3& v)
        {
            Json::Value a(Json::arrayValue);
            a.append(v.x), a.append(v.y), a.append(v.z);
            return a;
        }
    }

    ImportFileKind ImportFileKindOf(const std::string& path)
    {
        const fs::path p(path);
        const std::string ext = Lower(p.extension().string());
        const std::string stem = Lower(p.stem().string());
        if (ext == ".fbx" || ext == ".gltf" || ext == ".glb" || ext == ".hair")
            return ImportFileKind::Mesh;
        if (ext == ".bin")
            return ImportFileKind::MeshBuffer;
        if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".bmp" || ext == ".exr" || ext == ".hdr"
            || ext == ".dds" || ext == ".tif" || ext == ".tiff")
            return ImportFileKind::Texture;
        if (ext == ".wav" || ext == ".mp3" || ext == ".ogg" || ext == ".flac")
            return ImportFileKind::Sound;
        if (ext == kMaterialExtension)
            return ImportFileKind::Material;
        if (ext == kPrefabExtension)
            return ImportFileKind::Prefab;
        if ((ext == ".txt" || ext == ".md" || ext == ".pdf" || ext == ".html" || ext == ".rtf" || ext.empty())
            && (stem.find("license") != std::string::npos || stem.find("licence") != std::string::npos || stem.find("readme") != std::string::npos
                || stem.find("credit") != std::string::npos || stem.find("attribution") != std::string::npos || stem.find("eula") != std::string::npos))
            return ImportFileKind::License;
        return ImportFileKind::Other;
    }

    const char* LayoutFolderOf(ImportFileKind kind)
    {
        switch (kind)
        {
        case ImportFileKind::Mesh:
        case ImportFileKind::MeshBuffer: return "Meshes";
        case ImportFileKind::Texture: return "Textures";
        case ImportFileKind::Sound: return "Sounds";
        case ImportFileKind::Material: return "Materials";
        case ImportFileKind::Prefab: return "Prefabs";
        case ImportFileKind::License: return "";
        default: return "Other";
        }
    }

    std::string PackFolderFor(const AssetSource& source)
    {
        std::string name = source.assetName;
        if (!source.author.empty())
            name = name.empty() ? source.author : name + " - " + source.author;
        if (name.empty())
            name = "Imported";
        return "Packages/" + SafeName(name);
    }

    std::vector<std::string> ListPackFiles(const fs::path& assetsFolder, const std::string& folder)
    {
        std::vector<std::string> files;
        std::error_code ec;
        const fs::path root = assetsFolder / FromUtf8(folder);
        for (const auto& item : fs::recursive_directory_iterator(root, ec))
        {
            // Not sidecars: ours (".meta") or another engine's, set aside (".meta~", PackFiles reads those).
            const std::string name = ToUtf8(item.path().filename());
            if (!item.is_regular_file(ec) || item.path().extension() == ".meta" || (!name.empty() && name.back() == '~'))
                continue;
            files.push_back(ToUtf8(fs::relative(item.path(), assetsFolder, ec)));
        }
        std::sort(files.begin(), files.end());
        return files;
    }

    std::string WithPrefix(const std::string& prefix, const std::string& name)
    {
        return prefix.empty() || name.rfind(prefix, 0) == 0 ? name : prefix + name;
    }

    UnpackedTextures UnpackTextures(const fs::path& assetsFolder, const std::vector<std::string>& files)
    {
        UnpackedTextures out;
        std::error_code ec;
        std::vector<std::string> meshes;
        std::multimap<uintmax_t, std::string> pictures;   // the pack's, by size: only those alike are compared
        for (const std::string& file : files)
        {
            if (ImportFileKindOf(file) == ImportFileKind::Mesh)
                meshes.push_back(file);
            else if (ImportFileKindOf(file) == ImportFileKind::Texture)
                pictures.emplace(fs::file_size(assetsFolder / FromUtf8(file), ec), file);
        }
        auto readFile = [](const fs::path& path) {
            std::ifstream in(path, std::ios::binary);
            return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), {});
        };
        // (One mesh file at a time: a file of hundreds of megabytes is held whole while it's read.)
        for (const std::string& mesh : meshes)
        {
            const fs::path path = assetsFolder / FromUtf8(mesh);
            std::vector<EmbeddedTexture> packed;
            std::string error;
            if (!ReadPackedTextures(path, packed, error))
                continue;   // (said when the mesh itself is read)
            const std::string beside = mesh.substr(0, mesh.find_last_of('/') + 1);   // ("" at the top)
            const std::string folder = beside + ToUtf8(FromUtf8(mesh).stem()) + " Textures";
            size_t unreadable = 0;
            for (const EmbeddedTexture& t : packed)
            {
                std::string file;
                for (auto [at, end] = pictures.equal_range(t.bytes.size()); at != end && file.empty(); ++at)
                    if (readFile(assetsFolder / FromUtf8(at->second)) == t.bytes)
                        file = at->second;
                if (file.empty())
                    for (const std::string& link : t.links)
                    {
                        // (Saved again as another kind: a .tga inside, a .png beside. The same kind with other
                        // contents is another picture: two files' "BaseColor.png".)
                        const std::string near = link.empty() || link[0] == kPackedLink ? std::string() : FindLinkedTexture(mesh, link, files);
                        if (!near.empty() && CanCompressTexture(near)
                            && Lower(ToUtf8(FromUtf8(near).extension())) != Lower(ToUtf8(FromUtf8(t.name).extension())))
                            file = near;
                    }
                if (file.empty() && !t.readable)
                {
                    ++unreadable;
                    continue;
                }
                if (file.empty())
                {
                    fs::create_directories(assetsFolder / FromUtf8(folder), ec);
                    const fs::path name = FromUtf8(t.name);
                    const fs::path to = FreePath(assetsFolder / FromUtf8(folder), ToUtf8(name.stem()), ToUtf8(name.extension()));
                    std::ofstream stream(to, std::ios::binary);
                    stream.write(reinterpret_cast<const char*>(t.bytes.data()), std::streamsize(t.bytes.size()));
                    stream.close();
                    if (!stream)
                    {
                        fs::remove(to, ec);
                        out.problems.push_back(mesh + ": couldn't write " + t.name + ", packed inside it (is the disk full?)");
                        continue;
                    }
                    file = folder + "/" + ToUtf8(to.filename());
                    out.written.push_back(file);
                    pictures.emplace(t.bytes.size(), file);
                }
                for (const std::string& link : t.links)
                    out.links[mesh][link] = file;
            }
            if (unreadable)
                out.problems.push_back(mesh + ": " + std::to_string(unreadable) + " of the pictures packed inside it are kinds this engine can't read. "
                    "Export them as PNG.");
        }
        return out;
    }

    PackScan ScanPack(const fs::path& assetsFolder, const std::string& folder, ImportProgress* progress)
    {
        PackScan scan;
        const UnpackedTextures unpacked = UnpackTextures(assetsFolder, ListPackFiles(assetsFolder, folder));
        scan.unpacked = unpacked.written.size();
        scan.problems = unpacked.problems;
        scan.files = ListPackFiles(assetsFolder, folder);
        scan.pack = ReadPackFiles(assetsFolder, folder);
        std::set<std::string> placed;   // textures the pack's own materials name
        std::set<std::string> lookAt;   // ... but their alpha decides: the base colours of those asking to be cut out
        for (const PackMaterial& m : scan.pack.materials)
        {
            for (const auto& [key, texture] : m.textures)
                placed.insert(texture);
            if (PackMaterialAsksCutout(m))
                lookAt.insert(PackBaseColorTexture(m));
        }

        // The slow part, on every core: pictures decoded and looked at, meshes read and measured.
        std::vector<std::string> work;
        for (const std::string& file : scan.files)
        {
            const ImportFileKind kind = ImportFileKindOf(file);
            if (kind == ImportFileKind::Texture || kind == ImportFileKind::Mesh)
                work.push_back(file);
            else if (kind == ImportFileKind::Sound)
                ++scan.sounds;
            else
                ++scan.others;
        }
        if (progress)
            progress->total = work.size();
        struct Result { std::optional<TextureInput> texture; std::optional<MeshFacts> mesh; std::vector<MeshFacts> objects; std::vector<SlotMaterial> slots; std::string problem; };
        std::vector<Result> results(work.size());
        std::atomic<size_t> next{ 0 };
        auto worker = [&] {
            for (size_t i; (i = next++) < work.size();)
            {
                const std::string& file = work[i];
                const fs::path path = assetsFolder / FromUtf8(file);
                if (ImportFileKindOf(file) == ImportFileKind::Texture)
                {
                    TextureInput input;
                    input.path = file;
                    std::ifstream in(path, std::ios::binary | std::ios::ate);
                    if ((!placed.count(file) || lookAt.count(file)) && CanCompressTexture(file) && in)
                    {
                        std::vector<uint8_t> bytes(size_t(in.tellg()));
                        in.seekg(0);
                        in.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size()));
                        TextureImage image;
                        std::string error;
                        if (DecodeTextureImage(bytes, image, error))
                        {
                            input.width = image.width;
                            input.height = image.height;
                            input.look = LookAtImage(image);
                        }
                    }
                    else if (CanCompressTexture(file) && in)
                    {
                        // (Not looked at: its size alone, from its header, for the Textures page.)
                        std::vector<uint8_t> bytes(size_t(in.tellg()));
                        in.seekg(0);
                        in.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size()));
                        ReadTextureSize(bytes, input.width, input.height);
                    }
                    results[i].texture = input;
                }
                else
                {
                    MeshData mesh;
                    std::string error;
                    std::vector<std::string> warnings;
                    if (ImportMeshFile(path, mesh, error, warnings))
                    {
                        results[i].mesh = MeasureMesh(file, mesh);
                        results[i].slots = mesh.slots;   // (their texture links: the file's own materials)
                        // Several objects: each measured. Split when the pack's prefabs draw them one by one,
                        // or they're laid out apart (a sheet of props); else the Prefabs page offers it.
                        if (mesh.objects.size() > 1)
                        {
                            results[i].objects = MeasureObjects(file, mesh);
                            results[i].mesh->split = PackSplitsMesh(scan.pack, file) || LooksLikeSeparateObjects(mesh);
                        }
                    }
                    else
                        results[i].problem = "Couldn't read " + file + ": " + error;
                }
                if (progress)
                    ++progress->done;
            }
        };
        const unsigned threads = std::clamp(std::thread::hardware_concurrency(), 1u, 8u);
        std::vector<std::thread> pool;
        for (unsigned t = 1; t < threads; ++t)
            pool.emplace_back(worker);
        worker();
        for (std::thread& t : pool)
            t.join();
        // The mesh files' own materials, where they link their pictures (as a material file would).
        for (size_t i = 0; i < work.size(); ++i)
            if (results[i].mesh)
            {
                const auto inside = unpacked.links.find(work[i]);
                AddModelMaterials(scan.pack, work[i], results[i].slots, scan.files, &scan.problems,
                    inside != unpacked.links.end() ? &inside->second : nullptr);
            }
        for (Result& r : results)
        {
            if (r.texture)
                scan.textures.push_back(std::move(*r.texture));
            const bool split = r.mesh && r.mesh->split;
            if (r.mesh)
                scan.meshes.push_back(std::move(*r.mesh));
            for (MeshFacts& object : r.objects)
            {
                if (split)
                    scan.meshes.push_back(object);
                scan.objects.push_back(std::move(object));
            }
            if (!r.problem.empty())
                scan.problems.push_back(r.problem);
        }
        return scan;
    }

    const char* TidyGroupName(TidyGroup group)
    {
        switch (group)
        {
        case TidyGroup::OtherEngines: return "Files for other engines";
        case TidyGroup::NotNeeded: return "Maps not needed";
        case TidyGroup::Duplicates: return "Duplicates";
        default: return "Not sure";
        }
    }

    std::vector<TidyItem> TidyItems(const std::vector<std::string>& files, const std::vector<UnusedTexture>& unused,
        const std::vector<std::string>& usedTextures, const std::vector<std::string>& sidecars)
    {
        static const std::set<std::string> foreign = { ".prefab", ".unity", ".asset", ".controller", ".anim", ".mask",
            ".overridecontroller", ".physicmaterial", ".physicsmaterial", ".shader", ".shadergraph", ".shadersubgraph",
            ".cginc", ".cs", ".asmdef", ".unitypackage", ".dll", ".uasset", ".umap", ".uproject", ".blend1", ".lighting",
            ".mixer", ".playable", ".spriteatlas", ".terrainlayer", ".brush", ".flare", ".renderTexture", ".rendertexture",
            ".cubemap", ".guiskin", ".fontsettings", ".preset", ".vfx", ".vfxoperator", ".signal" };
        const std::set<std::string> used(usedTextures.begin(), usedTextures.end());
        std::map<std::string, const UnusedTexture*> unusedOf;
        for (const UnusedTexture& u : unused)
            unusedOf[u.path] = &u;
        std::vector<TidyItem> items;
        for (const std::string& file : files)
        {
            const ImportFileKind kind = ImportFileKindOf(file);
            const std::string ext = Lower(fs::path(file).extension().string());
            if (kind == ImportFileKind::Mesh || kind == ImportFileKind::MeshBuffer || kind == ImportFileKind::Sound
                || kind == ImportFileKind::License)
                continue;
            if (used.count(file))
                continue;
            TidyItem item;
            item.path = file;
            if (ext == ".mat")
            {
                item.group = TidyGroup::OtherEngines;
                item.why = "another engine's material: what it says was read into the materials";
                item.ticked = true;
            }
            else if (foreign.count(ext))
            {
                item.group = TidyGroup::OtherEngines;
                item.why = ext == ".prefab" ? "another engine's prefab: which materials its meshes use was read"
                                            : "made for another engine: never read here";
                item.ticked = true;
            }
            else if (kind == ImportFileKind::Texture)
            {
                const auto found = unusedOf.find(file);
                if (found != unusedOf.end() && found->second->needed)
                    continue;   // (kept: a kind not read yet)
                const std::string why = found == unusedOf.end() ? std::string("no material uses it") : found->second->why;
                item.why = why;
                if (why.rfind("occlusion", 0) == 0)
                {
                    item.group = TidyGroup::NotNeeded;
                    item.ticked = true;
                }
                else if (why.rfind("another size", 0) == 0)
                {
                    item.group = TidyGroup::Duplicates;
                    item.ticked = true;
                }
                else
                    item.group = TidyGroup::NotSure;
            }
            else
            {
                item.group = TidyGroup::NotSure;
                item.why = "nothing here uses it";
            }
            items.push_back(item);
        }
        for (const std::string& sidecar : sidecars)
        {
            TidyItem item;
            item.path = sidecar;
            item.group = TidyGroup::OtherEngines;
            item.why = "another engine's sidecar: read already";
            item.ticked = true;
            items.push_back(item);
        }
        return items;
    }

    std::map<std::string, std::string> PlanLayout(const std::string& pack, const std::vector<std::string>& files)
    {
        std::map<std::string, std::string> to;
        std::set<std::string> taken;
        // Files already where they belong keep their place (and their names count as taken).
        std::vector<std::string> moving;
        for (const std::string& file : files)
        {
            const std::string folder = LayoutFolderOf(ImportFileKindOf(file));
            const std::string wanted = Join(Join(pack, folder), fs::path(file).filename().string());
            if (file == wanted)
            {
                to[file] = file;
                taken.insert(Lower(file));
            }
            else
                moving.push_back(file);
        }
        for (const std::string& file : moving)
        {
            const fs::path name = fs::path(file).filename();
            const std::string folder = Join(pack, LayoutFolderOf(ImportFileKindOf(file)));
            std::string target = Join(folder, name.string());
            for (int n = 2; taken.count(Lower(target)); ++n)
                target = Join(folder, name.stem().string() + " " + std::to_string(n) + name.extension().string());
            taken.insert(Lower(target));
            to[file] = target;
        }
        return to;
    }

    ImportResult FinishImport(const fs::path& assetsFolder, const ImportPlan& plan, const RecycleCallback& recycle, ImportProgress* progress)
    {
        ImportResult result;
        std::error_code ec;
        const fs::path packFolder = assetsFolder / FromUtf8(plan.pack);
        fs::create_directories(packFolder, ec);
        if (progress)
            progress->total = 1 + plan.files.size() + plan.textureSizes.size();
        auto step = [&] {
            if (progress)
                ++progress->done;
        };

        // 0. The textures' sizes: their Max Size in their sidecars, or (permanent) the files made smaller.
        if (plan.resizeFiles)
        {
            std::vector<std::pair<fs::path, uint32_t>> files;
            for (const auto& [texture, size] : plan.textureSizes)
                files.push_back({ assetsFolder / FromUtf8(texture), size });
            for (const std::string& problem : ResizeTextureFiles(files, recycle, progress))
                result.problems.push_back(problem);
        }
        else
            for (const auto& [texture, size] : plan.textureSizes)
            {
                const fs::path meta = MetaPathFor(assetsFolder / FromUtf8(texture));
                TextureImportSettings settings;
                std::string error;
                ReadMetaTextureImport(meta, settings, error);
                settings.maxSize = size;
                bool changed = false;
                if (!WriteMetaTextureImport(meta, settings, changed, error))
                    result.problems.push_back("Couldn't limit " + texture + "'s size: " + error);
                step();
            }

        // 1. Tidy: to the Recycle Bin, with their sidecars, in one go.
        std::set<std::string> gone;
        if (!plan.recycle.empty())
        {
            std::vector<fs::path> paths;
            for (const std::string& file : plan.recycle)
            {
                const fs::path p = assetsFolder / FromUtf8(file);
                paths.push_back(p);
                if (fs::exists(MetaPathFor(p), ec))
                    paths.push_back(MetaPathFor(p));
            }
            if (recycle && recycle(paths))
                for (const std::string& file : plan.recycle)
                {
                    gone.insert(file);
                    result.recycled.push_back(file);
                }
            else
                result.problems.push_back("Couldn't move Tidy's " + std::to_string(plan.recycle.size()) + " files to the " RAY_BIN "; they're kept.");
        }
        step();

        // 2. The layout: every remaining file moved by what it is, its sidecar with it (TGA and BMP
        // textures first rewritten as PNG, if asked: then moved under their new names).
        std::vector<std::string> remaining;
        for (const std::string& file : plan.files)
            if (!gone.count(file))
                remaining.push_back(file);
        if (plan.convertToPng)
        {
            std::vector<fs::path> pictures;
            for (const std::string& file : remaining)
                if (ConvertsToPng(file))
                    pictures.push_back(assetsFolder / FromUtf8(file));
            std::map<fs::path, fs::path> converted;
            for (const std::string& problem : ConvertTexturesToPng(pictures, recycle, &converted))
                result.problems.push_back(problem);
            for (std::string& file : remaining)
                if (const auto found = converted.find(assetsFolder / FromUtf8(file)); found != converted.end())
                {
                    result.recycled.push_back(file);
                    file = ToUtf8(fs::relative(found->second, assetsFolder, ec));
                }
        }
        if (plan.layout)
            for (const auto& [from, to] : PlanLayout(plan.pack, remaining))
            {
                if (from == to)
                    continue;
                std::string error;
                if (MoveWithSidecar(assetsFolder / FromUtf8(from), assetsFolder / FromUtf8(to), error))
                    result.moved[from] = to;
                else
                    result.problems.push_back("Couldn't move " + from + ": " + error);
                step();
            }
        // Folders the layout emptied, removed (deepest first), and the pack's old folders left holding
        // only sidecars (another engine's folder sidecars, unticked ones) to the Recycle Bin, with the
        // sidecar beside each.
        if (plan.layout)
        {
            std::vector<fs::path> folders;
            for (const auto& item : fs::recursive_directory_iterator(packFolder, ec))
                if (item.is_directory(ec))
                    folders.push_back(item.path());
            std::sort(folders.begin(), folders.end(), [](const fs::path& a, const fs::path& b) { return a.string().size() > b.string().size(); });
            auto onlySidecars = [&](const fs::path& folder) {
                for (const auto& item : fs::recursive_directory_iterator(folder, ec))
                {
                    if (!item.is_regular_file(ec))
                        continue;
                    const std::string name = ToUtf8(item.path().filename());
                    if (item.path().extension() != kMetaExtension && !(name.size() > 6 && name.compare(name.size() - 6, 6, ".meta~") == 0))
                        return false;
                }
                return true;
            };
            std::vector<fs::path> leftovers;
            for (const fs::path& folder : folders)
            {
                if (fs::is_empty(folder, ec))
                {
                    fs::remove(folder, ec);
                    continue;
                }
                if (!onlySidecars(folder))
                    continue;
                // The outermost such folder only (its insides go with it).
                const bool inside = std::any_of(folders.begin(), folders.end(), [&](const fs::path& other) {
                    const fs::path relative = folder.lexically_relative(other);
                    return other != folder && !relative.empty() && *relative.begin() != ".." && fs::exists(other, ec) && onlySidecars(other);
                });
                if (!inside)
                    leftovers.push_back(folder);
            }
            if (!leftovers.empty())
            {
                std::vector<fs::path> paths;
                for (const fs::path& folder : leftovers)
                {
                    paths.push_back(folder);
                    for (const char* suffix : { ".meta", ".meta~" })
                    {
                        fs::path beside = folder;
                        beside += suffix;
                        if (fs::exists(beside, ec))
                            paths.push_back(beside);
                    }
                }
                if (recycle && recycle(paths))
                    for (const fs::path& folder : leftovers)
                        result.recycled.push_back(ToUtf8(fs::relative(folder, assetsFolder, ec)));
                else
                    result.problems.push_back("Couldn't move the pack's old folders to the " RAY_BIN "; they're kept.");
            }
        }

        // 3. Where it came from: in every file's own sidecar (drafts included), so it goes wherever the file goes.
        if (!plan.source.Empty())
        {
            std::vector<std::string> problems;
            WriteFilesSource(FilesWithSidecars(packFolder), plan.source, problems);
            for (const std::string& problem : problems)
                result.problems.push_back("Couldn't record the source of " + problem);
        }

        return result;
    }

    void ReadCarriedMaterials(const fs::path& prefabFile, CarriedMaterials& into)
    {
        std::string text, error;
        PrefabFileData data;
        if (!ReadTextFile(prefabFile, text) || !ParsePrefabFile(text, data, error))
            return;
        for (const PrefabEntityData& entity : data.entities)
        {
            std::string mesh;
            for (const ComponentData& c : entity.components)
                if (c.Type() == "StaticMesh")
                    mesh = c.fields.get("mesh", "").asString();
            for (const ComponentData& c : entity.components)
                if (c.Type() == "MaterialSlots" && c.fields.isObject())
                    for (const std::string& slot : c.fields.getMemberNames())
                    {
                        const std::string material = c.fields[slot].isString() ? c.fields[slot].asString() : std::string();
                        into.byMeshAndSlot[{ mesh, slot }] = material;
                        into.bySlot[slot].insert(material);
                    }
        }
    }

    void CarryMaterials(const fs::path& prefabFile, const CarriedMaterials& carried)
    {
        std::string text, error;
        PrefabFileData data;
        if (carried.Empty() || !ReadTextFile(prefabFile, text) || !ParsePrefabFile(text, data, error))
            return;
        bool changed = false;
        for (PrefabEntityData& entity : data.entities)
        {
            std::string mesh;
            for (const ComponentData& c : entity.components)
                if (c.Type() == "StaticMesh")
                    mesh = c.fields.get("mesh", "").asString();
            for (ComponentData& c : entity.components)
                if (c.Type() == "MaterialSlots" && c.fields.isObject())
                    for (const std::string& slot : c.fields.getMemberNames())
                    {
                        std::string material;
                        if (const auto exact = carried.byMeshAndSlot.find({ mesh, slot }); exact != carried.byMeshAndSlot.end())
                            material = exact->second;
                        else if (const auto named = carried.bySlot.find(slot); named != carried.bySlot.end() && named->second.size() == 1)
                            material = *named->second.begin();
                        else
                            continue;
                        if (c.fields[slot].asString() != material)
                        {
                            c.fields[slot] = material;
                            changed = true;
                        }
                    }
        }
        if (changed)
            WriteTextFile(prefabFile, FormatPrefabFile(data));
    }

    ImportResult MakeDrafts(const fs::path& assetsFolder, const ImportPlan& plan, ImportProgress* progress)
    {
        ImportResult result;
        std::error_code ec;
        const fs::path packFolder = assetsFolder / FromUtf8(plan.pack);
        if (progress)
            progress->total = plan.materials.size() + plan.prefabs.size();
        auto step = [&] {
            if (progress)
                ++progress->done;
        };
        auto pathNow = [](const std::string& file) { return file; };
        // A mesh sidecar's text before the drafts changed it (Cancel puts it back).
        auto remember = [&](const fs::path& mesh) {
            const std::string relative = ToUtf8(fs::relative(MetaPathFor(mesh), assetsFolder, ec));
            if (result.sidecarsBefore.count(relative))
                return;
            std::string text;
            ReadTextFile(MetaPathFor(mesh), text);
            result.sidecarsBefore[relative] = text;
        };

        // Materials.
        const fs::path materialsFolder = packFolder / "Materials";
        std::map<std::string, Guid> materialGuid = plan.knownMaterials;
        for (const MaterialPlan& m : plan.materials)
        {
            step();
            MaterialAsset material;
            material.shader = m.shader;
            material.values = m.values;
            material.surface = m.cutout ? SurfaceType::Cutout : SurfaceType::Opaque;
            material.alphaClip = m.alphaClip;
            for (const SlotGuess& slot : m.slots)
            {
                const Guid texture = GuidOf(assetsFolder / FromUtf8(pathNow(slot.texture)));
                if (!texture.IsNull())
                    material.Set(slot.property, MaterialValue::MakeTexture(texture, slot.channel, slot.invert));
            }
            if (m.emission)
                material.Set("Emission", MaterialValue::MakeColor(float3(1.f)));
            fs::create_directories(materialsFolder, ec);
            const fs::path file = FreePath(materialsFolder, SafeName(m.name), kMaterialExtension);
            std::string error;
            if (!WriteMaterialFile(file, material, error) || !WriteMetaGuid(MetaPathFor(file), Guid::Generate(), error))
            {
                result.problems.push_back("Couldn't make " + m.name + ": " + error);
                continue;
            }
            materialGuid[m.name] = GuidOf(file);
            result.made.push_back(ToUtf8(fs::relative(file, assetsFolder, ec)));
            result.drafts.push_back({ DraftKind::Material, m.name, result.made.back(), materialGuid[m.name] });
        }

        // Prefabs, with the meshes' slots and Pivot in their sidecars.
        const fs::path prefabsFolder = packFolder / "Prefabs";
        // One object of a prefab (its root, or a part of a Parts prefab): its Static Mesh, Materials and Collider from
        // `p`, the mesh's slots, Pivot and Split written to its sidecar. False (a problem said) if its mesh is missing.
        auto entityFor = [&](const PrefabPlan& p, PrefabEntityData& entity) -> bool {
            // (An object of a file of separate objects: "<file>><name>", the file Split.)
            const size_t objectAt = p.mesh.rfind(kObjectSeparator);
            const std::string object = objectAt == std::string::npos ? std::string() : p.mesh.substr(objectAt + 1);
            const fs::path mesh = assetsFolder / FromUtf8(pathNow(object.empty() ? p.mesh : p.mesh.substr(0, objectAt)));
            Guid meshGuid = GuidOf(mesh);
            if (meshGuid.IsNull())
            {
                result.problems.push_back("Couldn't make " + p.name + ": its mesh " + p.mesh + " is missing.");
                return false;
            }
            std::string error;
            remember(mesh);
            MetaMaterials slots;
            ReadMetaMaterials(MetaPathFor(mesh), slots, error);
            for (const auto& [slot, material] : p.slots)
            {
                const auto found = materialGuid.find(material);
                slots.slots[slot] = found == materialGuid.end() ? Guid() : found->second;
            }
            bool changed = false;
            if (!WriteMetaMaterials(MetaPathFor(mesh), slots, changed, error))
                result.problems.push_back(p.mesh + ": its materials couldn't be set (" + error + ").");
            MeshImportSettings import;
            ReadMetaMeshImport(MetaPathFor(mesh), import, error);   // (its other settings kept)
            import.pivotBottomCentre = p.pivotBottomCentre;
            import.splitObjects = !object.empty();
            if (!WriteMetaMeshImport(MetaPathFor(mesh), import, changed, error))
                result.problems.push_back(p.mesh + ": its Pivot couldn't be set (" + error + ").");
            if (!object.empty())
            {
                // Its GUID, listed in the file's sidecar (the asset list sees it when the drafts are taken in).
                MetaObjects objects;
                ReadMetaObjects(MetaPathFor(mesh), objects, error);
                const auto listed = objects.objects.try_emplace(object, Guid::Generate()).first;
                meshGuid = listed->second;
                if (!WriteMetaObjects(MetaPathFor(mesh), objects, changed, error))
                    result.problems.push_back(p.mesh + ": its object couldn't be listed (" + error + ").");
            }

            ComponentData staticMesh{ NewComponentId("StaticMesh") };
            staticMesh.fields["mesh"] = meshGuid.ToString();
            ComponentData materialSlots{ NewComponentId("MaterialSlots") };
            materialSlots.fields = Json::Value(Json::objectValue);
            // (An object: its own slots only, as its file's modelling program shows it; the file: all of them.)
            for (const auto& [slot, guid] : slots.slots)
                if (object.empty() || std::any_of(p.slots.begin(), p.slots.end(), [&](const auto& s) { return s.first == slot; }))
                    materialSlots.fields[slot] = guid.IsNull() ? std::string() : guid.ToString();
            entity.components = { staticMesh, materialSlots };
            if (p.collider != ColliderGuess::None)
            {
                ComponentData collider{ NewComponentId("Collider") };
                collider.fields = WithDefaults(*FindValueType("Collider"), Json::Value(Json::objectValue));
                collider.fields["shape"] = ColliderGuessName(p.collider);
                if (p.collider == ColliderGuess::Box && !p.bounds.isempty())
                {
                    // Fitting the mesh where it stands (a bottom-centre pivot moved it there).
                    float3 centre = p.bounds.center();
                    const float3 size = p.bounds.diagonal();
                    if (p.pivotBottomCentre)
                        centre = float3(0.f, size.y * 0.5f, 0.f);
                    collider.fields["size"] = Vector(max(size, float3(0.01f)));
                    collider.fields["offset"] = Vector(centre);
                }
                entity.components.push_back(collider);
            }
            return true;
        };
        for (const PrefabPlan& p : plan.prefabs)
        {
            step();
            // One object; or for Parts (2026-11-21: "the nested prefab, unity's way, as an option in addition to the
            // Split/Join"), an Empty with a part for each of the file's objects, each with its own mesh and Materials,
            // where the file placed it (the objects' meshes are in the file's space: no placement needed).
            PrefabFileData data;
            PrefabEntityData root;
            root.id = NewEntityId();
            std::string error;
            if (p.parts.empty())
            {
                if (!entityFor(p, root))
                    continue;
                data.entities.push_back(root);
            }
            else
            {
                data.entities.push_back(root);
                for (const PrefabPlan& part : p.parts)
                {
                    PrefabEntityData child;
                    child.id = NewEntityId();
                    child.parent = root.id;
                    child.name = part.name;
                    child.position = part.position;   // (its mesh is centred on its pivot: placed where the file has it)
                    if (entityFor(part, child))
                        data.entities.push_back(child);
                }
                if (data.entities.size() == 1)
                    continue;
            }
            fs::create_directories(prefabsFolder, ec);
            const fs::path file = FreePath(prefabsFolder, SafeName(p.name), kPrefabExtension);
            data.entities[0].name = ToUtf8(file.stem());
            if (!WriteMetaGuid(MetaPathFor(file), Guid::Generate(), error) || !WriteTextFile(file, FormatPrefabFile(data)))
            {
                result.problems.push_back("Couldn't make " + p.name + ".");
                continue;
            }
            result.made.push_back(ToUtf8(fs::relative(file, assetsFolder, ec)));
            result.drafts.push_back({ DraftKind::Prefab, p.name, result.made.back(), GuidOf(file) });
        }
        return result;
    }

    ImportResult MakeImport(const fs::path& assetsFolder, const ImportPlan& plan, const RecycleCallback& recycle, ImportProgress* progress)
    {
        ImportResult result = MakeDrafts(assetsFolder, plan, progress);
        ImportResult finished = FinishImport(assetsFolder, plan, recycle, progress);
        result.moved = finished.moved;
        result.recycled = finished.recycled;
        result.problems.insert(result.problems.end(), finished.problems.begin(), finished.problems.end());
        return result;
    }

    bool WriteSmallerTexture(const fs::path& file, uint32_t longSide, const fs::path& to, bool& written, std::string& error)
    {
        written = false;
        std::vector<uint8_t> bytes;
        {
            std::ifstream in(file, std::ios::binary);
            if (!in)
            {
                error = "couldn't read " + ToUtf8(file.filename());
                return false;
            }
            bytes.assign(std::istreambuf_iterator<char>(in), {});
        }
        int width = 0, height = 0;
        if (!ReadTextureSize(bytes, width, height))
        {
            error = ToUtf8(file.filename()) + " isn't a picture that can be read";
            return false;
        }
        if (longSide == 0 || uint32_t(std::max(width, height)) <= longSide)
            return true;
        if (TextureIs16Bit(bytes))
        {
            error = ToUtf8(file.filename()) + " has 16 bits a channel (a heightmap, say): kept, as resizing it here would lose them";
            return false;
        }
        TextureImage image;
        if (!DecodeTextureImage(bytes, image, error))
            return false;
        const int channels = TextureChannelCount(bytes);
        const double scale = double(longSide) / double(std::max(width, height));
        const int w = std::max(1, int(std::lround(width * scale))), h = std::max(1, int(std::lround(height * scale)));
        std::vector<uint8_t> resized(size_t(w) * size_t(h) * 4);
        // (Each channel on its own: no alpha weighting, so a packed map's channels stay apart.)
        if (!stbir_resize_uint8_linear(image.rgba.data(), image.width, image.height, 0, resized.data(), w, h, 0, STBIR_4CHANNEL))
        {
            error = "couldn't resize " + ToUtf8(file.filename());
            return false;
        }
        // Back to its own channels (grey, grey and alpha, RGB, RGBA).
        std::vector<uint8_t> out(size_t(w) * size_t(h) * size_t(channels));
        for (size_t p = 0; p < size_t(w) * size_t(h); ++p)
        {
            const uint8_t* c = &resized[p * 4];
            uint8_t* o = &out[p * size_t(channels)];
            if (channels == 1)
                o[0] = c[0];
            else if (channels == 2)
                o[0] = c[0], o[1] = c[3];
            else
                for (int k = 0; k < channels; ++k)
                    o[k] = c[k];
        }
        const std::string ext = Lower(file.extension().string());
        const std::string name = ToUtf8(to);
        int ok = 0;
        if (ext == ".png")
            ok = stbi_write_png(name.c_str(), w, h, channels, out.data(), w * channels);
        else if (ext == ".jpg" || ext == ".jpeg")
            ok = stbi_write_jpg(name.c_str(), w, h, channels, out.data(), 95);
        else if (ext == ".tga")
            ok = stbi_write_tga(name.c_str(), w, h, channels, out.data());
        else if (ext == ".bmp")
            ok = stbi_write_bmp(name.c_str(), w, h, channels, out.data());
        if (!ok)
        {
            std::error_code ec;
            fs::remove(to, ec);
            error = "couldn't write " + ToUtf8(file.filename()) + " smaller (its format can't be written here)";
            return false;
        }
        written = true;
        return true;
    }

    std::vector<std::string> ResizeTextureFiles(const std::vector<std::pair<fs::path, uint32_t>>& files, const RecycleCallback& recycle,
        ImportProgress* progress)
    {
        // The smaller copies first (beside each, "~": unseen by the asset list), then the originals to the
        // Recycle Bin in one go, then the copies in their places.
        std::vector<std::string> problems;
        std::vector<std::pair<fs::path, fs::path>> made;   // original, smaller copy
        for (const auto& [file, longSide] : files)
        {
            const fs::path temporary = file.parent_path() / (ToUtf8(file.filename()) + ".resizing~");
            bool written = false;
            std::string error;
            if (!WriteSmallerTexture(file, longSide, temporary, written, error))
                problems.push_back(error);
            else if (written)
                made.push_back({ file, temporary });
            if (progress)
                ++progress->done;
        }
        if (made.empty())
            return problems;
        std::vector<fs::path> originals;
        for (const auto& [file, temporary] : made)
            originals.push_back(file);
        std::error_code ec;
        if (!(recycle && recycle(originals)))
        {
            for (const auto& [file, temporary] : made)
                fs::remove(temporary, ec);
            problems.push_back("Couldn't move the " + std::to_string(made.size()) + " full-size textures to the " RAY_BIN "; kept as they were.");
            return problems;
        }
        for (const auto& [file, temporary] : made)
        {
            fs::rename(temporary, file, ec);
            if (ec)
                problems.push_back("Couldn't put the smaller " + ToUtf8(file.filename()) + " in place (" + ec.message()
                    + "); the full-size one is in the " RAY_BIN ", the smaller beside where it was.");
        }
        return problems;
    }

    bool ConvertsToPng(const std::string& path)
    {
        const std::string ext = Lower(fs::path(FromUtf8(path)).extension().string());
        return ext == ".tga" || ext == ".bmp";
    }

    std::vector<std::string> ConvertTexturesToPng(const std::vector<fs::path>& files, const RecycleCallback& recycle,
        std::map<fs::path, fs::path>* converted)
    {
        std::vector<std::string> problems;
        struct Made { fs::path original, png, temporary; };
        std::vector<Made> made;
        std::error_code ec;
        for (const fs::path& file : files)
        {
            if (!ConvertsToPng(ToUtf8(file.filename())))
                continue;
            std::vector<uint8_t> bytes;
            {
                std::ifstream in(file, std::ios::binary);
                bytes.assign(std::istreambuf_iterator<char>(in), {});
            }
            TextureImage image;
            std::string error;
            if (!DecodeTextureImage(bytes, image, error))
            {
                problems.push_back(ToUtf8(file.filename()) + ": " + error);
                continue;
            }
            const int channels = TextureChannelCount(bytes);
            std::vector<uint8_t> out(size_t(image.width) * size_t(image.height) * size_t(channels));
            for (size_t p = 0; p < size_t(image.width) * size_t(image.height); ++p)
            {
                const uint8_t* c = &image.rgba[p * 4];
                uint8_t* o = &out[p * size_t(channels)];
                if (channels == 1)
                    o[0] = c[0];
                else if (channels == 2)
                    o[0] = c[0], o[1] = c[3];
                else
                    for (int k = 0; k < channels; ++k)
                        o[k] = c[k];
            }
            // "<name>.png" beside it, numbered if that's taken.
            fs::path png = file;
            png.replace_extension(".png");
            for (int n = 2; fs::exists(png, ec); ++n)
                png = file.parent_path() / (ToUtf8(file.stem()) + " " + std::to_string(n) + ".png");
            const fs::path temporary = file.parent_path() / (ToUtf8(file.filename()) + ".converting~");
            if (!stbi_write_png(ToUtf8(temporary).c_str(), image.width, image.height, channels, out.data(), image.width * channels))
            {
                fs::remove(temporary, ec);
                problems.push_back("Couldn't write " + ToUtf8(png.filename()));
                continue;
            }
            made.push_back({ file, png, temporary });
        }
        if (made.empty())
            return problems;
        // The sidecars to their new names first (the GUIDs go with them), then the originals to the bin.
        for (const Made& m : made)
            fs::rename(MetaPathFor(m.original), MetaPathFor(m.png), ec);
        std::vector<fs::path> originals;
        for (const Made& m : made)
            originals.push_back(m.original);
        if (!(recycle && recycle(originals)))
        {
            for (const Made& m : made)
            {
                fs::rename(MetaPathFor(m.png), MetaPathFor(m.original), ec);
                fs::remove(m.temporary, ec);
            }
            problems.push_back("Couldn't move the " + std::to_string(made.size()) + " TGA and BMP files to the " RAY_BIN "; kept as they were.");
            return problems;
        }
        for (const Made& m : made)
        {
            fs::rename(m.temporary, m.png, ec);
            if (ec)
                problems.push_back("Couldn't put " + ToUtf8(m.png.filename()) + " in place (" + ec.message() + ")");
            else if (converted)
                (*converted)[m.original] = m.png;
        }
        return problems;
    }

    std::vector<std::string> CancelImport(const fs::path& assetsFolder, const std::vector<std::string>& made,
        const std::map<std::string, std::string>& sidecarsBefore, const RecycleCallback& recycle)
    {
        std::vector<std::string> problems;
        std::error_code ec;
        std::vector<fs::path> paths;
        for (const std::string& file : made)
        {
            const fs::path p = assetsFolder / FromUtf8(file);
            if (!fs::exists(p, ec))
                continue;   // (gone already: a cancel taken up again after the editor closed)
            paths.push_back(p);
            if (fs::exists(MetaPathFor(p), ec))
                paths.push_back(MetaPathFor(p));
        }
        if (!paths.empty() && !(recycle && recycle(paths)))
            problems.push_back("Couldn't move the drafts to the " RAY_BIN "; they're kept.");
        for (const auto& [sidecar, text] : sidecarsBefore)
            if (!text.empty() && !WriteTextFile(assetsFolder / FromUtf8(sidecar), text))
                problems.push_back("Couldn't put back " + sidecar + ".");
        return problems;
    }
}
