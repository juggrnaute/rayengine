// RayEngine - project content for the viewer.
// Copyright (c) 2026 RayEngine contributors.

#include "ProjectContent.h"
#include "TerrainContent.h"
#include "TerrainEdits.h"
#include "WaterContent.h"
#include "water/OceanSpectrum.h"

#include "assets/MaterialAsset.h"
#include "assets/MeshCache.h"
#include "assets/MeshImport.h"
#include "assets/PreviewStage.h"
#include "assets/Skeleton.h"
#include "assets/StarterCube.h"
#include "project/AssetMeta.h"
#include "scene/FrontFix.h"
#include "scene/Animation.h"
#include "scene/StarterObjects.h"
#include "scene/ValueComponents.h"

#include <algorithm>
#include <chrono>
#include <optional>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <random>
#include <set>
#include <system_error>

using namespace donut::math;

namespace ray
{
    namespace
    {
        // A made scene's instances, each given an ID no other has: IDs are 8 random hex digits, so
        // among tens of thousands two can come out the same (the field test's 40,000 did about one
        // time in five), and a scene file with an ID twice doesn't load.
        SceneFileData UniqueInstanceIds(SceneFileData scene)
        {
            std::set<std::string> used;
            for (InstanceData& instance : scene.instances)
                while (!used.insert(instance.id).second)
                    instance.id = NewEntityId();
            return scene;
        }
    }

    std::vector<std::pair<std::string, Guid>> ProjectContent::AssetsOfType(AssetType type) const
    {
        std::vector<std::pair<std::string, Guid>> result;
        for (const auto& [path, guid] : m_assets.Paths())   // sorted by path
            if (m_assets.Find(guid)->type == type)
                result.push_back({ path, guid });
        return result;
    }

    const std::unordered_map<Guid, MaterialAsset>& ProjectContent::Materials()
    {
        if (m_materialsLoaded)
            return m_materials;
        m_materialsLoaded = true;
        for (const auto& [path, guid] : AssetsOfType(AssetType::Material))
        {
            MaterialAsset material;
            std::string error;
            if (ReadMaterialFile(Absolute(path), material, error))
                m_materials[guid] = material;
            else
                warnings.push_back("Couldn't read material " + path + ": " + error);
        }
        return m_materials;
    }

    const ProjectContent::LoadedMesh& ProjectContent::LoadMesh(const Guid& guid)
    {
        if (auto it = m_meshes.find(guid); it != m_meshes.end())
            return it->second;
        LoadedMesh& loaded = m_meshes[guid];

        const AssetRecord* record = m_assets.Find(guid);
        if (!record || record->type != AssetType::Mesh)
        {
            warnings.push_back("No mesh has GUID " + guid.ToString() + (record ? " (" + record->path + " isn't a mesh)" : " (deleted?)") + ".");
            return loaded;
        }
        // One object of a split mesh file: the file read (once), the object taken out at its origin, the
        // file's material assignments, its Pivot applied to the object.
        if (!record->object.empty())
        {
            const AssetRecord objectRecord = *record;
            const LoadedMesh& file = LoadMesh(objectRecord.parent);
            LoadedMesh& object = m_meshes[guid];   // (looked up again: the file's load may have added entries)
            if (!file.ok)
                return object;
            const auto found = std::find_if(file.mesh.objects.begin(), file.mesh.objects.end(),
                [&](const MeshData::Object& o) { return o.name == objectRecord.object; });
            if (found == file.mesh.objects.end())
            {
                warnings.push_back(objectRecord.path + ": the file has no object of that name any more.");
                return object;
            }
            object.mesh = ExtractObject(file.mesh, uint32_t(found - file.mesh.objects.begin()));
            // (The file's assignments for its own slots only.)
            for (const SlotMaterial& slot : object.mesh.slots)
                if (const auto assigned = file.assignments.slots.find(slot.name); assigned != file.assignments.slots.end())
                    object.assignments.slots[slot.name] = assigned->second;
            MeshImportSettings settings;
            std::string error;
            if (ReadMetaMeshImport(MetaPathFor(AssetFile(m_project.AssetsFolder(), objectRecord)), settings, error) && settings.pivotBottomCentre)
                MovePivotToBottomCentre(object.mesh);
            object.ok = object.mesh.TriangleCount() > 0;
            return object;
        }
        const std::filesystem::path source = AssetFile(m_project.AssetsFolder(), *record);
        const MeshCacheKey key{ record->contentHash, record->state.size, kMeshImporterVersion };
        std::string error;
        std::vector<std::string> importWarnings;
        bool cached = false;
        if (!LoadMeshAsset(source, MeshCachePath(m_project.CacheFolder(), guid), key, loaded.mesh, error, importWarnings, cached))
        {
            warnings.push_back("Couldn't import " + record->path + ": " + error);
            return loaded;
        }
        for (const std::string& warning : importWarnings)
            warnings.push_back(record->path + ": " + warning);
        // Its import settings (Pivot), applied to what was read, never to the file or its cache. Split
        // objects: each object gets the Pivot (LoadMesh of the object), and the objects not yet listed in
        // the sidecar get their GUIDs, the asset list told.
        if (record->file.empty())
        {
            MeshImportSettings settings;
            ReadMetaMeshImport(MetaPathFor(source), settings, error);
            if (settings.pivotBottomCentre && !settings.splitObjects)
                MovePivotToBottomCentre(loaded.mesh);
            if (settings.splitObjects && !loaded.mesh.objects.empty())
            {
                MetaObjects objects;
                ReadMetaObjects(MetaPathFor(source), objects, error);
                MetaObjects listed = objects;
                for (const MeshData::Object& object : loaded.mesh.objects)
                    listed.objects.try_emplace(object.name, Guid::Generate());
                bool changed = false;
                if (!(listed == objects))
                {
                    m_assets.IgnoreNextSidecarChange(record->path);
                    if (WriteMetaObjects(MetaPathFor(source), listed, changed, error))
                        m_assets.SyncObjects(guid);
                }
            }
        }
        if (cached)
            ++m_fromCache;
        else
        {
            ++m_imported;
            std::string what = loaded.mesh.ClipsOnly() ? "animations only" : std::to_string(loaded.mesh.TriangleCount()) + " triangles, "
                + std::to_string(loaded.mesh.slots.size()) + " material slots";
            if (!loaded.mesh.bones.empty())
                what += ", " + std::to_string(loaded.mesh.bones.size()) + " bones" + (loaded.mesh.Skinned() ? " (skinned)" : "");
            if (!loaded.mesh.clips.empty())
                what += ", " + std::to_string(loaded.mesh.clips.size()) + " animation" + (loaded.mesh.clips.size() == 1 ? "" : "s");
            messages.push_back("Imported " + record->path + " (" + what + ")");
        }

        // The sidecar's material assignments. Slot names it doesn't list yet are added, so
        // people can see what to fill in. (The engine's own meshes have none: read-only, their
        // materials are set on the object, its Materials.)
        if (!record->file.empty())
        {
        }
        else if (!ReadMetaMaterials(MetaPathFor(source), loaded.assignments, error))
            warnings.push_back("Material assignments of " + record->path + " ignored: " + error);
        else
        {
            MetaMaterials listed = loaded.assignments;
            for (const SlotMaterial& slot : loaded.mesh.slots)
                listed.slots.try_emplace(slot.name, Guid());
            bool changed = false;
            if (!(listed == loaded.assignments))
            {
                m_assets.IgnoreNextSidecarChange(record->path);
                if (WriteMetaMaterials(MetaPathFor(source), listed, changed, error))
                    loaded.assignments = listed;
            }
        }
        // Its body parts picked by hand (animation A5).
        if (!loaded.mesh.bones.empty() && !ReadMetaHumanoid(MetaPathFor(source), loaded.humanoid, error))
            warnings.push_back("Humanoid choices of " + record->path + " ignored: " + error);
        // Its clips' events (animation A6b).
        if (!loaded.mesh.clips.empty() && !ReadMetaEvents(MetaPathFor(source), loaded.events, error))
            warnings.push_back("Animation events of " + record->path + " ignored: " + error);
        // Its clips' GUIDs (animation A1): made for clips the sidecar doesn't list yet.
        if (!loaded.mesh.clips.empty())
        {
            MetaClips clips;
            if (ReadMetaClips(MetaPathFor(source), clips, error))
            {
                MetaClips listed = clips;
                for (const AnimationClip& clip : loaded.mesh.clips)
                    if (listed.clips.find(clip.name) == listed.clips.end())
                        listed.clips[clip.name] = Guid::Generate();
                bool changed = false;
                if (!(listed == clips))
                {
                    m_assets.IgnoreNextSidecarChange(record->path);
                    WriteMetaClips(MetaPathFor(source), listed, changed, error);
                }
                loaded.clips = listed;
            }
        }
        loaded.ok = true;
        return loaded;
    }

    bool ProjectContent::CreateEmptyScene(const std::string& folder, const std::string& name, std::string& scenePath,
        std::string& error)
    {
        // "<name>.scene" in the folder, or "<name> 1.scene" and so on when taken (as Duplicate
        // names copies), with its sidecar, so it can be opened at once. Not quite empty: the
        // Atmosphere, Post Processing and Sun a new project's scene starts with, so they needn't be
        // hunted for (2026-11-20).
        std::error_code ec;
        const std::filesystem::path where = folder.empty() ? m_project.AssetsFolder() : Absolute(folder);
        std::filesystem::create_directories(where, ec);
        std::string fileName = name + kSceneExtension;
        for (int n = 1; std::filesystem::exists(where / FromUtf8(fileName), ec); ++n)
            fileName = name + " " + std::to_string(n) + kSceneExtension;
        scenePath = folder.empty() ? fileName : folder + "/" + fileName;
        if (!WriteMetaGuid(MetaPathFor(Absolute(scenePath)), Guid::Generate(), error))
            return false;
        SceneFileData scene;
        scene.instances.push_back(PlainObjectFrom(AtmosphereObject()));
        scene.instances.push_back(PlainObjectFrom(PostProcessingObject()));
        InstanceData sun = PlainObject("Sun", "DirectionalLight");
        sun.position = float3(0.f, 3.f, 0.f);
        sun.rotation = kDefaultSunRotation;
        scene.instances.push_back(sun);
        if (!WriteTextFile(Absolute(scenePath), FormatSceneFile(UniqueInstanceIds(scene))))
        {
            error = "couldn't write Assets/" + scenePath;
            return false;
        }
        messages.push_back("Made scene " + scenePath);
        return true;
    }

    bool ProjectContent::CreateMaterialFile(const std::string& folder, const std::string& name, std::string& materialPath, Guid& guid,
        std::string& error, const MaterialAsset& material)
    {
        std::error_code ec;
        const std::filesystem::path where = folder.empty() ? m_project.AssetsFolder() : Absolute(folder);
        std::filesystem::create_directories(where, ec);
        std::string fileName = name + kMaterialExtension;
        for (int n = 1; std::filesystem::exists(where / FromUtf8(fileName), ec); ++n)
            fileName = name + " " + std::to_string(n) + kMaterialExtension;
        materialPath = folder.empty() ? fileName : folder + "/" + fileName;
        guid = Guid::Generate();
        // The sidecar first, so the watcher finds the GUID already there.
        if (!WriteMetaGuid(MetaPathFor(Absolute(materialPath)), guid, error))
            return false;
        if (!WriteMaterialFile(Absolute(materialPath), material, error))
            return false;
        m_assets.Refresh({ materialPath });
        messages.push_back("Made material " + materialPath);
        return true;
    }

    bool ProjectContent::CreateThemeFile(const std::string& folder, const std::string& name, const ThemeData& theme, std::string& themePath,
        Guid& guid, std::string& error)
    {
        std::error_code ec;
        const std::filesystem::path where = folder.empty() ? m_project.AssetsFolder() : Absolute(folder);
        std::filesystem::create_directories(where, ec);
        std::string fileName = name + kThemeExtension;
        for (int n = 1; std::filesystem::exists(where / FromUtf8(fileName), ec); ++n)
            fileName = name + " " + std::to_string(n) + kThemeExtension;
        themePath = folder.empty() ? fileName : folder + "/" + fileName;
        guid = Guid::Generate();
        if (!WriteMetaGuid(MetaPathFor(Absolute(themePath)), guid, error))   // (first: the watcher finds the GUID there)
            return false;
        if (!WriteThemeFile(Absolute(themePath), theme, error))
            return false;
        m_assets.Refresh({ themePath });
        messages.push_back("Made theme " + themePath);
        return true;
    }

    bool ProjectContent::CreateShaderFile(const std::string& folder, const std::string& name, const std::string& text,
        std::string& shaderPath, Guid& guid, std::string& error)
    {
        std::error_code ec;
        const std::filesystem::path where = folder.empty() ? m_project.AssetsFolder() : Absolute(folder);
        std::filesystem::create_directories(where, ec);
        std::string fileName = name + ".surface.hlsl";
        for (int n = 1; std::filesystem::exists(where / FromUtf8(fileName), ec); ++n)
            fileName = name + " " + std::to_string(n) + ".surface.hlsl";
        shaderPath = folder.empty() ? fileName : folder + "/" + fileName;
        guid = Guid::Generate();
        if (!WriteMetaGuid(MetaPathFor(Absolute(shaderPath)), guid, error))
            return false;
        if (!WriteTextFile(Absolute(shaderPath), text))
        {
            error = "couldn't write Assets/" + shaderPath;
            return false;
        }
        m_assets.Refresh({ shaderPath });
        messages.push_back("Made shader " + shaderPath);
        return true;
    }

    const MeshData* ProjectContent::Mesh(const Guid& mesh, MetaMaterials* assignments)
    {
        const LoadedMesh& loaded = LoadMesh(mesh);
        if (!loaded.ok)
            return nullptr;
        if (assignments)
            *assignments = loaded.assignments;
        return &loaded.mesh;
    }

    std::optional<ProjectContent::ClipLocation> ProjectContent::FindClip(const Guid& clip)
    {
        for (const auto& [path, guid] : AssetsOfType(AssetType::Mesh))
        {
            MetaClips clips;
            std::string error;
            if (const auto loaded = m_meshes.find(guid); loaded != m_meshes.end() && loaded->second.ok)
                clips = loaded->second.clips;
            else if (!ReadMetaClips(MetaPathFor(Absolute(path)), clips, error))
                continue;
            for (const auto& [name, id] : clips.clips)
                if (id == clip)
                    return ClipLocation{ guid, path, name };
        }
        return std::nullopt;
    }

    std::vector<ProjectContent::ClipChoice> ProjectContent::ClipChoices(bool lookInto)
    {
        constexpr uintmax_t kSmallFile = 16ull * 1024 * 1024;
        std::vector<ClipChoice> choices;
        for (const auto& [path, guid] : AssetsOfType(AssetType::Mesh))
        {
            MetaClips listed;
            std::string error;
            ReadMetaClips(MetaPathFor(Absolute(path)), listed, error);
            const AssetRecord* record = m_assets.Find(guid);
            std::error_code ec;
            const bool cached = record && std::filesystem::exists(MeshCachePath(m_project.CacheFolder(), guid), ec);
            const bool small = record && record->state.size <= kSmallFile;
            const MeshData* mesh = nullptr;
            if (listed.clips.empty() && lookInto && (cached || small))
            {
                // (Importing it lists its clips in its sidecar.)
                const LoadedMesh& loaded = LoadMesh(guid);
                if (loaded.ok)
                {
                    listed = loaded.clips;
                    mesh = &loaded.mesh;
                }
            }
            else if (const auto loaded = m_meshes.find(guid); loaded != m_meshes.end() && loaded->second.ok)
                mesh = &loaded->second.mesh;
            for (const auto& [name, id] : listed.clips)
            {
                ClipChoice choice{ id, name, path, 0.f };
                if (mesh)
                    for (const AnimationClip& clip : mesh->clips)
                        if (clip.name == name)
                            choice.seconds = clip.Duration();
                choices.push_back(std::move(choice));
            }
        }
        return choices;
    }

    bool ProjectContent::TurnToFrontPlusZ(std::vector<std::string>& turned, std::string& error)
    {
        // Every prefab read first (what faces is found through nested prefabs), then each file turned.
        std::map<Guid, PrefabFileData> prefabs;
        std::map<Guid, std::string> prefabPaths;
        for (const auto& [path, guid] : AssetsOfType(AssetType::Prefab))
        {
            std::string text, parseError;
            PrefabFileData data;
            if (!ReadTextFile(Absolute(path), text) || !ParsePrefabFile(text, data, parseError))
            {
                error = "couldn't read " + path + (parseError.empty() ? "" : ": " + parseError);
                return false;
            }
            prefabs[guid] = std::move(data);
            prefabPaths[guid] = path;
        }
        // (What faces is judged from the files as read, each turned on a copy.)
        const PrefabLookup lookup = [&](const Guid& guid) -> const PrefabFileData* {
            const auto found = prefabs.find(guid);
            return found != prefabs.end() ? &found->second : nullptr;
        };
        std::vector<std::pair<std::string, std::string>> writes;   // path, text
        for (const auto& [guid, data] : prefabs)
        {
            PrefabFileData copy = data;
            std::vector<std::string> names;
            if (TurnPrefabToFrontPlusZ(copy, lookup, names))
            {
                writes.push_back({ prefabPaths[guid], FormatPrefabFile(copy) });
                for (const std::string& name : names)
                    turned.push_back(prefabPaths[guid] + ": " + name);
            }
        }
        for (const auto& [path, guid] : AssetsOfType(AssetType::Scene))
        {
            std::string text, parseError;
            SceneFileData scene;
            if (!ReadTextFile(Absolute(path), text) || !ParseSceneFile(text, scene, parseError))
            {
                error = "couldn't read " + path + (parseError.empty() ? "" : ": " + parseError);
                return false;
            }
            std::vector<std::string> names;
            if (TurnSceneToFrontPlusZ(scene, lookup, names))
            {
                writes.push_back({ path, FormatSceneFile(scene) });
                for (const std::string& name : names)
                    turned.push_back(path + ": " + name);
            }
        }
        for (const auto& [path, text] : writes)
            if (!WriteTextFile(Absolute(path), text))
            {
                error = "couldn't write " + path;
                return false;
            }
        return true;
    }

    MetaEvents ProjectContent::EventsOf(const Guid& mesh)
    {
        const LoadedMesh& loaded = LoadMesh(mesh);
        return loaded.ok ? loaded.events : MetaEvents();
    }

    HumanoidMap ProjectContent::HumanoidOf(const Guid& mesh, MetaHumanoid* choices)
    {
        const LoadedMesh& loaded = LoadMesh(mesh);
        if (choices)
            *choices = loaded.humanoid;
        if (!loaded.ok)
            return HumanoidMap();
        std::vector<std::string> unknown;
        HumanoidMap map = ApplyHumanoidChoices(loaded.mesh.bones, loaded.humanoid.parts, &unknown);
        if (!unknown.empty())
        {
            const AssetRecord* record = m_assets.Find(mesh);
            std::string names;
            for (const std::string& name : unknown)
                names += (names.empty() ? "" : ", ") + name;
            warnings.push_back((record ? record->path : mesh.ToString()) + ": its humanoid choices name bones it hasn't (" + names
                + "); those parts are guessed from the names again.");
        }
        return map;
    }

    bool ProjectContent::HeldPoseOf(const std::string& key, const std::vector<Bone>& bones, std::vector<affine3>& boneToMesh,
        const HumanoidMap* humanoid)
    {
        // "<clip GUID>|<moment>|<loop>" (CollectRenderMeshes).
        const size_t bar = key.find('|');
        const size_t second = bar == std::string::npos ? std::string::npos : key.find('|', bar + 1);
        const std::optional<Guid> clip = second == std::string::npos ? std::nullopt : Guid::Parse(key.substr(0, bar));
        if (!clip)
            return false;
        const float moment = std::strtof(key.substr(bar + 1, second - bar - 1).c_str(), nullptr);
        const bool loop = key.substr(second + 1) == "1";
        const std::optional<ClipLocation> where = FindClip(*clip);
        if (!where)
        {
            warnings.push_back("A held pose's clip " + clip->ToString() + " isn't in any mesh file's sidecar; the mesh stands in its rest pose.");
            return false;
        }
        const LoadedMesh& file = LoadMesh(where->file);
        for (const AnimationClip& c : file.mesh.clips)
            if (c.name == where->name)
            {
                std::vector<BoneTransform> pose;
                const HumanoidMap source = HumanoidOf(where->file);
                const HumanoidMap target = humanoid ? *humanoid : GuessHumanoid(bones);
                if (target.IsHumanoid() && source.IsHumanoid() && !SameRig(bones, target, file.mesh.bones, source))
                {
                    // (Animation A5: another humanoid's clip, played through the body parts.)
                    std::vector<BoneTransform> sourcePose;
                    SampleClip(c, file.mesh.bones.size(), moment, loop, sourcePose);
                    RetargetPose(MakeRetargeting(bones, target, file.mesh.bones, source), bones, target, file.mesh.bones, source,
                        sourcePose, pose);
                }
                else
                    SampleClipOnto(c, file.mesh.bones, bones, MatchBones(bones, file.mesh.bones), moment, loop, pose);
                PoseToMesh(bones, pose, boneToMesh);
                return true;
            }
        return false;
    }

    std::vector<std::pair<std::string, Guid>> ProjectContent::ClipsOf(const Guid& mesh)
    {
        std::vector<std::pair<std::string, Guid>> clips;
        const LoadedMesh& loaded = LoadMesh(mesh);
        if (!loaded.ok)
            return clips;
        for (const AnimationClip& clip : loaded.mesh.clips)
            if (const auto found = loaded.clips.clips.find(clip.name); found != loaded.clips.clips.end())
                clips.push_back({ clip.name, found->second });
        return clips;
    }

    const AssetRecord* ProjectContent::StockCubeMesh() const
    {
        return m_assets.Find(EngineCubeMesh());   // (the engine's own, 2026-11-13)
    }

    const AssetRecord* ProjectContent::EnsureStockCubePrefab(std::string& error)
    {
        // The test scenes' cube prefab, made from the engine's cube when missing (new projects have no
        // prefabs since 2026-11-13), the standard material in its slot and a Box to match.
        if (const AssetRecord* prefab = StockCubePrefab())
            return prefab;
        const AssetRecord* standard = m_assets.FindByPath("Materials/M_Standard.material");
        const PrefabFileData cube = CubeObject(standard ? standard->guid : Guid());
        std::string path;
        Guid guid;
        PrefabFileData data = cube;
        data.entities.front().id = NewEntityId();
        for (ComponentData& component : data.entities.front().components)
            component.id = NewComponentId(component.Type());
        std::error_code ec;
        std::filesystem::create_directories(Absolute("Prefabs"), ec);
        if (!WriteMetaGuid(MetaPathFor(Absolute(kStockCubePrefab)), Guid::Generate(), error)
            || !WriteTextFile(Absolute(kStockCubePrefab), FormatPrefabFile(data)))
        {
            error = "couldn't write Assets/" + std::string(kStockCubePrefab) + (error.empty() ? "" : ": " + error);
            return nullptr;
        }
        m_assets.Refresh({ kStockCubePrefab });
        return StockCubePrefab();
    }

    const AssetRecord* ProjectContent::StockCubePrefab() const
    {
        return m_assets.FindByPath(kStockCubePrefab);
    }

    InstanceData PlainObject(const std::string& name, const std::string& componentType)
    {
        // A built-in Group with the component added to its one entity ("00000000", SceneDocument),
        // at the component's defaults: what Hierarchy > Create makes.
        InstanceData instance;
        instance.id = NewEntityId();
        instance.prefab = BuiltinPrefabGuid(kGroupPrefab);
        instance.name = name;
        Json::Value components(Json::objectValue);
        components[componentType + "#" + NewEntityId().substr(0, 4)] = WithDefaults(*FindValueType(componentType), Json::Value(Json::objectValue));
        instance.added["00000000"] = components;
        return instance;
    }

    InstanceData PlainObjectFrom(const PrefabFileData& object)
    {
        // An Empty with the object's components added (StarterObjects: what Hierarchy > Create makes).
        InstanceData instance;
        instance.id = NewEntityId();
        instance.prefab = BuiltinPrefabGuid(kGroupPrefab);
        instance.name = object.entities.front().name;
        Json::Value components(Json::objectValue);
        for (const ComponentData& component : object.entities.front().components)
            components[component.id] = component.fields;
        instance.added["00000000"] = components;
        return instance;
    }

    bool ProjectContent::CreateStarterContent(std::string& scenePath, std::string& error)
    {
        // A new project: its materials and one scene of plain objects, no models or prefabs (the author,
        // 2026-11-13: "Default scene should be all Empty objects: Settings, Sphere (with M_Glass), Sun,
        // Water ... the fbx cube and sphere live in the engine, not the project ... no more
        // Models/Prefabs folder").
        const std::string materialPath = "Materials/M_Standard.material";
        scenePath = "Scenes/SampleScene.scene";
        std::error_code ec;
        for (const std::string& path : { materialPath, scenePath })
            if (std::filesystem::exists(Absolute(path), ec))
            {
                error = "Assets/" + path + " already exists";
                return false;
            }
        std::filesystem::create_directories(Absolute("Materials"), ec);
        std::filesystem::create_directories(Absolute("Scenes"), ec);

        const Guid materialGuid = Guid::Generate();
        if (!WriteMaterialFile(Absolute(materialPath), MaterialAsset(), error)
            || !WriteMetaGuid(MetaPathFor(Absolute(materialPath)), materialGuid, error))
            return false;
        // Ready-made materials beside it (2026-10-15): a mirror, glass, a white light...
        std::vector<std::string> extraMaterials;
        auto extra = [&](const std::string& path, const std::function<void(MaterialAsset&)>& set, Guid* guid = nullptr) {
            if (std::filesystem::exists(Absolute(path), ec))
                return true;   // (leaves an existing file alone)
            MaterialAsset asset;
            set(asset);
            const Guid made = Guid::Generate();
            if (!WriteMaterialFile(Absolute(path), asset, error) || !WriteMetaGuid(MetaPathFor(Absolute(path)), made, error))
                return false;
            if (guid)
                *guid = made;
            extraMaterials.push_back(path);
            return true;
        };
        Guid glass;
        if (!extra("Materials/M_Mirror.material", [](MaterialAsset& m) {
                m.Set("Roughness", MaterialValue::MakeFloat(0.f));
                m.Set("Metallic", MaterialValue::MakeFloat(1.f));
            })
            || !extra("Materials/M_Glass.material", [](MaterialAsset& m) { m.shader = kTransparentShader; }, &glass)
            || !extra("Materials/M_Translucent.material", [](MaterialAsset& m) { m.shader = kTranslucentShader; })   // (2026-10-15)
            || !extra("Materials/M_Cloth.material", [](MaterialAsset& m) {   // (2026-12-22: the test project's curtain)
                m.shader = kClothShader;
                m.Set("BaseColor", MaterialValue::MakeColor(float3(0.75f, 0.72f, 0.66f)));
                m.Set("Sheen", MaterialValue::MakeFloat(0.2f));
                m.Set("Roughness", MaterialValue::MakeFloat(0.6f));
                m.Set("Translucency", MaterialValue::MakeFloat(0.5f));
                m.Set("TransmissionColor", MaterialValue::MakeColor(float3(1.f, 0.95f, 0.85f)));
            })
            || !extra("Materials/M_Eye.material", [](MaterialAsset& m) { m.shader = kEyeShader; })   // (the same day: hazel, for the engine's Sphere)
            || !extra("Materials/M_Grass.material", [](MaterialAsset& m) { m.shader = kGrassShader; })   // (Deform D4, 2026-10-16)
            || !extra("Materials/M_Decal.material", [](MaterialAsset& m) {   // (decals D1: what Create > Decal puts on: a patch of dirt)
                m.shader = kDecalShader;
                m.Set("BaseColor", MaterialValue::MakeColor(float3(0.12f, 0.1f, 0.08f)));
                m.Set("Amount", MaterialValue::MakeFloat(0.8f));
            })
            // (No M_Water since 2026-10-17, the Water component holds the Water shader's settings itself.)
            || !extra("Materials/M_Emissive.material", [](MaterialAsset& m) {
                m.Set("Emission", MaterialValue::MakeColor(float3(1.f)));
            }))   // (no M_Sky_Atmosphere since decision 0006: the Sky holds its shader's settings)
            return false;
        if (glass.IsNull())
            ReadMetaGuid(MetaPathFor(Absolute("Materials/M_Glass.material")), glass, error);   // (one there already)

        // The scene: the environment and the post processing, a glass sphere on the sea (2026-11-13: "it looks so good"; a
        // cube before), the sun low over the horizon for a sunset (2026-10-16: "I LOVE the sunset
        // and want a unique default look"), and the sea (2026-10-23: "This system is too good not to show
        // off immediately"). Each a plain object, as Hierarchy > Create makes it.
        SceneFileData scene;
        scene.instances.push_back(PlainObjectFrom(AtmosphereObject()));
        scene.instances.push_back(PlainObjectFrom(PostProcessingObject()));
        InstanceData sphere = PlainObjectFrom(SphereObject(glass));
        sphere.position.y += 0.5f;   // (its pivot at its centre, 2026-11-18: resting where it did)
        scene.instances.push_back(sphere);
        InstanceData sun = PlainObject("Sun", "DirectionalLight");
        sun.position = float3(0.f, 3.f, 0.f);
        sun.rotation = kDefaultSunRotation;
        scene.instances.push_back(sun);
        InstanceData sea = PlainObject("Water", "Water");
        sea.position = float3(0.f, 0.f, 0.f);
        scene.instances.push_back(sea);
        if (!WriteMetaGuid(MetaPathFor(Absolute(scenePath)), Guid::Generate(), error))
            return false;
        if (!WriteTextFile(Absolute(scenePath), FormatSceneFile(UniqueInstanceIds(scene))))
        {
            error = "couldn't write Assets/" + scenePath;
            return false;
        }
        std::vector<std::string> written = { materialPath, scenePath };
        written.insert(written.end(), extraMaterials.begin(), extraMaterials.end());
        m_assets.Refresh(written);
        messages.push_back("New project: made " + materialPath + ", the other starter materials and " + scenePath);
        return true;
    }

    bool ProjectContent::CreateFogSample(std::string& scenePath, std::string& error)
    {
        // Two scenes: the room with the panel (FogTest), and the same with 30 small torches along its
        // walls (FogTorches, step F4b: many small lights next to one big one). Each is made if
        // it's missing, so a project from before the torches gets them too.
        const std::string testPath = "Scenes/FogTest.scene";
        const std::string torchesPath = "Scenes/FogTorches.scene";
        scenePath.clear();
        const AssetRecord* mesh = StockCubeMesh();
        const AssetRecord* cube = mesh ? EnsureStockCubePrefab(error) : nullptr;
        if (!mesh || !cube)
        {
            if (error.empty())
                error = "it's built from the engine's cube (assets/meshes/Cube.fbx), which is missing";
            return false;
        }
        std::error_code ec;
        const bool makeTest = !std::filesystem::exists(Absolute(testPath), ec);
        const bool makeTorches = !std::filesystem::exists(Absolute(torchesPath), ec);
        if (!makeTest && !makeTorches)
        {
            error = "Assets/" + testPath + " and Assets/" + torchesPath + " already exist";
            return false;
        }
        std::filesystem::create_directories(Absolute("Materials"), ec);
        std::filesystem::create_directories(Absolute("Prefabs"), ec);
        std::filesystem::create_directories(Absolute("Scenes"), ec);

        // A file with its sidecar, unless it's there already (then its GUID is used).
        auto ensure = [&](const std::string& path, const std::function<bool()>& write, Guid& guid) {
            if (ReadMetaGuid(MetaPathFor(Absolute(path)), guid, error) == MetaReadResult::Ok && std::filesystem::exists(Absolute(path), ec))
                return true;
            guid = Guid::Generate();
            return WriteMetaGuid(MetaPathFor(Absolute(path)), guid, error) && write();
        };

        // The panel's light: warm white, bright (a lamp seen through a doorway).
        Guid panelMaterial;
        if (!ensure("Materials/M_FogPanel.material", [&]() {
                MaterialAsset material;
                material.Set("BaseColor", MaterialValue::MakeColor(float3(0.1f)));
                material.Set("Emission", MaterialValue::MakeColor(float3(1.f, 0.92f, 0.8f)));
                material.Set("EmissionStrength", MaterialValue::MakeFloat(25.f));
                return WriteMaterialFile(Absolute("Materials/M_FogPanel.material"), material, error);
            }, panelMaterial))
            return false;

        // A torch's light: orange, small and bright (about a fortieth of the panel's power each).
        Guid torchMaterial;
        if (!ensure("Materials/M_FogTorch.material", [&]() {
                MaterialAsset material;
                material.Set("BaseColor", MaterialValue::MakeColor(float3(0.1f)));
                material.Set("Emission", MaterialValue::MakeColor(float3(1.f, 0.55f, 0.2f)));
                material.Set("EmissionStrength", MaterialValue::MakeFloat(60.f));
                return WriteMaterialFile(Absolute("Materials/M_FogTorch.material"), material, error);
            }, torchMaterial))
            return false;

        // The panel: the cube with the emissive material. The fog: a prefab with only a Fog component.
        auto writePrefab = [&](const std::string& path, const PrefabFileData& data) {
            if (!WriteTextFile(Absolute(path), FormatPrefabFile(data)))
            {
                error = "couldn't write Assets/" + path;
                return false;
            }
            return true;
        };
        Guid panelPrefab;
        if (!ensure("Prefabs/FogPanel.prefab", [&]() {
                PrefabFileData prefab;
                PrefabEntityData root;
                root.id = NewEntityId();
                root.name = "FogPanel";
                ComponentData staticMesh{ "StaticMesh#" + NewEntityId().substr(0, 4) };
                staticMesh.fields["mesh"] = mesh->guid.ToString();
                ComponentData slots{ "MaterialSlots#" + NewEntityId().substr(0, 4) };
                slots.fields[kStarterCubeSlot] = panelMaterial.ToString();
                root.components = { staticMesh, slots };
                prefab.entities.push_back(root);
                return writePrefab("Prefabs/FogPanel.prefab", prefab);
            }, panelPrefab))
            return false;
        Guid torchPrefab;
        if (!ensure("Prefabs/FogTorch.prefab", [&]() {
                PrefabFileData prefab;
                PrefabEntityData root;
                root.id = NewEntityId();
                root.name = "FogTorch";
                ComponentData staticMesh{ "StaticMesh#" + NewEntityId().substr(0, 4) };
                staticMesh.fields["mesh"] = mesh->guid.ToString();
                ComponentData slots{ "MaterialSlots#" + NewEntityId().substr(0, 4) };
                slots.fields[kStarterCubeSlot] = torchMaterial.ToString();
                root.components = { staticMesh, slots };
                prefab.entities.push_back(root);
                return writePrefab("Prefabs/FogTorch.prefab", prefab);
            }, torchPrefab))
            return false;
        Guid fogPrefab;
        if (!ensure("Prefabs/Fog.prefab", [&]() {
                PrefabFileData prefab;
                PrefabEntityData root;
                root.id = NewEntityId();
                root.name = "Fog";
                ComponentData fog{ "HeightFog#" + NewEntityId().substr(0, 4) };
                fog.fields = WithDefaults(*FindValueType("HeightFog"), Json::Value(Json::objectValue));
                fog.fields["attenuationDistance"] = 12.0;   // thick: the room's far wall half hidden
                fog.fields["baseHeight"] = 4.0;            // the room's height: even fog inside
                fog.fields["maximumHeight"] = 10.0;
                fog.fields["anisotropy"] = 0.6;
                fog.fields["maxDistance"] = 32.0;        // the room and the panel: the grid's slices spent where they show
                root.components = { fog };
                prefab.entities.push_back(root);
                return writePrefab("Prefabs/Fog.prefab", prefab);
            }, fogPrefab))
            return false;

        // The room: 10 x 4 x 10 m inside, walls 0.2 m thick, a 1.6 x 2.6 m doorway in the south
        // wall, the panel 3 m outside it facing in. Positions below are each cube's bottom centre;
        // the cube's pivot is on its corner (2026-10-15), so they are moved by half the size.
        auto room = [&](bool torches) {
            SceneFileData scene;
            auto place = [&](const Guid& prefab, const std::string& path, const std::string& name, float3 position, float3 scale) {
                if (prefab != fogPrefab)   // (every prefab here but the fog is the cube)
                    position -= float3(0.5f * scale.x, 0.f, 0.5f * scale.z);
                InstanceData instance;
                instance.id = NewEntityId();
                instance.prefab = prefab;
                instance.prefabPath = path;
                instance.name = name;
                instance.position = position;
                instance.scale = scale;
                scene.instances.push_back(instance);
            };
            const Guid cubeGuid = cube->guid;
            const std::string cubePath = cube->path;
            place(cubeGuid, cubePath, "Floor", float3(0.f, -0.2f, 0.f), float3(10.4f, 0.2f, 10.4f));
            place(cubeGuid, cubePath, "Ceiling", float3(0.f, 4.f, 0.f), float3(10.4f, 0.2f, 10.4f));
            place(cubeGuid, cubePath, "Wall North", float3(0.f, 0.f, 5.1f), float3(10.4f, 4.f, 0.2f));
            place(cubeGuid, cubePath, "Wall West", float3(-5.1f, 0.f, 0.f), float3(0.2f, 4.f, 10.f));
            place(cubeGuid, cubePath, "Wall East", float3(5.1f, 0.f, 0.f), float3(0.2f, 4.f, 10.f));
            place(cubeGuid, cubePath, "Wall South Left", float3(-3.f, 0.f, -5.1f), float3(4.4f, 4.f, 0.2f));
            place(cubeGuid, cubePath, "Wall South Right", float3(3.f, 0.f, -5.1f), float3(4.4f, 4.f, 0.2f));
            place(cubeGuid, cubePath, "Above the Door", float3(0.f, 2.6f, -5.1f), float3(1.6f, 1.4f, 0.2f));
            place(cubeGuid, cubePath, "Pillar", float3(-1.5f, 0.f, 1.5f), float3(0.4f, 4.f, 0.4f));
            place(panelPrefab, "Prefabs/FogPanel.prefab", "Light Panel", float3(0.f, 0.3f, -8.f), float3(3.f, 3.f, 0.1f));
            place(fogPrefab, "Prefabs/Fog.prefab", "Fog", float3(0.f), float3(1.f));
            if (torches)
            {
                // Ten along each of the west, east and north walls, 2.2 m up, 12 cm cubes.
                const float3 size(0.12f);
                for (int i = 0; i < 10; ++i)
                {
                    const float along = -4.05f + 0.9f * float(i);
                    const std::string n = std::to_string(i + 1);
                    place(torchPrefab, "Prefabs/FogTorch.prefab", "Torch West " + n, float3(-4.9f, 2.2f, along), size);
                    place(torchPrefab, "Prefabs/FogTorch.prefab", "Torch East " + n, float3(4.9f, 2.2f, along), size);
                    place(torchPrefab, "Prefabs/FogTorch.prefab", "Torch North " + n, float3(along, 2.2f, 4.9f), size);
                }
            }
            return scene;
        };
        auto writeScene = [&](const std::string& path, const SceneFileData& scene) {
            if (!WriteMetaGuid(MetaPathFor(Absolute(path)), Guid::Generate(), error))
                return false;
            if (!WriteTextFile(Absolute(path), FormatSceneFile(UniqueInstanceIds(scene))))
            {
                error = "couldn't write Assets/" + path;
                return false;
            }
            messages.push_back("Made the fog test scene " + path);
            if (scenePath.empty())
                scenePath = path;
            return true;
        };
        if (makeTest && !writeScene(testPath, room(false)))
            return false;
        if (makeTorches && !writeScene(torchesPath, room(true)))
            return false;
        m_assets.Refresh({ "Materials/M_FogPanel.material", "Materials/M_FogTorch.material", "Prefabs/FogPanel.prefab",
            "Prefabs/FogTorch.prefab", "Prefabs/Fog.prefab", testPath, torchesPath });
        return true;
    }

    bool ProjectContent::CreateGlassSample(std::string& scenePath, std::string& error)
    {
        scenePath = "Scenes/GlassTest.scene";
        const AssetRecord* cubeMesh = StockCubeMesh();
        if (!cubeMesh)
        {
            error = "it's built from the engine's cube (assets/meshes/Cube.fbx), which is missing";
            return false;
        }
        std::error_code ec;
        if (std::filesystem::exists(Absolute(scenePath), ec))
        {
            error = "Assets/" + scenePath + " already exists";
            return false;
        }
        for (const char* folder : { "Models", "Materials/GlassTest", "Prefabs/GlassTest", "Scenes" })
            std::filesystem::create_directories(Absolute(folder), ec);
        std::vector<std::string> made;

        // A file with its sidecar, unless it's there already (then its GUID is used).
        auto ensure = [&](const std::string& path, const std::function<bool()>& write, Guid& guid) {
            if (ReadMetaGuid(MetaPathFor(Absolute(path)), guid, error) == MetaReadResult::Ok && std::filesystem::exists(Absolute(path), ec))
                return true;
            guid = Guid::Generate();
            made.push_back(path);
            return WriteMetaGuid(MetaPathFor(Absolute(path)), guid, error) && write();
        };
        auto writeText = [&](const std::string& path, const std::string& text) {
            if (WriteTextFile(Absolute(path), text))
                return true;
            error = "couldn't write Assets/" + path;
            return false;
        };

        Guid sphereMesh, quadMesh;
        if (!ensure("Models/SM_Sphere.fbx", [&]() { return writeText("Models/SM_Sphere.fbx", SampleSphereFbx()); }, sphereMesh)
            || !ensure("Models/SM_Quad.fbx", [&]() { return writeText("Models/SM_Quad.fbx", SampleQuadFbx()); }, quadMesh))
            return false;

        // The materials: glass on the Transparent shader, and plain Standard ones around it.
        auto material = [&](const std::string& name, const std::function<void(MaterialAsset&)>& set, Guid& guid) {
            const std::string path = "Materials/GlassTest/" + name + ".material";
            return ensure(path, [&]() {
                MaterialAsset asset;
                set(asset);
                return WriteMaterialFile(Absolute(path), asset, error);
            }, guid);
        };
        auto glass = [&](const std::string& name, const std::function<void(MaterialAsset&)>& set, Guid& guid) {
            return material(name, [&](MaterialAsset& asset) {
                asset.shader = kTransparentShader;
                set(asset);
            }, guid);
        };
        auto standard = [&](const std::string& name, float3 color, Guid& guid) {
            return material(name, [&](MaterialAsset& asset) { asset.Set("BaseColor", MaterialValue::MakeColor(color)); }, guid);
        };
        Guid clear, frosted, diamond, green, water, window, red, white, blue, floor, light;
        if (!glass("M_GlassClear", [](MaterialAsset&) {}, clear)
            || !glass("M_GlassFrosted", [](MaterialAsset& m) { m.Set("Roughness", MaterialValue::MakeFloat(0.25f)); }, frosted)
            || !glass("M_Diamond", [](MaterialAsset& m) { m.Set("IOR", MaterialValue::MakeFloat(2.42f)); }, diamond)
            || !glass("M_GlassGreen", [](MaterialAsset& m) {
                   // Bottle green: the colour after 10 cm of glass (the default Color Distance).
                   m.Set("Color", MaterialValue::MakeColor(float3(0.3f, 0.7f, 0.35f)));
               }, green)
            || !glass("M_Water", [](MaterialAsset& m) {
                   m.Set("IOR", MaterialValue::MakeFloat(1.33f));
                   m.Set("Color", MaterialValue::MakeColor(float3(0.6f, 0.85f, 0.88f)));
                   m.Set("ColorDistance", MaterialValue::MakeFloat(0.5f));
               }, water)
            || !glass("M_WindowThin", [](MaterialAsset& m) {
                   m.Set("Thin", MaterialValue::MakeToggle(true));
                   m.Set("Color", MaterialValue::MakeColor(float3(0.9f, 0.97f, 0.95f)));
               }, window)
            || !standard("M_StripeRed", float3(0.75f, 0.08f, 0.06f), red)
            || !standard("M_StripeWhite", float3(0.8f), white)
            || !standard("M_StripeBlue", float3(0.06f, 0.15f, 0.7f), blue)
            || !standard("M_Floor", float3(0.45f), floor)
            || !material("M_Light", [](MaterialAsset& m) {
                   m.Set("BaseColor", MaterialValue::MakeColor(float3(0.1f)));
                   m.Set("Emission", MaterialValue::MakeColor(float3(1.f, 0.95f, 0.88f)));
                   m.Set("EmissionStrength", MaterialValue::MakeFloat(12.f));
               }, light))
            return false;

        // A prefab per mesh and material.
        auto prefab = [&](const std::string& name, const Guid& mesh, const char* slot, const Guid& materialGuid, Guid& guid) {
            const std::string path = "Prefabs/GlassTest/" + name + ".prefab";
            return ensure(path, [&]() {
                PrefabFileData data;
                PrefabEntityData root;
                root.id = NewEntityId();
                root.name = name;
                ComponentData staticMesh{ "StaticMesh#" + NewEntityId().substr(0, 4) };
                staticMesh.fields["mesh"] = mesh.ToString();
                ComponentData slots{ "MaterialSlots#" + NewEntityId().substr(0, 4) };
                slots.fields[slot] = materialGuid.ToString();
                root.components = { staticMesh, slots };
                data.entities.push_back(root);
                return writeText(path, FormatPrefabFile(data));
            }, guid);
        };
        const Guid cube = cubeMesh->guid;
        Guid pClear, pFrosted, pDiamond, pGreen, pWater, pRedCube, pPaneSolid, pPaneThin, pRed, pWhite, pBlue, pFloor, pLight;
        if (!prefab("GlassSphere", sphereMesh, kSampleSphereSlot, clear, pClear)
            || !prefab("FrostedSphere", sphereMesh, kSampleSphereSlot, frosted, pFrosted)
            || !prefab("DiamondSphere", sphereMesh, kSampleSphereSlot, diamond, pDiamond)
            || !prefab("GreenGlassBlock", cube, kStarterCubeSlot, green, pGreen)
            || !prefab("WaterBlock", cube, kStarterCubeSlot, water, pWater)
            || !prefab("RedCube", cube, kStarterCubeSlot, red, pRedCube)
            || !prefab("PaneSolid", cube, kStarterCubeSlot, clear, pPaneSolid)
            || !prefab("PaneThin", quadMesh, kSampleQuadSlot, window, pPaneThin)
            || !prefab("StripeRed", cube, kStarterCubeSlot, red, pRed)
            || !prefab("StripeWhite", cube, kStarterCubeSlot, white, pWhite)
            || !prefab("StripeBlue", cube, kStarterCubeSlot, blue, pBlue)
            || !prefab("Floor", cube, kStarterCubeSlot, floor, pFloor)
            || !prefab("LightPanel", cube, kStarterCubeSlot, light, pLight))
            return false;

        // The scene, seen from +Z (the editor's camera starts looking along -Z): a striped wall
        // 2.5 m behind a row of glass, the panes either side, the light panel above and in front.
        // Positions are each object's bottom centre: the cube's pivot is on its corner (the author,
        // 2026-10-15), so cubes are moved by half their size; the sphere and the quad have theirs there.
        SceneFileData scene;
        const std::set<Guid> cubes = { pGreen, pWater, pRedCube, pPaneSolid, pRed, pWhite, pBlue, pFloor, pLight };
        auto place = [&](const Guid& prefabGuid, const std::string& name, float3 position, float3 scale) {
            if (cubes.count(prefabGuid))
                position -= float3(0.5f * scale.x, 0.f, 0.5f * scale.z);
            InstanceData instance;
            instance.id = NewEntityId();
            instance.prefab = prefabGuid;
            instance.prefabPath = "Prefabs/GlassTest/" + name + ".prefab";
            instance.name = name;
            instance.position = position;
            instance.scale = scale;
            scene.instances.push_back(instance);
        };
        place(pFloor, "Floor", float3(0.f, -0.2f, 0.f), float3(12.f, 0.2f, 12.f));
        for (int i = 0; i < 12; ++i)
        {
            const Guid& stripe = i % 3 == 0 ? pRed : i % 3 == 1 ? pWhite : pBlue;
            const char* name = i % 3 == 0 ? "StripeRed" : i % 3 == 1 ? "StripeWhite" : "StripeBlue";
            place(stripe, name, float3(-2.75f + 0.5f * float(i), 0.f, -2.5f), float3(0.5f, 3.f, 0.1f));
        }
        place(pClear, "GlassSphere", float3(-2.4f, 0.f, 0.f), float3(1.f));
        place(pFrosted, "FrostedSphere", float3(-1.2f, 0.f, 0.f), float3(1.f));
        place(pGreen, "GreenGlassBlock", float3(0.f, 0.f, 0.f), float3(0.6f));
        place(pWater, "WaterBlock", float3(1.2f, 0.f, 0.f), float3(0.8f, 0.6f, 0.8f));
        place(pRedCube, "RedCube", float3(1.2f, 0.1f, 0.f), float3(0.25f));   // (in the water)
        place(pDiamond, "DiamondSphere", float3(2.4f, 0.f, 0.f), float3(0.5f));
        place(pPaneSolid, "PaneSolid", float3(-3.9f, 0.f, -1.f), float3(1.2f, 1.6f, 0.02f));
        place(pPaneThin, "PaneThin", float3(3.9f, 0.f, -1.f), float3(1.2f, 1.6f, 1.f));
        place(pLight, "LightPanel", float3(0.f, 4.f, 2.f), float3(3.f, 0.1f, 1.5f));
        if (!WriteMetaGuid(MetaPathFor(Absolute(scenePath)), Guid::Generate(), error) || !writeText(scenePath, FormatSceneFile(UniqueInstanceIds(scene))))
            return false;
        made.push_back(scenePath);
        messages.push_back("Made the glass test scene " + scenePath);
        m_assets.Refresh(made);
        return true;
    }

    namespace
    {
        // The wind test's shader (Deform D1): a project shader, as a project's own would be, with a
        // Lean function from the library's wind helper (docs/shaders.md, "Lean").
        const char* kLeanTestShader = R"(// Lean Test (made by --create-wind-sample, Deform D1): a plain surface whose objects lean in the
// scene's wind. Lean returns how far the top moves per metre of height; LeanWithWind (the library's
// surface/Wind.hlsli) tilts with the wind, less for stiffer things, and saturates in strong wind.
//
// [Shader] name "Lean Test" model Standard lean
// [Property] color BaseColor = (0.32, 0.55, 0.22) "Base Color"
// [Property] float Roughness = 0.6 range(0, 1) "Roughness"
// [Property] float LeanStrength = 1 range(0, 4) "Lean Strength"
// [Property] float Stiffness = 0.3 range(0, 1) "Stiffness"

void Surface(SurfaceInput input, inout SurfaceOutput o)
{
    o.baseColor = BaseColor;
    o.roughness = Roughness;
}

float3 Lean(LeanInput input)
{
    return LeanWithWind(input.wind, LeanStrength, Stiffness);
}
)";
    }

    namespace
    {
        // The deform test's shader (Deform D2): Lean tilts each clump with the wind; Deform bends its
        // blades over (BendByHeight) and adds a flutter of their own.
        const char* kBendTestShader = R"(// Bend Test (made by --create-deform-sample, Deform D2): grass that leans and bends in the
// scene's wind. Lean tilts the whole clump (cheap, at any count); Deform bends the blades over and
// makes them flutter, in the mesh's own space (y up, metres, pivot on the ground). The clumps share
// a few bent copies of the mesh (the material's Copies), each a different moment of the sway, so
// neighbours bend out of step. Clumps turned around their up axis bend their own way round.
//
// [Shader] name "Bend Test" model Standard lean deform
// [Property] color BaseColor = (0.3, 0.55, 0.16) "Base Color"
// [Property] float Roughness = 0.55 range(0, 1) "Roughness"
// [Property] float LeanStrength = 0.4 range(0, 4) "Lean Strength"
// [Property] float BendStrength = 1.5 range(0, 4) "Bend Strength"
// [Property] float Flutter = 1 range(0, 4) "Flutter"
// [Property] float Stiffness = 0.3 range(0, 1) "Stiffness"

void Surface(SurfaceInput input, inout SurfaceOutput o)
{
    o.baseColor = BaseColor * lerp(0.55, 1.0, input.uv.y);   // (darker towards the roots)
    o.roughness = Roughness;
}

float3 Lean(LeanInput input)
{
    return LeanWithWind(input.wind, LeanStrength, Stiffness);
}

void Deform(inout DeformVertex v, DeformInput input)
{
    // The bend: the tips move with the wind, less for stiffer grass.
    float3 bend = input.wind * (BendStrength * 0.04 / (1.0 + 4.0 * Stiffness));
    // The flutter: quick small sways, each blade its own (from where it stands), more in more wind.
    const float seed = v.position.x * 23.0 + v.position.z * 17.0 + input.phase * 6.2831853;
    const float strength = Flutter * 0.015 * (1.0 + 0.3 * length(input.wind));
    bend += float3(sin(input.time * 7.0 + seed), 0.0, cos(input.time * 5.3 + seed * 1.7)) * strength;
    BendByHeight(v, bend, 1.0);
}
)";
    }

    bool ProjectContent::CreateDeformSample(std::string& scenePath, std::string& error)
    {
        scenePath = "Scenes/DeformTest.scene";
        if (!StockCubeMesh())
        {
            error = "it's built from the engine's cube (assets/meshes/Cube.fbx), which is missing";
            return false;
        }
        std::error_code ec;
        if (std::filesystem::exists(Absolute(scenePath), ec))
        {
            error = "Assets/" + scenePath + " already exists";
            return false;
        }
        for (const char* folder : { "Models", "Shaders/DeformTest", "Materials/DeformTest", "Prefabs/DeformTest", "Scenes" })
            std::filesystem::create_directories(Absolute(folder), ec);
        std::vector<std::string> made;
        auto ensure = [&](const std::string& path, const std::function<bool()>& write, Guid& guid) {
            if (ReadMetaGuid(MetaPathFor(Absolute(path)), guid, error) == MetaReadResult::Ok && std::filesystem::exists(Absolute(path), ec))
                return true;
            guid = Guid::Generate();
            made.push_back(path);
            return WriteMetaGuid(MetaPathFor(Absolute(path)), guid, error) && write();
        };
        auto writeText = [&](const std::string& path, const std::string& text) {
            if (WriteTextFile(Absolute(path), text))
                return true;
            error = "couldn't write Assets/" + path;
            return false;
        };
        Guid grassMesh, shader, grassMaterial, ground;
        if (!ensure("Models/SM_Grass.fbx", [&]() { return writeText("Models/SM_Grass.fbx", SampleGrassFbx()); }, grassMesh)
            || !ensure("Shaders/DeformTest/BendTest.surface.hlsl", [&]() { return writeText("Shaders/DeformTest/BendTest.surface.hlsl", kBendTestShader); }, shader))
            return false;
        auto material = [&](const std::string& name, const std::function<void(MaterialAsset&)>& set, Guid& guid) {
            const std::string path = "Materials/DeformTest/" + name + ".material";
            return ensure(path, [&]() {
                MaterialAsset asset;
                set(asset);
                return WriteMaterialFile(Absolute(path), asset, error);
            }, guid);
        };
        if (!material("M_BendTest", [&](MaterialAsset& m) { m.shader = shader; }, grassMaterial)
            || !material("M_DeformFloor", [](MaterialAsset& m) { m.Set("BaseColor", MaterialValue::MakeColor(float3(0.33f, 0.27f, 0.2f))); }, ground))
            return false;
        auto meshPrefab = [&](const std::string& name, const Guid& mesh, const char* slot, const Guid& materialGuid, Guid& guid) {
            const std::string path = "Prefabs/DeformTest/" + name + ".prefab";
            return ensure(path, [&]() {
                PrefabFileData data;
                PrefabEntityData root;
                root.id = NewEntityId();
                root.name = name;
                ComponentData staticMesh{ "StaticMesh#" + NewEntityId().substr(0, 4) };
                staticMesh.fields["mesh"] = mesh.ToString();
                ComponentData slots{ "MaterialSlots#" + NewEntityId().substr(0, 4) };
                slots.fields[slot] = materialGuid.ToString();
                root.components = { staticMesh, slots };
                data.entities.push_back(root);
                return writeText(path, FormatPrefabFile(data));
            }, guid);
        };
        Guid clump, floor;
        const AssetRecord* cube = StockCubeMesh();
        if (!meshPrefab("GrassClump", grassMesh, kSampleGrassSlot, grassMaterial, clump)
            || !meshPrefab("DeformFloor", cube->guid, kStarterCubeSlot, ground, floor))
            return false;

        // The scene: a 30 by 30 field of clumps on a floor, a little irregular, none turned (so every
        // clump bends with the wind: they share a few bent copies), and the light and wind.
        SceneFileData scene;
        auto place = [&](const Guid& prefabGuid, const std::string& path, const std::string& name, float3 position, float3 scale) {
            InstanceData instance;
            instance.id = NewEntityId();
            instance.prefab = prefabGuid;
            instance.prefabPath = path;
            instance.name = name;
            instance.position = position;
            instance.scale = scale;
            scene.instances.push_back(instance);
        };
        place(floor, "Prefabs/DeformTest/DeformFloor.prefab", "DeformFloor", float3(-8.f, -0.1f, -8.f), float3(16.f, 0.1f, 16.f));
        constexpr int kSide = 30;
        const float spacing = 0.35f;
        for (int z = 0; z < kSide; ++z)
            for (int x = 0; x < kSide; ++x)
            {
                const float jx = 0.12f * std::sin(float(x * 7 + z * 13));
                const float jz = 0.12f * std::cos(float(x * 11 + z * 5));
                const float size = 0.8f + 0.25f * std::sin(float(x * 3 + z * 17));
                place(clump, "Prefabs/DeformTest/GrassClump.prefab", "GrassClump",
                    float3((float(x) - kSide * 0.5f) * spacing + jx, 0.f, (float(z) - kSide * 0.5f) * spacing + jz), float3(size));
            }
        if (!AddSampleSettings(scene, "Prefabs/DeformTest", made, error))
            return false;
        if (!WriteMetaGuid(MetaPathFor(Absolute(scenePath)), Guid::Generate(), error) || !writeText(scenePath, FormatSceneFile(UniqueInstanceIds(scene))))
            return false;
        made.push_back(scenePath);
        messages.push_back("Made the deform test scene " + scenePath + " (" + std::to_string(kSide * kSide) + " grass clumps)");
        m_assets.Refresh(made);
        return true;
    }

    bool ProjectContent::CreateWindSample(std::string& scenePath, std::string& error)
    {
        scenePath = "Scenes/WindTest.scene";
        const AssetRecord* cubeMesh = StockCubeMesh();
        if (!cubeMesh)
        {
            error = "it's built from the engine's cube (assets/meshes/Cube.fbx), which is missing";
            return false;
        }
        std::error_code ec;
        if (std::filesystem::exists(Absolute(scenePath), ec))
        {
            error = "Assets/" + scenePath + " already exists";
            return false;
        }
        for (const char* folder : { "Shaders/WindTest", "Materials/WindTest", "Prefabs/WindTest", "Scenes" })
            std::filesystem::create_directories(Absolute(folder), ec);
        std::vector<std::string> made;
        auto ensure = [&](const std::string& path, const std::function<bool()>& write, Guid& guid) {
            if (ReadMetaGuid(MetaPathFor(Absolute(path)), guid, error) == MetaReadResult::Ok && std::filesystem::exists(Absolute(path), ec))
                return true;
            guid = Guid::Generate();
            made.push_back(path);
            return WriteMetaGuid(MetaPathFor(Absolute(path)), guid, error) && write();
        };
        auto writeText = [&](const std::string& path, const std::string& text) {
            if (WriteTextFile(Absolute(path), text))
                return true;
            error = "couldn't write Assets/" + path;
            return false;
        };

        // The shader, a material on it, a plain floor material.
        Guid shader, leaning, ground;
        if (!ensure("Shaders/WindTest/LeanTest.surface.hlsl", [&]() { return writeText("Shaders/WindTest/LeanTest.surface.hlsl", kLeanTestShader); }, shader))
            return false;
        auto material = [&](const std::string& name, const std::function<void(MaterialAsset&)>& set, Guid& guid) {
            const std::string path = "Materials/WindTest/" + name + ".material";
            return ensure(path, [&]() {
                MaterialAsset asset;
                set(asset);
                return WriteMaterialFile(Absolute(path), asset, error);
            }, guid);
        };
        if (!material("M_LeanTest", [&](MaterialAsset& m) { m.shader = shader; }, leaning)
            || !material("M_WindFloor", [](MaterialAsset& m) { m.Set("BaseColor", MaterialValue::MakeColor(float3(0.4f, 0.36f, 0.3f))); }, ground))
            return false;

        // Prefabs: a stalk (the cube, leaning) and the floor (the light and the wind: AddSampleSettings).
        auto meshPrefab = [&](const std::string& name, const Guid& materialGuid, Guid& guid) {
            const std::string path = "Prefabs/WindTest/" + name + ".prefab";
            return ensure(path, [&]() {
                PrefabFileData data;
                PrefabEntityData root;
                root.id = NewEntityId();
                root.name = name;
                ComponentData staticMesh{ "StaticMesh#" + NewEntityId().substr(0, 4) };
                staticMesh.fields["mesh"] = cubeMesh->guid.ToString();
                ComponentData slots{ "MaterialSlots#" + NewEntityId().substr(0, 4) };
                slots.fields[kStarterCubeSlot] = materialGuid.ToString();
                root.components = { staticMesh, slots };
                data.entities.push_back(root);
                return writeText(path, FormatPrefabFile(data));
            }, guid);
        };
        Guid stalk, floor;
        if (!meshPrefab("Stalk", leaning, stalk) || !meshPrefab("WindFloor", ground, floor))
            return false;

        // The scene: a 40 by 40 field of stalks 1.2 m tall on a floor, with the project's Settings and
        // Sun (or the sample's own: AddSampleSettings). The cube's pivot is on its
        // corner (2026-10-15), so each stalk leans about a bottom corner.
        SceneFileData scene;
        auto place = [&](const Guid& prefabGuid, const std::string& path, const std::string& name, float3 position, float3 scale) {
            InstanceData instance;
            instance.id = NewEntityId();
            instance.prefab = prefabGuid;
            instance.prefabPath = path;
            instance.name = name;
            instance.position = position;
            instance.scale = scale;
            scene.instances.push_back(instance);
        };
        place(floor, "Prefabs/WindTest/WindFloor.prefab", "WindFloor", float3(-15.f, -0.1f, -15.f), float3(30.f, 0.1f, 30.f));
        constexpr int kSide = 40;
        const float spacing = 0.6f;
        for (int z = 0; z < kSide; ++z)
            for (int x = 0; x < kSide; ++x)
            {
                // A little irregular, so the field doesn't read as a grid.
                const float jx = 0.18f * std::sin(float(x * 7 + z * 13));
                const float jz = 0.18f * std::cos(float(x * 11 + z * 5));
                const float height = 1.2f * (0.8f + 0.2f * std::sin(float(x * 3 + z * 17)));
                place(stalk, "Prefabs/WindTest/Stalk.prefab", "Stalk",
                    float3((float(x) - kSide * 0.5f) * spacing + jx, 0.f, (float(z) - kSide * 0.5f) * spacing + jz), float3(0.12f, height, 0.12f));
            }
        if (!AddSampleSettings(scene, "Prefabs/WindTest", made, error))
            return false;
        if (!WriteMetaGuid(MetaPathFor(Absolute(scenePath)), Guid::Generate(), error) || !writeText(scenePath, FormatSceneFile(UniqueInstanceIds(scene))))
            return false;
        made.push_back(scenePath);
        messages.push_back("Made the wind test scene " + scenePath + " (" + std::to_string(kSide * kSide) + " leaning stalks)");
        m_assets.Refresh(made);
        return true;
    }

    namespace
    {
        // The wave test's shader (Deform D5): summed Gerstner waves, worked out where each vertex
        // really is in the world, so tiles of a Per Instance material meet at their edges.
        const char* kWaveTestShader = R"(// Wave Test (made by --create-wave-sample, Deform D5): water whose surface really rises and falls,
// from a sum of Gerstner waves (crests sharpen and troughs flatten, as real swell does). Its material
// is Per Instance, so each tile is moved where it really stands and neighbouring tiles' waves meet
// at their edges, whichever way a tile is turned. A test of the engine, not the Water shader (colour
// by depth, foam and refraction come with that one, later).
//
// [Shader] name "Wave Test" model Standard deform
// [Property] color BaseColor = (0.015, 0.045, 0.06) "Base Color"
// [Property] float Roughness = 0.03 range(0, 1) "Roughness"
// [Property] float WaveHeight = 0.35 range(0, 4) "Wave Height"
// [Property] float WaveLength = 7 range(0.5, 100) "Wave Length"
// [Property] float WaveDirection = 30 range(0, 360) "Direction"
// [Property] float Choppiness = 0.6 range(0, 1) "Choppiness"
// [Property] float WaveSpeed = 1 range(0, 4) "Speed"

void Surface(SurfaceInput input, inout SurfaceOutput o)
{
    o.baseColor = BaseColor;
    o.roughness = Roughness;
    o.metallic = 0.0;
}

// The waves at `p` (metres, across the water) at time `t`: how far the surface there moves, and its
// normal. Six waves, each 0.62 times as long as the one before, turned a little from Direction;
// all equally steep (Wave Height is the longest one's, crest to trough). Wave Length is the
// longest one's, in metres; longer waves travel faster, as in deep water.
void WaveTestWaves(float2 p, float t, out float3 offset, out float3 normal)
{
    const float turns[6] = { 0.0, 23.0, -31.0, 58.0, -67.0, 12.0 };
    const float starts[6] = { 0.0, 1.7, 4.1, 2.6, 5.3, 0.9 };
    const float longest = max(WaveLength, 0.1);
    float waveLength = longest;
    offset = 0.0;
    normal = float3(0.0, 1.0, 0.0);
    for (int i = 0; i < 6; ++i)
    {
        const float angle = radians(WaveDirection + turns[i]);
        const float2 d = float2(cos(angle), sin(angle));
        const float k = 6.2831853 / waveLength;
        const float a = WaveHeight * 0.5 * waveLength / longest;
        const float w = sqrt(9.81 * k) * WaveSpeed;
        // How far points slide towards the crests: at most enough that the crests just come to a point.
        const float q = a > 0.0 ? saturate(Choppiness) / (k * a * 6.0) : 0.0;
        const float theta = k * dot(d, p) - w * t + starts[i];
        const float s = sin(theta), c = cos(theta);
        offset += float3(q * a * d.x * c, a * s, q * a * d.y * c);
        normal -= float3(d.x * k * a * c, q * k * a * s, d.y * k * a * c);
        waveLength *= 0.62;
    }
    normal = dot(normal, normal) > 1e-8 ? normalize(normal) : float3(0.0, 1.0, 0.0);
}

void Deform(inout DeformVertex v, DeformInput input)
{
    float3 offset, normal;
    WaveTestWaves(input.worldPosition.xz, input.time, offset, normal);
    MoveInWorld(v, input, offset, normal);   // (in the world, whatever the tile's turn)
}
)";
    }

    bool ProjectContent::EnsureWaveAssets(std::vector<std::string>& made, Guid& tile, Guid& pillar, std::string& error)
    {
        const AssetRecord* cube = StockCubeMesh();
        if (!cube)
        {
            error = "it's built from the engine's cube (assets/meshes/Cube.fbx), which is missing";
            return false;
        }
        std::error_code ec;
        for (const char* folder : { "Models", "Shaders/WaveTest", "Materials/WaveTest", "Prefabs/WaveTest" })
            std::filesystem::create_directories(Absolute(folder), ec);
        auto ensure = [&](const std::string& path, const std::function<bool()>& write, Guid& guid) {
            if (ReadMetaGuid(MetaPathFor(Absolute(path)), guid, error) == MetaReadResult::Ok && std::filesystem::exists(Absolute(path), ec))
                return true;
            guid = Guid::Generate();
            made.push_back(path);
            return WriteMetaGuid(MetaPathFor(Absolute(path)), guid, error) && write();
        };
        auto writeText = [&](const std::string& path, const std::string& text) {
            if (WriteTextFile(Absolute(path), text))
                return true;
            error = "couldn't write Assets/" + path;
            return false;
        };
        Guid tileMesh, shader, water, stone;
        if (!ensure("Models/SM_WaterTile.fbx", [&]() { return writeText("Models/SM_WaterTile.fbx", SampleWaterTileFbx()); }, tileMesh)
            || !ensure("Shaders/WaveTest/WaveTest.surface.hlsl", [&]() { return writeText("Shaders/WaveTest/WaveTest.surface.hlsl", kWaveTestShader); }, shader))
            return false;
        auto material = [&](const std::string& name, const std::function<void(MaterialAsset&)>& set, Guid& guid) {
            const std::string path = "Materials/WaveTest/" + name + ".material";
            return ensure(path, [&]() {
                MaterialAsset asset;
                set(asset);
                return WriteMaterialFile(Absolute(path), asset, error);
            }, guid);
        };
        if (!material("M_WaveTest", [&](MaterialAsset& m) { m.shader = shader; m.perInstance = true; }, water)
            || !material("M_WavePillar", [](MaterialAsset& m) { m.Set("BaseColor", MaterialValue::MakeColor(float3(0.5f, 0.46f, 0.4f))); }, stone))
            return false;
        auto meshPrefab = [&](const std::string& name, const Guid& mesh, const char* slot, const Guid& materialGuid, Guid& guid) {
            const std::string path = "Prefabs/WaveTest/" + name + ".prefab";
            return ensure(path, [&]() {
                PrefabFileData data;
                PrefabEntityData root;
                root.id = NewEntityId();
                root.name = name;
                ComponentData staticMesh{ "StaticMesh#" + NewEntityId().substr(0, 4) };
                staticMesh.fields["mesh"] = mesh.ToString();
                ComponentData slots{ "MaterialSlots#" + NewEntityId().substr(0, 4) };
                slots.fields[slot] = materialGuid.ToString();
                root.components = { staticMesh, slots };
                data.entities.push_back(root);
                return writeText(path, FormatPrefabFile(data));
            }, guid);
        };
        if (!meshPrefab("WaterTile", tileMesh, kSampleWaterTileSlot, water, tile)
            || !meshPrefab("WavePillar", cube->guid, kStarterCubeSlot, stone, pillar))
            return false;

        return true;
    }

    bool ProjectContent::CreateWaveSample(std::string& scenePath, std::string& error)
    {
        scenePath = "Scenes/WaveTest.scene";
        const AssetRecord* cube = StockCubeMesh();
        if (!cube)
        {
            error = "it's built from the engine's cube (assets/meshes/Cube.fbx), which is missing";
            return false;
        }
        std::error_code ec;
        if (std::filesystem::exists(Absolute(scenePath), ec))
        {
            error = "Assets/" + scenePath + " already exists";
            return false;
        }
        std::vector<std::string> made;
        Guid tile, pillar;
        std::filesystem::create_directories(Absolute("Scenes"), ec);
        if (!EnsureWaveAssets(made, tile, pillar, error))
            return false;
        auto writeText = [&](const std::string& path, const std::string& text) {
            if (WriteTextFile(Absolute(path), text))
                return true;
            error = "couldn't write Assets/" + path;
            return false;
        };

        // The scene: 3 by 3 tiles edge to edge, each turned its own multiple of 90 degrees (so a
        // seam would show if a tile's waves were its own rather than the world's), a few pillars
        // standing in the water for shadows and reflections on the waves, and the light.
        SceneFileData scene;
        auto place = [&](const Guid& prefabGuid, const std::string& path, const std::string& name, float3 position, float3 rotation, float3 scale) {
            InstanceData instance;
            instance.id = NewEntityId();
            instance.prefab = prefabGuid;
            instance.prefabPath = path;
            instance.name = name;
            instance.position = position;
            instance.rotation = rotation;
            instance.scale = scale;
            scene.instances.push_back(instance);
        };
        constexpr int kSide = 3;
        for (int z = 0; z < kSide; ++z)
            for (int x = 0; x < kSide; ++x)
                place(tile, "Prefabs/WaveTest/WaterTile.prefab", "WaterTile",
                    float3(float(x - 1) * kSampleWaterTileSize, 0.f, float(z - 1) * kSampleWaterTileSize),
                    float3(0.f, 90.f * float((x + 2 * z) % 4), 0.f), float3(1.f));
        // (The cube's pivot is on a corner: each pillar's footprint starts at its position.)
        const float3 pillars[] = { { -6.f, -1.f, -3.f }, { 2.5f, -1.f, -7.f }, { 5.f, -1.f, 4.f }, { -2.f, -1.f, 6.f } };
        for (const float3& at : pillars)
            place(pillar, "Prefabs/WaveTest/WavePillar.prefab", "WavePillar", at, float3(0.f), float3(0.7f, 3.5f, 0.7f));
        if (!AddSampleSettings(scene, "Prefabs/WaveTest", made, error))
            return false;
        if (!WriteMetaGuid(MetaPathFor(Absolute(scenePath)), Guid::Generate(), error) || !writeText(scenePath, FormatSceneFile(UniqueInstanceIds(scene))))
            return false;
        made.push_back(scenePath);
        messages.push_back("Made the wave test scene " + scenePath + " (" + std::to_string(kSide * kSide) + " water tiles, each its own copy)");
        m_assets.Refresh(made);
        return true;
    }

    bool ProjectContent::CreateFieldSample(std::string& scenePath, std::string& error)
    {
        scenePath = "Scenes/FieldTest.scene";
        const AssetRecord* cube = StockCubeMesh();
        if (!cube)
        {
            error = "it's built from the engine's cube (assets/meshes/Cube.fbx), which is missing";
            return false;
        }
        std::error_code ec;
        if (std::filesystem::exists(Absolute(scenePath), ec))
        {
            error = "Assets/" + scenePath + " already exists";
            return false;
        }
        for (const char* folder : { "Models", "Materials/FieldTest", "Prefabs/FieldTest", "Scenes" })
            std::filesystem::create_directories(Absolute(folder), ec);
        std::vector<std::string> made;
        Guid tile, pillar;
        if (!EnsureWaveAssets(made, tile, pillar, error))
            return false;
        auto ensure = [&](const std::string& path, const std::function<bool()>& write, Guid& guid) {
            if (ReadMetaGuid(MetaPathFor(Absolute(path)), guid, error) == MetaReadResult::Ok && std::filesystem::exists(Absolute(path), ec))
                return true;
            guid = Guid::Generate();
            made.push_back(path);
            return WriteMetaGuid(MetaPathFor(Absolute(path)), guid, error) && write();
        };
        auto writeText = [&](const std::string& path, const std::string& text) {
            if (WriteTextFile(Absolute(path), text))
                return true;
            error = "couldn't write Assets/" + path;
            return false;
        };
        auto material = [&](const std::string& path, const std::function<void(MaterialAsset&)>& set, Guid& guid) {
            return ensure(path, [&]() {
                MaterialAsset asset;
                set(asset);
                return WriteMaterialFile(Absolute(path), asset, error);
            }, guid);
        };
        // The grass is the library's Grass shader, as a project would use it: the project's M_Grass
        // (Deform D4) where it has one, else a material of the sample's own on the same shader.
        Guid grassMesh, foliage, ground;
        if (!ensure("Models/SM_Grass.fbx", [&]() { return writeText("Models/SM_Grass.fbx", SampleGrassFbx()); }, grassMesh))
            return false;
        if (const AssetRecord* own = m_assets.FindByPath("Materials/M_Grass.material"))
            foliage = own->guid;
        else if (!material("Materials/FieldTest/M_FieldGrass.material", [](MaterialAsset& m) { m.shader = kGrassShader; }, foliage))
            return false;
        if (!material("Materials/FieldTest/M_FieldFloor.material",
                [](MaterialAsset& m) { m.Set("BaseColor", MaterialValue::MakeColor(float3(0.3f, 0.25f, 0.18f))); }, ground))
            return false;
        auto meshPrefab = [&](const std::string& name, const Guid& mesh, const char* slot, const Guid& materialGuid, Guid& guid) {
            const std::string path = "Prefabs/FieldTest/" + name + ".prefab";
            return ensure(path, [&]() {
                PrefabFileData data;
                PrefabEntityData root;
                root.id = NewEntityId();
                root.name = name;
                ComponentData staticMesh{ "StaticMesh#" + NewEntityId().substr(0, 4) };
                staticMesh.fields["mesh"] = mesh.ToString();
                ComponentData slots{ "MaterialSlots#" + NewEntityId().substr(0, 4) };
                slots.fields[slot] = materialGuid.ToString();
                root.components = { staticMesh, slots };
                data.entities.push_back(root);
                return writeText(path, FormatPrefabFile(data));
            }, guid);
        };
        Guid clump, floor;
        if (!meshPrefab("FieldClump", grassMesh, kSampleGrassSlot, foliage, clump)
            || !meshPrefab("FieldFloor", cube->guid, kStarterCubeSlot, ground, floor))
            return false;

        // The scene: a 60 by 60 m field of 40,000 clumps (0.3 m apart, a little irregular, none
        // turned: they bend in the mesh's space), and beside it 4 by 4 water tiles (16: Deform D0's
        // budget for Per Instance), with the light and wind.
        SceneFileData scene;
        auto place = [&](const Guid& prefabGuid, const std::string& path, const std::string& name, float3 position, float3 scale) {
            InstanceData instance;
            instance.id = NewEntityId();
            instance.prefab = prefabGuid;
            instance.prefabPath = path;
            instance.name = name;
            instance.position = position;
            instance.scale = scale;
            scene.instances.push_back(instance);
        };
        place(floor, "Prefabs/FieldTest/FieldFloor.prefab", "FieldFloor", float3(-30.f, -0.1f, -30.f), float3(60.f, 0.1f, 60.f));
        uint32_t state = 12345u;
        auto random = [&]() {
            state = state * 1664525u + 1013904223u;
            return float(state >> 8) / float(1u << 24);
        };
        for (int z = 0; z < kFieldSide; ++z)
            for (int x = 0; x < kFieldSide; ++x)
            {
                const float px = -30.f + 0.3f * (float(x) + 0.5f) + 0.12f * (random() - 0.5f);
                const float pz = -30.f + 0.3f * (float(z) + 0.5f) + 0.12f * (random() - 0.5f);
                place(clump, "Prefabs/FieldTest/FieldClump.prefab", "FieldClump", float3(px, 0.f, pz), float3(0.7f + 0.5f * random()));
            }
        for (int z = 0; z < 4; ++z)
            for (int x = 0; x < 4; ++x)
                place(tile, "Prefabs/WaveTest/WaterTile.prefab", "WaterTile",
                    float3(30.f + kSampleWaterTileSize * (float(x) + 0.5f), -0.3f, kSampleWaterTileSize * (float(z) - 1.5f)), float3(1.f));
        if (!AddSampleSettings(scene, "Prefabs/FieldTest", made, error))
            return false;
        if (!WriteMetaGuid(MetaPathFor(Absolute(scenePath)), Guid::Generate(), error) || !writeText(scenePath, FormatSceneFile(UniqueInstanceIds(scene))))
            return false;
        made.push_back(scenePath);
        messages.push_back("Made the field test scene " + scenePath + " (" + std::to_string(kFieldSide * kFieldSide)
            + " grass clumps and 16 water tiles)");
        m_assets.Refresh(made);
        return true;
    }

    bool ProjectContent::CreateWaterSample(std::string& scenePath, std::string& error)
    {
        scenePath = "Scenes/WaterTest.scene";
        const AssetRecord* cube = StockCubeMesh();
        if (!cube)
        {
            error = "it's built from the engine's cube (assets/meshes/Cube.fbx), which is missing";
            return false;
        }
        std::error_code ec;
        if (std::filesystem::exists(Absolute(scenePath), ec))
        {
            error = "Assets/" + scenePath + " already exists";
            return false;
        }
        for (const char* folder : { "Models", "Materials/WaterTest", "Prefabs/WaterTest", "Scenes" })
            std::filesystem::create_directories(Absolute(folder), ec);
        std::vector<std::string> made;
        auto ensure = [&](const std::string& path, const std::function<bool()>& write, Guid& guid) {
            if (ReadMetaGuid(MetaPathFor(Absolute(path)), guid, error) == MetaReadResult::Ok && std::filesystem::exists(Absolute(path), ec))
                return true;
            guid = Guid::Generate();
            made.push_back(path);
            return WriteMetaGuid(MetaPathFor(Absolute(path)), guid, error) && write();
        };
        auto writeText = [&](const std::string& path, const std::string& text) {
            if (WriteTextFile(Absolute(path), text))
                return true;
            error = "couldn't write Assets/" + path;
            return false;
        };
        auto material = [&](const std::string& path, const std::function<void(MaterialAsset&)>& set, Guid& guid) {
            return ensure(path, [&]() {
                MaterialAsset asset;
                set(asset);
                return WriteMaterialFile(Absolute(path), asset, error);
            }, guid);
        };
        // The water is the library's Water as a project has it: its M_Water (water W1) where it has
        // one, else a material of the sample's own on the same shader.
        Guid tileMesh, water, sand, rock;
        if (!ensure("Models/SM_WaterTile.fbx", [&]() { return writeText("Models/SM_WaterTile.fbx", SampleWaterTileFbx()); }, tileMesh))
            return false;
        if (const AssetRecord* own = m_assets.FindByPath("Materials/M_Water.material"))
            water = own->guid;
        else if (!material("Materials/WaterTest/M_TestWater.material", [](MaterialAsset& m) { m.shader = kWaterSimpleShader; m.perInstance = true; }, water))
            return false;
        if (!material("Materials/WaterTest/M_Sand.material",
                [](MaterialAsset& m) {
                    m.Set("BaseColor", MaterialValue::MakeColor(float3(0.76f, 0.66f, 0.47f)));
                    m.Set("Roughness", MaterialValue::MakeFloat(0.9f));
                }, sand)
            || !material("Materials/WaterTest/M_Rock.material",
                [](MaterialAsset& m) {
                    m.Set("BaseColor", MaterialValue::MakeColor(float3(0.32f, 0.3f, 0.28f)));
                    m.Set("Roughness", MaterialValue::MakeFloat(0.8f));
                }, rock))
            return false;
        auto meshPrefab = [&](const std::string& name, const Guid& mesh, const char* slot, const Guid& materialGuid, Guid& guid) {
            const std::string path = "Prefabs/WaterTest/" + name + ".prefab";
            return ensure(path, [&]() {
                PrefabFileData data;
                PrefabEntityData root;
                root.id = NewEntityId();
                root.name = name;
                ComponentData staticMesh{ "StaticMesh#" + NewEntityId().substr(0, 4) };
                staticMesh.fields["mesh"] = mesh.ToString();
                ComponentData slots{ "MaterialSlots#" + NewEntityId().substr(0, 4) };
                slots.fields[slot] = materialGuid.ToString();
                root.components = { staticMesh, slots };
                data.entities.push_back(root);
                return writeText(path, FormatPrefabFile(data));
            }, guid);
        };
        Guid tile, seabed, boulder;
        if (!meshPrefab("Water", tileMesh, kSampleWaterTileSlot, water, tile)
            || !meshPrefab("Seabed", cube->guid, kStarterCubeSlot, sand, seabed)
            || !meshPrefab("Rock", cube->guid, kStarterCubeSlot, rock, boulder))
            return false;

        // The scene: 3 by 3 water tiles (24 m) at height 0 over a sand floor that slopes from a beach
        // (30 cm above the water at the near edge) down to about 3 m deep at the far one, so the
        // water's colour goes from clear to deep; rocks along the slope, some breaking the surface.
        SceneFileData scene;
        auto place = [&](const Guid& prefabGuid, const std::string& path, const std::string& name, float3 position, float3 rotation, float3 scale) {
            InstanceData instance;
            instance.id = NewEntityId();
            instance.prefab = prefabGuid;
            instance.prefabPath = path;
            instance.name = name;
            instance.position = position;
            instance.rotation = rotation;
            instance.scale = scale;
            scene.instances.push_back(instance);
        };
        for (int z = 0; z < 3; ++z)
            for (int x = 0; x < 3; ++x)
                place(tile, "Prefabs/WaterTest/Water.prefab", "Water",
                    float3(float(x - 1) * kSampleWaterTileSize, 0.f, float(z - 1) * kSampleWaterTileSize), float3(0.f), float3(1.f));
        // The cube's pivot is on its corner, and it turns about it: tilted 8 degrees about X, its top
        // falls about 0.14 m per metre going +Z. Its top's near edge is put 0.3 m above the water.
        const float tilt = 8.f;
        const float thickness = 0.5f;
        const float tiltRadians = tilt * 3.14159265f / 180.f;
        place(seabed, "Prefabs/WaterTest/Seabed.prefab", "Seabed",
            float3(-14.f, 0.3f - thickness * std::cos(tiltRadians), -14.f), float3(tilt, 0.f, 0.f), float3(28.f, thickness, 30.f));
        const struct { float3 at; float3 turn; float3 size; } rocks[] = {
            { { -5.f, -0.6f, -6.f }, { 10.f, 30.f, 5.f }, { 1.2f, 1.f, 0.9f } },
            { { 3.f, -1.2f, -1.f }, { -8.f, 70.f, 12.f }, { 1.6f, 1.6f, 1.3f } },
            { { -2.f, -2.f, 4.f }, { 5.f, 15.f, -10.f }, { 2.f, 2.4f, 1.8f } },
            { { 6.f, -2.6f, 7.f }, { 0.f, 45.f, 8.f }, { 1.4f, 1.2f, 1.4f } },
        };
        for (const auto& r : rocks)
            place(boulder, "Prefabs/WaterTest/Rock.prefab", "Rock", r.at, r.turn, r.size);
        if (!AddSampleSettings(scene, "Prefabs/WaterTest", made, error))
            return false;
        if (!WriteMetaGuid(MetaPathFor(Absolute(scenePath)), Guid::Generate(), error) || !writeText(scenePath, FormatSceneFile(UniqueInstanceIds(scene))))
            return false;
        made.push_back(scenePath);
        messages.push_back("Made the water test scene " + scenePath + " (9 water tiles over a sloping sea floor)");
        m_assets.Refresh(made);
        return true;
    }

    bool ProjectContent::CreateOceanSample(std::string& scenePath, std::string& error)
    {
        scenePath = "Scenes/OceanTest.scene";
        const AssetRecord* cube = StockCubeMesh();
        if (!cube)
        {
            error = "it's built from the engine's cube (assets/meshes/Cube.fbx), which is missing";
            return false;
        }
        std::error_code ec;
        if (std::filesystem::exists(Absolute(scenePath), ec))
        {
            error = "Assets/" + scenePath + " already exists";
            return false;
        }
        for (const char* folder : { "Materials/OceanTest", "Prefabs/OceanTest", "Scenes" })
            std::filesystem::create_directories(Absolute(folder), ec);
        std::vector<std::string> made;
        auto ensure = [&](const std::string& path, const std::function<bool()>& write, Guid& guid) {
            if (ReadMetaGuid(MetaPathFor(Absolute(path)), guid, error) == MetaReadResult::Ok && std::filesystem::exists(Absolute(path), ec))
                return true;
            guid = Guid::Generate();
            made.push_back(path);
            return WriteMetaGuid(MetaPathFor(Absolute(path)), guid, error) && write();
        };
        auto writeText = [&](const std::string& path, const std::string& text) {
            if (WriteTextFile(Absolute(path), text))
                return true;
            error = "couldn't write Assets/" + path;
            return false;
        };
        auto material = [&](const std::string& path, const std::function<void(MaterialAsset&)>& set, Guid& guid) {
            return ensure(path, [&]() {
                MaterialAsset asset;
                set(asset);
                return WriteMaterialFile(Absolute(path), asset, error);
            }, guid);
        };
        Guid rock, grass;
        if (!material("Materials/OceanTest/M_SeaRock.material",
                [](MaterialAsset& m) {
                    m.Set("BaseColor", MaterialValue::MakeColor(float3(0.3f, 0.29f, 0.27f)));
                    m.Set("Roughness", MaterialValue::MakeFloat(0.85f));
                }, rock)
            || !material("Materials/OceanTest/M_IslandGrass.material",
                [](MaterialAsset& m) {
                    m.Set("BaseColor", MaterialValue::MakeColor(float3(0.25f, 0.36f, 0.14f)));
                    m.Set("Roughness", MaterialValue::MakeFloat(0.9f));
                }, grass))
            return false;
        // Prefabs: the Ocean and the pond (a Water each, made like a new project's Water.prefab), and
        // the cube as rock and grassy ground.
        auto waterPrefab = [&](const std::string& name, const char* mode, float size, Guid& guid) {
            const std::string path = "Prefabs/OceanTest/" + name + ".prefab";
            return ensure(path, [&]() {
                PrefabFileData data;
                PrefabEntityData root;
                root.id = NewEntityId();
                root.name = name;
                ComponentData component{ "Water#" + NewEntityId().substr(0, 4) };
                component.fields = WithDefaults(*FindValueType("Water"), Json::Value(Json::objectValue));
                component.fields["mode"] = mode;
                component.fields["shader"] = kWaterSimpleShader.ToString();   // (the Water's own look: decision 0006)
                component.fields["width"] = size;
                component.fields["length"] = size;
                root.components = { component };
                data.entities.push_back(root);
                return writeText(path, FormatPrefabFile(data));
            }, guid);
        };
        auto meshPrefab = [&](const std::string& name, const Guid& materialGuid, Guid& guid) {
            const std::string path = "Prefabs/OceanTest/" + name + ".prefab";
            return ensure(path, [&]() {
                PrefabFileData data;
                PrefabEntityData root;
                root.id = NewEntityId();
                root.name = name;
                ComponentData staticMesh{ "StaticMesh#" + NewEntityId().substr(0, 4) };
                staticMesh.fields["mesh"] = cube->guid.ToString();
                ComponentData slots{ "MaterialSlots#" + NewEntityId().substr(0, 4) };
                slots.fields[kStarterCubeSlot] = materialGuid.ToString();
                root.components = { staticMesh, slots };
                data.entities.push_back(root);
                return writeText(path, FormatPrefabFile(data));
            }, guid);
        };
        Guid ocean, pond, sea, ground;
        if (!waterPrefab("Ocean", "Ocean", 20.f, ocean) || !waterPrefab("Pond", "Plane", 5.f, pond)
            || !meshPrefab("SeaRock", rock, sea) || !meshPrefab("IslandGround", grass, ground))
            return false;

        // The scene: the Ocean at height 0, rocks standing in it near the camera, and an island
        // 20 m out with a walled pond on top (a Plane, 5 m), so both modes show; the light.
        SceneFileData scene;
        auto place = [&](const Guid& prefabGuid, const std::string& path, const std::string& name, float3 position, float3 rotation, float3 scale) {
            InstanceData instance;
            instance.id = NewEntityId();
            instance.prefab = prefabGuid;
            instance.prefabPath = path;
            instance.name = name;
            instance.position = position;
            instance.rotation = rotation;
            instance.scale = scale;
            scene.instances.push_back(instance);
        };
        place(ocean, "Prefabs/OceanTest/Ocean.prefab", "Ocean", float3(0.f), float3(0.f), float3(1.f));
        const struct { float3 at; float3 turn; float3 size; } rocks[] = {
            { { -6.f, -3.f, -4.f }, { 0.f, 20.f, 4.f }, { 1.5f, 4.f, 1.2f } },
            { { 5.f, -3.f, -8.f }, { 6.f, 65.f, 0.f }, { 2.2f, 3.4f, 1.8f } },
            { { -12.f, -3.f, -18.f }, { -5.f, 10.f, 8.f }, { 3.f, 5.f, 2.5f } },
            { { 9.f, -3.f, -24.f }, { 0.f, 40.f, -6.f }, { 1.2f, 3.6f, 1.2f } },
        };
        for (const auto& r : rocks)
            place(sea, "Prefabs/OceanTest/SeaRock.prefab", "SeaRock", r.at, r.turn, r.size);
        // The island: grassy ground 12 m square, 0.8 m above the sea; the pond's walls on it, 0.6 m
        // high round a 5 m basin; the pond's water 0.4 m above the ground (the cube's pivot is on a
        // corner, so each piece's position is its lowest corner).
        const float3 island(14.f, -3.f, -46.f);
        place(ground, "Prefabs/OceanTest/IslandGround.prefab", "Island", island, float3(0.f), float3(12.f, 3.8f, 12.f));
        const float top = island.y + 3.8f;
        const float3 basin(island.x + 3.5f, top, island.z + 3.5f);   // (the basin's corner: 5 by 5 inside)
        place(sea, "Prefabs/OceanTest/SeaRock.prefab", "PondWall", basin + float3(-0.4f, 0.f, -0.4f), float3(0.f), float3(5.8f, 0.6f, 0.4f));
        place(sea, "Prefabs/OceanTest/SeaRock.prefab", "PondWall", basin + float3(-0.4f, 0.f, 5.f), float3(0.f), float3(5.8f, 0.6f, 0.4f));
        place(sea, "Prefabs/OceanTest/SeaRock.prefab", "PondWall", basin + float3(-0.4f, 0.f, 0.f), float3(0.f), float3(0.4f, 0.6f, 5.f));
        place(sea, "Prefabs/OceanTest/SeaRock.prefab", "PondWall", basin + float3(5.f, 0.f, 0.f), float3(0.f), float3(0.4f, 0.6f, 5.f));
        place(pond, "Prefabs/OceanTest/Pond.prefab", "Pond", basin + float3(2.5f, 0.4f, 2.5f), float3(0.f), float3(1.f));
        if (!AddSampleSettings(scene, "Prefabs/OceanTest", made, error))
            return false;
        if (!WriteMetaGuid(MetaPathFor(Absolute(scenePath)), Guid::Generate(), error) || !writeText(scenePath, FormatSceneFile(UniqueInstanceIds(scene))))
            return false;
        made.push_back(scenePath);
        messages.push_back("Made the ocean test scene " + scenePath + " (an Ocean to the horizon, and a pond on an island)");
        m_assets.Refresh(made);
        return true;
    }

    bool ProjectContent::CreateBeachSample(std::string& scenePath, std::string& error)
    {
        scenePath = "Scenes/BeachTest.scene";
        const AssetRecord* cube = StockCubeMesh();
        if (!cube)
        {
            error = "it's built from the engine's cube (assets/meshes/Cube.fbx), which is missing";
            return false;
        }
        std::error_code ec;
        if (std::filesystem::exists(Absolute(scenePath), ec))
        {
            error = "Assets/" + scenePath + " already exists";
            return false;
        }
        for (const char* folder : { "Materials/BeachTest", "Prefabs/BeachTest", "Scenes" })
            std::filesystem::create_directories(Absolute(folder), ec);
        std::vector<std::string> made;
        auto ensure = [&](const std::string& path, const std::function<bool()>& write, Guid& guid) {
            if (ReadMetaGuid(MetaPathFor(Absolute(path)), guid, error) == MetaReadResult::Ok && std::filesystem::exists(Absolute(path), ec))
                return true;
            guid = Guid::Generate();
            made.push_back(path);
            return WriteMetaGuid(MetaPathFor(Absolute(path)), guid, error) && write();
        };
        auto writeText = [&](const std::string& path, const std::string& text) {
            if (WriteTextFile(Absolute(path), text))
                return true;
            error = "couldn't write Assets/" + path;
            return false;
        };
        auto material = [&](const std::string& path, const std::function<void(MaterialAsset&)>& set, Guid& guid) {
            return ensure(path, [&]() {
                MaterialAsset asset;
                set(asset);
                return WriteMaterialFile(Absolute(path), asset, error);
            }, guid);
        };
        Guid sand, rock;
        if (!material("Materials/BeachTest/M_Sand.material",
                [](MaterialAsset& m) {
                    m.Set("BaseColor", MaterialValue::MakeColor(float3(0.55f, 0.45f, 0.32f)));
                    m.Set("Roughness", MaterialValue::MakeFloat(0.95f));
                }, sand)
            || !material("Materials/BeachTest/M_BeachRock.material",
                [](MaterialAsset& m) {
                    m.Set("BaseColor", MaterialValue::MakeColor(float3(0.22f, 0.21f, 0.2f)));
                    m.Set("Roughness", MaterialValue::MakeFloat(0.8f));
                }, rock))
            return false;
        auto meshPrefab = [&](const std::string& name, const Guid& materialGuid, Guid& guid) {
            const std::string path = "Prefabs/BeachTest/" + name + ".prefab";
            return ensure(path, [&]() {
                PrefabFileData data;
                PrefabEntityData root;
                root.id = NewEntityId();
                root.name = name;
                ComponentData staticMesh{ "StaticMesh#" + NewEntityId().substr(0, 4) };
                staticMesh.fields["mesh"] = cube->guid.ToString();
                ComponentData slots{ "MaterialSlots#" + NewEntityId().substr(0, 4) };
                slots.fields[kStarterCubeSlot] = materialGuid.ToString();
                root.components = { staticMesh, slots };
                data.entities.push_back(root);
                return writeText(path, FormatPrefabFile(data));
            }, guid);
        };
        Guid sea, beach, stone;
        if (!ensure("Prefabs/BeachTest/Sea.prefab", [&]() {
                PrefabFileData data;
                PrefabEntityData root;
                root.id = NewEntityId();
                root.name = "Sea";
                ComponentData component{ "Water#" + NewEntityId().substr(0, 4) };
                component.fields = WithDefaults(*FindValueType("Water"), Json::Value(Json::objectValue));
                component.fields["mode"] = "Ocean";
                component.fields["shader"] = kWaterRealisticShader.ToString();
                component.fields["shader.SwellDirection"] = 180.0;   // (the swell rolls in to the beach, towards -Z; the rest its defaults)
                component.fields["shader.SwellHeight"] = 1.0;        // (a swell big enough to break on the beach: R4a)
                root.components = { component };
                data.entities.push_back(root);
                return writeText("Prefabs/BeachTest/Sea.prefab", FormatPrefabFile(data));
            }, sea)
            || !meshPrefab("Beach", sand, beach) || !meshPrefab("BeachRock", rock, stone))
            return false;

        SceneFileData scene;
        auto place = [&](const Guid& prefabGuid, const std::string& path, const std::string& name, float3 position, float3 rotation, float3 scale) {
            InstanceData instance;
            instance.id = NewEntityId();
            instance.prefab = prefabGuid;
            instance.prefabPath = path;
            instance.name = name;
            instance.position = position;
            instance.rotation = rotation;
            instance.scale = scale;
            scene.instances.push_back(instance);
        };
        place(sea, "Prefabs/BeachTest/Sea.prefab", "Sea", float3(0.f), float3(0.f), float3(1.f));
        // The beach: the cube (its pivot on a corner) as a slab 400 m wide, 160 m long and 1 m thick,
        // tilted 3 degrees about X so its top falls towards +Z: 1.5 m above the water at z = -30, the
        // waterline near z = -1, about 7 m deep at its far end.
        place(beach, "Prefabs/BeachTest/Beach.prefab", "Beach", float3(-200.f, 0.5f, -30.f), float3(3.f, 0.f, 0.f), float3(400.f, 1.f, 160.f));
        const struct { float3 at; float3 turn; float3 size; } rocks[] = {
            { { -8.f, -1.5f, 6.f }, { 4.f, 25.f, -6.f }, { 2.5f, 2.2f, 1.8f } },
            { { -5.f, -1.8f, 9.f }, { -8.f, 70.f, 5.f }, { 1.4f, 1.6f, 1.2f } },
            { { 10.f, -2.5f, 18.f }, { 10.f, 5.f, 3.f }, { 3.5f, 3.f, 2.6f } },
            { { 14.f, -1.f, 2.f }, { 0.f, 45.f, 0.f }, { 1.2f, 1.4f, 1.1f } },
        };
        for (const auto& r : rocks)
            place(stone, "Prefabs/BeachTest/BeachRock.prefab", "BeachRock", r.at, r.turn, r.size);
        if (!AddSampleSettings(scene, "Prefabs/BeachTest", made, error))
            return false;
        // An afternoon sun (35 degrees up) rather than the default sunset: the water's colour reads best.
        for (InstanceData& instance : scene.instances)
            if (instance.name == "Sun")
                instance.rotation = float3(-35.f, -20.f, 0.f);
        if (!WriteMetaGuid(MetaPathFor(Absolute(scenePath)), Guid::Generate(), error) || !writeText(scenePath, FormatSceneFile(UniqueInstanceIds(scene))))
            return false;
        made.push_back(scenePath);
        messages.push_back("Made the beach test scene " + scenePath + " (the Water shader's sea off a sand beach, rocks in the surf)");
        m_assets.Refresh(made);
        return true;
    }

    bool ProjectContent::CreateBounceSample(std::string& scenePath, std::string& error)
    {
        // Bounce light's test scene (made for performance P6, 2026-10-19; kept for any change to
        // bounce light): a closed room lit only by the sun through one window, so nearly everything
        // seen is bounce light. Red and green walls (colour bleeding), a glossy floor (bounce light
        // in reflections), thin posts and a grass patch (fine detail, where blur shows first), a
        // back corner the sun never reaches (noise).
        scenePath = "Scenes/BounceTest.scene";
        const AssetRecord* cube = StockCubeMesh();
        if (!cube)
        {
            error = "it's built from the engine's cube (assets/meshes/Cube.fbx), which is missing";
            return false;
        }
        std::error_code ec;
        if (std::filesystem::exists(Absolute(scenePath), ec))
        {
            error = "Assets/" + scenePath + " already exists";
            return false;
        }
        for (const char* folder : { "Models", "Materials/BounceTest", "Prefabs/BounceTest", "Scenes" })
            std::filesystem::create_directories(Absolute(folder), ec);
        std::vector<std::string> made;
        auto ensure = [&](const std::string& path, const std::function<bool()>& write, Guid& guid) {
            if (ReadMetaGuid(MetaPathFor(Absolute(path)), guid, error) == MetaReadResult::Ok && std::filesystem::exists(Absolute(path), ec))
                return true;
            guid = Guid::Generate();
            made.push_back(path);
            return WriteMetaGuid(MetaPathFor(Absolute(path)), guid, error) && write();
        };
        auto writeText = [&](const std::string& path, const std::string& text) {
            if (WriteTextFile(Absolute(path), text))
                return true;
            error = "couldn't write Assets/" + path;
            return false;
        };
        auto standard = [&](const std::string& name, float3 color, float roughness, Guid& guid) {
            const std::string path = "Materials/BounceTest/" + name + ".material";
            return ensure(path, [&]() {
                MaterialAsset asset;
                asset.Set("BaseColor", MaterialValue::MakeColor(color));
                asset.Set("Roughness", MaterialValue::MakeFloat(roughness));
                return WriteMaterialFile(Absolute(path), asset, error);
            }, guid);
        };
        Guid sphereMesh, grassMesh, grass;
        if (!ensure("Models/SM_Sphere.fbx", [&]() { return writeText("Models/SM_Sphere.fbx", SampleSphereFbx()); }, sphereMesh)
            || !ensure("Models/SM_Grass.fbx", [&]() { return writeText("Models/SM_Grass.fbx", SampleGrassFbx()); }, grassMesh))
            return false;
        if (const AssetRecord* own = m_assets.FindByPath("Materials/M_Grass.material"))
            grass = own->guid;
        else
        {
            const std::string path = "Materials/BounceTest/M_BounceGrass.material";
            if (!ensure(path, [&]() {
                    MaterialAsset asset;
                    asset.shader = kGrassShader;
                    return WriteMaterialFile(Absolute(path), asset, error);
                }, grass))
                return false;
        }
        Guid white, red, green, floor, sphereWhite, post;
        if (!standard("M_BounceWhite", float3(0.75f), 0.8f, white)
            || !standard("M_BounceRed", float3(0.7f, 0.06f, 0.05f), 0.8f, red)
            || !standard("M_BounceGreen", float3(0.08f, 0.6f, 0.1f), 0.8f, green)
            || !standard("M_BounceFloor", float3(0.55f, 0.5f, 0.45f), 0.25f, floor)
            || !standard("M_BounceSphere", float3(0.8f), 0.5f, sphereWhite)
            || !standard("M_BouncePost", float3(0.6f, 0.45f, 0.3f), 0.6f, post))
            return false;
        auto meshPrefab = [&](const std::string& name, const Guid& mesh, const char* slot, const Guid& materialGuid, Guid& guid) {
            const std::string path = "Prefabs/BounceTest/" + name + ".prefab";
            return ensure(path, [&]() {
                PrefabFileData data;
                PrefabEntityData root;
                root.id = NewEntityId();
                root.name = name;
                ComponentData staticMesh{ "StaticMesh#" + NewEntityId().substr(0, 4) };
                staticMesh.fields["mesh"] = mesh.ToString();
                ComponentData slots{ "MaterialSlots#" + NewEntityId().substr(0, 4) };
                slots.fields[slot] = materialGuid.ToString();
                root.components = { staticMesh, slots };
                data.entities.push_back(root);
                return writeText(path, FormatPrefabFile(data));
            }, guid);
        };
        Guid pWhite, pRed, pGreen, pFloor, pSphere, pPost, pGrass;
        if (!meshPrefab("BounceWallWhite", cube->guid, kStarterCubeSlot, white, pWhite)
            || !meshPrefab("BounceWallRed", cube->guid, kStarterCubeSlot, red, pRed)
            || !meshPrefab("BounceWallGreen", cube->guid, kStarterCubeSlot, green, pGreen)
            || !meshPrefab("BounceFloor", cube->guid, kStarterCubeSlot, floor, pFloor)
            || !meshPrefab("BounceSphere", sphereMesh, kSampleSphereSlot, sphereWhite, pSphere)
            || !meshPrefab("BouncePost", cube->guid, kStarterCubeSlot, post, pPost)
            || !meshPrefab("BounceGrass", grassMesh, kSampleGrassSlot, grass, pGrass))
            return false;

        SceneFileData scene;
        auto place = [&](const Guid& prefabGuid, const std::string& name, float3 position, float3 scale) {
            InstanceData instance;
            instance.id = NewEntityId();
            instance.prefab = prefabGuid;
            instance.prefabPath = "Prefabs/BounceTest/" + name + ".prefab";
            instance.name = name;
            instance.position = position;
            instance.scale = scale;
            scene.instances.push_back(instance);
        };
        // A box from its lowest corner (the starter cube's pivot is on a corner: it spans 0 to 1).
        auto box = [&](const Guid& prefabGuid, const std::string& name, float3 lowest, float3 size) {
            place(prefabGuid, name, lowest, size);
        };
        // The room: inside from -3 to 3 m across (x) and deep (z), 3 m high, walls 0.2 m thick.
        const float t = 0.2f;
        box(pFloor, "BounceFloor", float3(-3.f - t, -t, -3.f - t), float3(6.f + 2.f * t, t, 6.f + 2.f * t));
        box(pWhite, "BounceWallWhite", float3(-3.f - t, 3.f, -3.f - t), float3(6.f + 2.f * t, t, 6.f + 2.f * t));   // the ceiling
        box(pRed, "BounceWallRed", float3(-3.f - t, 0.f, -3.f), float3(t, 3.f, 6.f));      // left
        box(pGreen, "BounceWallGreen", float3(3.f, 0.f, -3.f), float3(t, 3.f, 6.f));       // right
        box(pWhite, "BounceWallWhite", float3(-3.f - t, 0.f, -3.f - t), float3(6.f + 2.f * t, 3.f, t));   // back
        // The front wall (towards the sun) with a window 2 m wide, from 1 to 2.4 m up.
        box(pWhite, "BounceWallWhite", float3(-3.f - t, 0.f, 3.f), float3(2.f + t, 3.f, t));
        box(pWhite, "BounceWallWhite", float3(1.f, 0.f, 3.f), float3(2.f + t, 3.f, t));
        box(pWhite, "BounceWallWhite", float3(-1.f, 0.f, 3.f), float3(2.f, 1.f, t));
        box(pWhite, "BounceWallWhite", float3(-1.f, 2.4f, 3.f), float3(2.f, 0.6f, t));
        // Thin posts in a row, half in the patch of sun and half out of it; a sphere; grass in the left back.
        for (int i = 0; i < 8; ++i)
            box(pPost, "BouncePost", float3(0.6f + 0.25f * float(i), 0.f, 0.4f - 0.3f * float(i)), float3(0.04f, 1.6f, 0.04f));
        place(pSphere, "BounceSphere", float3(-1.2f, 0.f, 0.6f), float3(0.9f));
        uint32_t state = 777u;
        auto random = [&]() {
            state = state * 1664525u + 1013904223u;
            return float(state >> 8) / float(1u << 24);
        };
        for (int z = 0; z < 10; ++z)
            for (int x = 0; x < 10; ++x)
                place(pGrass, "BounceGrass", float3(-2.7f + 0.15f * float(x) + 0.05f * random(), 0.f, -2.7f + 0.15f * float(z) + 0.05f * random()),
                    float3(0.5f + 0.3f * random()));
        if (!AddSampleSettings(scene, "Prefabs/BounceTest", made, error))
            return false;
        // The sun high enough to come through the window and land on the floor (40 degrees up, in
        // front of the room: towards +z), not the samples' sunset.
        for (InstanceData& instance : scene.instances)
            if (instance.name == "Sun")
                instance.rotation = float3(40.f, 180.f, 0.f);
        if (!WriteMetaGuid(MetaPathFor(Absolute(scenePath)), Guid::Generate(), error) || !writeText(scenePath, FormatSceneFile(UniqueInstanceIds(scene))))
            return false;
        made.push_back(scenePath);
        messages.push_back("Made the bounce light test scene " + scenePath + " (a room lit through one window; start inside it with "
            "--camera 2.4,1.6,2.6,-1.5,0.8,-2)");
        m_assets.Refresh(made);
        return true;
    }

    bool ProjectContent::CreatePhysicsSample(std::string& scenePath, std::string& error)
    {
        scenePath = "Scenes/PhysicsTest.scene";
        const AssetRecord* cube = StockCubeMesh();
        if (!cube)
        {
            error = "it's built from the engine's cube (assets/meshes/Cube.fbx), which is missing";
            return false;
        }
        std::error_code ec;
        if (std::filesystem::exists(Absolute(scenePath), ec))
        {
            error = "Assets/" + scenePath + " already exists";
            return false;
        }
        for (const char* folder : { "Models", "Materials/PhysicsTest", "Prefabs/PhysicsTest", "Scenes" })
            std::filesystem::create_directories(Absolute(folder), ec);
        std::vector<std::string> made;
        auto ensure = [&](const std::string& path, const std::function<bool()>& write, Guid& guid) {
            if (ReadMetaGuid(MetaPathFor(Absolute(path)), guid, error) == MetaReadResult::Ok && std::filesystem::exists(Absolute(path), ec))
                return true;
            guid = Guid::Generate();
            made.push_back(path);
            return WriteMetaGuid(MetaPathFor(Absolute(path)), guid, error) && write();
        };
        auto writeText = [&](const std::string& path, const std::string& text) {
            if (WriteTextFile(Absolute(path), text))
                return true;
            error = "couldn't write Assets/" + path;
            return false;
        };
        auto standard = [&](const std::string& name, float3 color, float roughness, Guid& guid) {
            const std::string path = "Materials/PhysicsTest/" + name + ".material";
            return ensure(path, [&]() {
                MaterialAsset asset;
                asset.Set("BaseColor", MaterialValue::MakeColor(color));
                asset.Set("Roughness", MaterialValue::MakeFloat(roughness));
                return WriteMaterialFile(Absolute(path), asset, error);
            }, guid);
        };
        Guid sphereMesh;
        if (!ensure("Models/SM_Sphere.fbx", [&]() { return writeText("Models/SM_Sphere.fbx", SampleSphereFbx()); }, sphereMesh))
            return false;
        Guid floorMaterial, crateMaterial, ballMaterial, heavyMaterial;
        if (!standard("M_PhysicsFloor", float3(0.5f, 0.5f, 0.48f), 0.7f, floorMaterial)
            || !standard("M_PhysicsCrate", float3(0.62f, 0.42f, 0.22f), 0.6f, crateMaterial)
            || !standard("M_PhysicsBall", float3(0.75f, 0.12f, 0.08f), 0.3f, ballMaterial)
            || !standard("M_PhysicsHeavy", float3(0.15f, 0.15f, 0.17f), 0.25f, heavyMaterial))
            return false;
        auto vec = [](float x, float y, float z) {
            Json::Value v(Json::arrayValue);
            v.append(x);
            v.append(y);
            v.append(z);
            return v;
        };
        // A prefab: a mesh with its material, a Collider, and (moving ones) a Rigidbody.
        auto prefab = [&](const std::string& name, const Guid& mesh, const char* slot, const Guid& material, const Json::Value& collider,
                          const Json::Value* rigidbody, Guid& guid) {
            const std::string path = "Prefabs/PhysicsTest/" + name + ".prefab";
            return ensure(path, [&]() {
                PrefabFileData data;
                PrefabEntityData root;
                root.id = NewEntityId();
                root.name = name;
                ComponentData staticMesh{ "StaticMesh#" + NewEntityId().substr(0, 4) };
                staticMesh.fields["mesh"] = mesh.ToString();
                ComponentData slots{ "MaterialSlots#" + NewEntityId().substr(0, 4) };
                slots.fields[slot] = material.ToString();
                ComponentData shape{ "Collider#" + NewEntityId().substr(0, 4) };
                shape.fields = collider;
                root.components = { staticMesh, slots, shape };
                if (rigidbody)
                {
                    ComponentData body{ "Rigidbody#" + NewEntityId().substr(0, 4) };
                    body.fields = *rigidbody;
                    root.components.push_back(body);
                }
                data.entities.push_back(root);
                return writeText(path, FormatPrefabFile(data));
            }, guid);
        };
        // The cube's pivot is on a corner (it spans 0 to 1), the sphere's at its bottom: the shapes
        // are moved to their middles (scaled with each instance).
        Json::Value box(Json::objectValue);
        box["offset"] = vec(0.5f, 0.5f, 0.5f);
        Json::Value ball(Json::objectValue);
        ball["shape"] = "Sphere";
        ball["radius"] = 0.5;
        ball["offset"] = vec(0.f, 0.5f, 0.f);
        Json::Value crateBody(Json::objectValue);
        crateBody["mass"] = 10.0;
        crateBody["friction"] = 0.6;
        Json::Value bouncyBody(Json::objectValue);
        bouncyBody["mass"] = 2.0;
        bouncyBody["bounciness"] = 0.7;
        bouncyBody["damping"] = 0.6;   // (a ball otherwise rolls on for ever: nothing else slows its roll yet)
        Json::Value heavyBody(Json::objectValue);
        heavyBody["mass"] = 400.0;
        heavyBody["friction"] = 0.8;
        heavyBody["damping"] = 0.0;
        Guid pFloor, pCrate, pBall, pHeavy;
        if (!prefab("PhysicsFloor", cube->guid, kStarterCubeSlot, floorMaterial, box, nullptr, pFloor)
            || !prefab("PhysicsCrate", cube->guid, kStarterCubeSlot, crateMaterial, box, &crateBody, pCrate)
            || !prefab("PhysicsBall", sphereMesh, kSampleSphereSlot, ballMaterial, ball, &bouncyBody, pBall)
            || !prefab("PhysicsHeavyBall", sphereMesh, kSampleSphereSlot, heavyMaterial, ball, &heavyBody, pHeavy))
            return false;

        SceneFileData scene;
        auto place = [&](const Guid& prefabGuid, const std::string& name, float3 position, float3 rotation, float3 scale) {
            InstanceData instance;
            instance.id = NewEntityId();
            instance.prefab = prefabGuid;
            instance.prefabPath = "Prefabs/PhysicsTest/" + name + ".prefab";
            instance.name = name;
            instance.position = position;
            instance.rotation = rotation;
            instance.scale = scale;
            scene.instances.push_back(instance);
        };
        // A 40 by 40 m floor with its top at 0; a ramp at the back: a fixed slab 10 m long tilted 20
        // degrees, its high end 3.4 m up at the back, its low end meeting the floor 4.6 m behind the wall.
        place(pFloor, "PhysicsFloor", float3(-20.f, -0.5f, -20.f), float3(0.f), float3(40.f, 0.5f, 40.f));
        place(pFloor, "PhysicsFloor", float3(-2.f, 3.42f, -14.f), float3(20.f, 0.f, 0.f), float3(4.f, 0.4f, 10.f));
        // A pyramid of 0.6 m crates, five at the bottom; a wall of them in front of the ramp, 6 wide and 5 high.
        const float c = 0.6f;
        for (int row = 0; row < 5; ++row)
            for (int i = 0; i < 5 - row; ++i)
                place(pCrate, "PhysicsCrate", float3(4.f + (float(i) + 0.5f * float(row)) * (c + 0.01f), float(row) * c, 0.f), float3(0.f), float3(c));
        for (int row = 0; row < 5; ++row)
            for (int i = 0; i < 6; ++i)
                place(pCrate, "PhysicsCrate", float3(-1.8f + float(i) * (c + 0.01f), float(row) * c, -3.f), float3(0.f), float3(c));
        // Balls over the pyramid, dropped as play starts; a heavy one at the top of the ramp.
        for (int i = 0; i < 6; ++i)
            place(pBall, "PhysicsBall", float3(4.2f + 0.45f * float(i), 4.f + 0.8f * float(i), 0.2f + 0.05f * float(i)), float3(0.f), float3(0.5f));
        place(pHeavy, "PhysicsHeavyBall", float3(0.f, 3.9f, -13.4f), float3(0.f), float3(1.2f));
        if (!AddSampleSettings(scene, "Prefabs/PhysicsTest", made, error))
            return false;
        if (!WriteMetaGuid(MetaPathFor(Absolute(scenePath)), Guid::Generate(), error) || !writeText(scenePath, FormatSceneFile(UniqueInstanceIds(scene))))
            return false;
        made.push_back(scenePath);
        messages.push_back("Made the physics test scene " + scenePath + " (crates, balls and a ramp: press Play; see it from "
            "--camera 9,4,9,1,1,-3)");
        m_assets.Refresh(made);
        return true;
    }

    bool ProjectContent::AddSampleSettings(SceneFileData& scene, const std::string& folder, std::vector<std::string>& made, std::string& error)
    {
        // The environment, the post processing and the sun as a new project's scene has them (plain objects; the sunset: the author,
        // 2026-10-16).
        (void)folder, (void)made, (void)error;
        scene.instances.push_back(PlainObjectFrom(AtmosphereObject()));
        scene.instances.push_back(PlainObjectFrom(PostProcessingObject()));
        InstanceData sun = PlainObject("Sun", "DirectionalLight");
        sun.rotation = kDefaultSunRotation;
        scene.instances.push_back(sun);
        return true;
    }

    std::string ProjectContent::StartupScene(const std::string& lastOpened)
    {
        // As Unity: the scene open when the project was last closed; else one the project has;
        // else a new, empty Scenes/SampleScene.scene (a new project starts with it).
        std::error_code ec;
        if (!lastOpened.empty() && std::filesystem::is_regular_file(Absolute(lastOpened), ec))
            return lastOpened;
        const auto scenes = AssetsOfType(AssetType::Scene);
        if (!scenes.empty())
            return scenes.front().first;
        if (std::filesystem::is_regular_file(Absolute("Scenes/SampleScene.scene"), ec))
            return "Scenes/SampleScene.scene";   // made a moment ago, not listed yet
        std::string scenePath, error;
        if (!CreateEmptyScene("Scenes", "SampleScene", scenePath, error))
        {
            warnings.push_back("Couldn't make Scenes/SampleScene.scene: " + error);
            return {};
        }
        return scenePath;
    }

    bool ProjectContent::CollectScene(const std::string& scenePath, SceneWorld& world, SceneDocument& document,
        RenderVariants& variants, Content& content, std::string& error, const SceneFileData* edited)
    {
        if (!LoadScene(scenePath, document, error, edited))
            return false;
        world.UpdateTransforms();
        SetDocument(&document);
        CollectRenderMeshes(world, variants, content);
        messages.push_back("Opened " + scenePath + ": " + std::to_string(document.InstanceCount()) + " instances, "
            + std::to_string(variants.List().size()) + " render meshes"
            + (m_fromCache ? " (" + std::to_string(m_fromCache) + " meshes from Cache/)" : ""));
        return true;
    }

    bool ProjectContent::UpgradeShaderFields(const std::string& type, Json::Value& fields, const std::string& where)
    {
        if ((type != "Sky" && type != "Water") || !fields.isObject() || !fields.isMember("material"))
            return false;
        const Json::Value old = fields["material"];
        fields.removeMember("material");
        const std::optional<Guid> guid = old.isString() ? Guid::Parse(old.asString()) : std::nullopt;
        if (!guid || guid->IsNull())
        {
            // None: the component's own shader at its defaults, as before (an override of None
            // stays one: its own shader, not the prefab's).
            if (!fields.isMember("shader"))
                fields["shader"] = "";
            return true;
        }
        const auto material = Materials().find(*guid);
        if (material == Materials().end())
        {
            warnings.push_back(where + ": its " + type + "'s material can't be read; it now uses its own shader's defaults "
                "(decision 0006: the " + type + " holds its shader's settings).");
            return true;
        }
        if (!fields.isMember("shader"))
            fields["shader"] = material->second.shader.ToString();
        const Json::Value values = MaterialValuesJson(material->second.values);
        for (const std::string& name : values.getMemberNames())
        {
            const std::string field = std::string(kShaderFieldPrefix) + name;
            if (!fields.isMember(field))
                fields[field] = values[name];
        }
        return true;
    }

    bool ProjectContent::UpgradeShaderEdits(std::map<std::string, Json::Value>& overrides, std::map<std::string, Json::Value>& added,
        const std::string& where)
    {
        // An override's address ends in its component's ID ("Sky#ab12"); an added component's ID is its key.
        bool upgraded = false;
        for (auto& [address, fields] : overrides)
        {
            const std::string id = address.substr(address.find_last_of('/') + 1);
            upgraded = UpgradeShaderFields(ComponentData{ id }.Type(), fields, where) || upgraded;
        }
        for (auto& [entity, components] : added)
            if (components.isObject())
                for (const std::string& id : components.getMemberNames())
                    upgraded = UpgradeShaderFields(ComponentData{ id }.Type(), components[id], where) || upgraded;
        return upgraded;
    }

    bool ProjectContent::UpgradeShaderHolders(PrefabFileData& prefab, const std::string& where)
    {
        bool upgraded = false;
        for (PrefabEntityData& entity : prefab.entities)
        {
            for (ComponentData& component : entity.components)
                upgraded = UpgradeShaderFields(component.Type(), component.fields, where) || upgraded;
            upgraded = UpgradeShaderEdits(entity.edits.overrides, entity.edits.added, where) || upgraded;
        }
        return upgraded;
    }

    bool ProjectContent::UpgradeShaderHolders(SceneFileData& scene, const std::string& where)
    {
        bool upgraded = false;
        for (InstanceData& instance : scene.instances)
            upgraded = UpgradeShaderEdits(instance.overrides, instance.added, where) || upgraded;
        return upgraded;
    }

    bool ProjectContent::ReadPrefab(const std::string& path, PrefabFileData& prefab)
    {
        std::string text;
        std::string error;
        if (ReadTextFile(Absolute(path), text) && ParsePrefabFile(text, prefab, error))
        {
            // Written back in the new form at once, so it no longer depends on the material it named.
            if (UpgradeShaderHolders(prefab, path))
            {
                if (WriteTextFile(Absolute(path), FormatPrefabFile(prefab)))
                    messages.push_back("Upgraded " + path + ": its Sky or Water now holds its shader's settings (decision 0006).");
                else
                    warnings.push_back("Couldn't write the upgraded " + path + " (decision 0006); it is upgraded again each time it's read.");
            }
            return true;
        }
        warnings.push_back("Couldn't read prefab " + path + ": " + (error.empty() ? "couldn't read the file" : error));
        return false;
    }

    bool ProjectContent::LoadScene(const std::string& scenePath, SceneDocument& document, std::string& error,
        const SceneFileData* edited)
    {
        // The scene file first: if it can't be used, nothing else is worth loading.
        const AssetRecord* sceneRecord = m_assets.FindByPath(scenePath);
        if (!sceneRecord || sceneRecord->type != AssetType::Scene)
        {
            error = "no scene at Assets/" + scenePath;
            return false;
        }
        std::string text;
        SceneFileData scene;
        if (edited)
            scene = *edited;
        else if (!ReadTextFile(Absolute(scenePath), text) || !ParseSceneFile(text, scene, error))
        {
            error = scenePath + ": " + (error.empty() ? "couldn't read the file" : error);
            return false;
        }
        sceneFileHash = edited ? 0 : SceneTextHash(text);
        if (!edited && UpgradeShaderHolders(scene, scenePath))
        {
            if (WriteTextFile(Absolute(scenePath), FormatSceneFile(scene)))
            {
                messages.push_back("Upgraded " + scenePath + ": its Skies and Waters now hold their shaders' settings (decision 0006).");
                std::string again;
                if (ReadTextFile(Absolute(scenePath), again))
                    sceneFileHash = SceneTextHash(again);
            }
            else
                warnings.push_back("Couldn't write the upgraded " + scenePath + " (decision 0006).");
        }

        ReloadPrefabs(document);   // every prefab in the project (cheap: they're small text files)
        document.LoadScene(scene);
        for (std::string& warning : document.TakeWarnings())
            warnings.push_back(std::move(warning));
        return true;
    }

    size_t ProjectContent::SceneTextHash(const std::string& text)
    {
        return std::hash<std::string>()(text);
    }

    bool ProjectContent::SaveScene(const std::string& scenePath, const SceneDocument& document, std::string& written,
        std::string& error)
    {
        written = FormatSceneFile(document.SaveScene());
        if (!WriteTextFile(Absolute(scenePath), written))
        {
            error = "couldn't write Assets/" + scenePath + " (is it read-only, or open in another program?)";
            return false;
        }
        return true;
    }

    size_t ProjectContent::ReloadPrefabs(SceneDocument& document)
    {
        // All read first, then built together, so a Wall read before the Torch it nests doesn't
        // count the Torch as missing.
        std::vector<SceneDocument::PrefabSource> prefabs;
        for (const auto& [path, guid] : AssetsOfType(AssetType::Prefab))
        {
            PrefabFileData prefab;
            if (!ReadPrefab(path, prefab))
                continue;
            prefabs.push_back({ guid, path, std::move(prefab) });
        }
        document.SetPrefabs(prefabs);
        const size_t count = prefabs.size();
        for (std::string& warning : document.TakeWarnings())
            warnings.push_back(std::move(warning));
        return count;
    }

    std::vector<flecs::entity_t> ReferencedPrefabRoots(const SceneDocument& document)
    {
        std::vector<flecs::entity_t> roots;
        for (const Guid& guid : document.ReferencedPrefabs())
            if (const flecs::entity prefab = document.Prefab(guid))
                roots.push_back(prefab.id());
        return roots;
    }

    void ProjectContent::CollectRenderMeshes(SceneWorld& world, RenderVariants& variants, Content& content)
    {
        // (What the scene names in fields counts as used, so a game spawning it doesn't wait.)
        variants.SetReferencedPrefabs(m_document ? ReferencedPrefabRoots(*m_document) : std::vector<flecs::entity_t>());
        // One upload per render variant: the mesh, with the sidecar's materials and the
        // prefab's or instance's slots on top.
        // (Animation A3: a still skinned mesh, its Static Mesh not Animated, is bent into the pose the
        // Animator above it holds: "<clip GUID>|<moment>|<loop>". One that plays a clip stays still.)
        std::set<std::string> told;
        variants.Collect(world, [&](flecs::entity entity) -> std::string {
            const flecs::entity owner = AnimatorAbove(entity);
            const Animator* animator = owner ? owner.try_get<Animator>() : nullptr;
            if (!animator || !animator->enabled || animator->clip.empty())
                return {};
            if (animator->mode != Animator::Mode::HoldPose)
            {
                const Name* name = entity.try_get<Name>();
                const std::string note = (name ? name->value : std::string("A mesh")) + ": its Animator plays a clip, but its Static "
                    "Mesh isn't Animated, so it stands still (tick Animated to animate it, or set the Animator to Hold Pose).";
                if (told.insert(note).second && !entity.has(flecs::Prefab))
                    warnings.push_back(note);
                return {};
            }
            char moment[32];
            std::snprintf(moment, sizeof(moment), "%.4f", animator->moment);
            return animator->clip + "|" + moment + "|" + (animator->loop ? "1" : "0");
        });
        for (const RenderVariant& variant : variants.List())
        {
            const LoadedMesh& loaded = LoadMesh(variant.mesh);
            if (!loaded.ok || loaded.mesh.indices.empty())   // (a file of animations only: nothing to draw)
            {
                content.variantItems.push_back(-1);
                continue;
            }
            MetaMaterials assignments = loaded.assignments;
            for (const auto& [slot, material] : variant.slots)
                assignments.slots[slot] = material;
            const AssetRecord* meshRecord = m_assets.Find(variant.mesh);
            content.variantItems.push_back(int32_t(content.items.size()));
            content.items.push_back({ loaded.mesh,
                ResolveMaterials(meshRecord->path, loaded.mesh, assignments, m_assets, Materials(), warnings) });
            content.sources.insert(meshRecord->path);
            if (!loaded.mesh.Skinned())
                continue;
            content.skinnedMeshes.insert(variant.mesh);
            content.skeletons.try_emplace(variant.mesh, loaded.mesh.bones);   // (still ones too: their sockets, A4)
            if (!loaded.mesh.shapes.empty())
                if (const auto [names, added] = content.shapes.try_emplace(variant.mesh); added)
                    for (const BlendShape& shape : loaded.mesh.shapes)
                        names->second.push_back(shape.name);
            if (content.humanoids.find(variant.mesh) == content.humanoids.end())
                content.humanoids[variant.mesh] = HumanoidOf(variant.mesh);   // (A5)
            if (!variant.animated)
            {
                // A still one: one shared mesh, in its held pose or as imported.
                MeshData& still = content.items.back().mesh;
                std::vector<affine3> boneToMesh;
                if (!variant.pose.empty() && HeldPoseOf(variant.pose, loaded.mesh.bones, boneToMesh, &content.humanoids[variant.mesh]))
                    BakePose(still, boneToMesh);
                else
                    DropSkin(still);
            }
        }

        CollectWater(world, content);
        CollectTerrain(world, content);
        CollectParticleMeshes(world, content);
        CollectDecalMaterials(world, content);

        // What the instances cover, for the camera. A scene has only what was placed in it: the
        // floor and light panel the preview stage used to add are gone (2026-10-11: a scene
        // builds its own), so an empty or unlit scene is dark. An empty scene frames a 10 m area
        // around the origin.
        world.World().each([&](flecs::entity, const MeshAsset& mesh, const WorldTransform& transform) {   // instances and their parts
            auto loaded = m_meshes.find(mesh.mesh);
            if (loaded != m_meshes.end() && loaded->second.ok)
                content.bounds = content.bounds | (loaded->second.mesh.bounds * transform.value);
        });
        if (content.bounds.isempty())
            content.bounds = box3(float3(-5.f, 0.f, -5.f), float3(5.f, 2.f, 5.f));
    }

    bool ProjectContent::Drawn(const SceneWorld& world, flecs::entity entity, bool enabled, bool present)
    {
        return enabled && present && world.InCurrentStage(entity) && SceneWorld::ActiveInHierarchy(entity);
    }

    flecs::entity_t ProjectContent::ChosenOcean(SceneWorld& world)
    {
        flecs::entity_t drawn = 0, any = 0;
        world.World().each([&](flecs::entity entity, const Water& water) {
            if (water.mode != Water::Mode::Ocean || !water.present || !world.InCurrentStage(entity))
                return;
            if (any == 0 || entity.id() < any)
                any = entity.id();
            if (Drawn(world, entity, water.enabled, water.present) && (drawn == 0 || entity.id() < drawn))
                drawn = entity.id();
        });
        return drawn != 0 ? drawn : any;
    }

    void ProjectContent::CollectWater(SceneWorld& world, Content& content)
    {
        // (Every Water, on or off: one switched off is made too, its tiles hidden, so switching it on is
        // at once. An Ocean: only the chosen one.)
        const flecs::entity_t ocean = ChosenOcean(world);
        world.World().each([&](flecs::entity entity, const Water& water) {
            if (!water.present || !world.InCurrentStage(entity))
                return;
            const WorldTransform* transform = entity.try_get<WorldTransform>();
            if (!transform)
                return;
            const Name* named = entity.try_get<Name>();
            const std::string name = named && !named->value.empty() ? named->value : std::string("Water");
            if (water.mode == Water::Mode::Ocean && entity.id() != ocean)
            {
                if (Drawn(world, entity, water.enabled, water.present))
                    warnings.push_back(name + ": a second Ocean in the scene; only the first is drawn.");
                return;
            }

            // Its look: its Shader (Water Simple without one, as before 2026-10-21's rename) and the settings it holds (decision
            // 0006). Each tile always gets its own moving copy (Per Instance), so neighbours' waves
            // meet. Named after the entity, so a change of its settings alone can be written in
            // place (WaterMaterialKey).
            ResolvedMaterial material = ResolveShaderSettings(name, water.shader.IsNull() ? kWaterSimpleShader : water.shader,
                water.settings, m_assets, warnings);
            material.material = WaterMaterialKey(entity.id());
            material.perInstance = true;
            auto addItem = [&](MeshData mesh) {
                content.items.push_back({ std::move(mesh), { material } });
                return uint32_t(content.items.size() - 1);
            };

            const float3 at = transform->value.m_translation;
            if (water.mode == Water::Mode::Ocean)
            {
                // Rings of tiles around the camera, then the flat far ring, all level at its height.
                uint32_t levels[kOceanLevels];
                for (int level = 0; level < kOceanLevels; ++level)
                {
                    const int quads = int(shader::OceanRingQuads(oceanDetail, level));   // (fewer further out, at a lower Ocean Detail)
                    levels[level] = addItem(MakeWaterTile(float2(OceanTileSize(level)), quads, quads));
                }
                for (const OceanTile& tile : OceanTiles())
                    content.placements.push_back({ name, levels[tile.level], float3(tile.offset.x, at.y, tile.offset.y), 0.f, true, entity.id() });
                const uint32_t far = addItem(MakeOceanFar());
                content.placements.push_back({ name, far, float3(0.f, at.y, 0.f), 0.f, true, entity.id() });
                return;
            }

            // A Plane: Width by Length times the entity's X and Z scale, turned about the up axis with
            // it (its other turns ignored: water lies level), covered with tiles.
            const float3 xAxis = transform->value.m_linear.row0, zAxis = transform->value.m_linear.row2;
            const float2 size(std::max(water.width, 0.1f) * length(xAxis), std::max(water.length, 0.1f) * length(zAxis));
            const float yaw = std::atan2(-xAxis.z, xAxis.x);
            const quat turn = rotationQuat(float3(0.f, 1.f, 0.f), yaw);
            const PlaneTiling tiling = TilePlane(size);
            const uint32_t item = addItem(MakeWaterTile(tiling.tileSize, tiling.quadsX, tiling.quadsZ));
            for (int z = 0; z < tiling.countZ; ++z)
                for (int x = 0; x < tiling.countX; ++x)
                {
                    const float2 offset = tiling.Offset(x, z);
                    content.placements.push_back({ name, item, at + applyQuat(turn, float3(offset.x, 0.f, offset.y)), degrees(yaw), false, entity.id() });
                }
        });
    }

    namespace
    {
        // The tiles last made for each terrain (its height steps and its data): an edit elsewhere in
        // the scene, or a change of a Terrain's look, uploads the scene again without reading the
        // heightmaps and building the tiles again, and sculpting changes just the tiles it touches
        // (terrain T2). A few kept (several terrains, undo and redo).
        std::vector<std::unique_ptr<TerrainTileSet>>& TerrainTileCache()
        {
            static std::vector<std::unique_ptr<TerrainTileSet>> cache;
            return cache;
        }
        // Which collect last used each set (TerrainTileSet::used): every set a drawn Terrain uses is
        // kept, however many; a few unused ones besides (undo back to a terrain's old data, a
        // Terrain switched off and on), the most recently used first.
        uint64_t& TerrainCollectStamp()
        {
            static uint64_t stamp = 1;
            return stamp;
        }
        constexpr size_t kUnusedTerrainSetsKept = 4;
        constexpr size_t kUnusedTerrainBytes = size_t(256) << 20;   // (a 4097 terrain's set is about 1.3 GB: none kept)
        size_t TerrainSetBytes(const TerrainTileSet& set)
        {
            size_t bytes = set.heights.size() * sizeof(float);
            for (const TerrainTile& tile : set.tiles)
                bytes += tile.mesh.positions.size() * (sizeof(float3) * 2 + sizeof(float4) + sizeof(float2))
                    + tile.mesh.indices.size() * sizeof(uint32_t);
            return bytes;
        }
        void TrimTerrainTiles()
        {
            auto& cache = TerrainTileCache();
            std::stable_sort(cache.begin(), cache.end(), [](const auto& a, const auto& b) { return a->used > b->used; });
            size_t keep = 0, unused = 0, unusedBytes = 0;
            for (; keep < cache.size(); ++keep)
            {
                if (cache[keep]->used == TerrainCollectStamp())
                    continue;
                unusedBytes += TerrainSetBytes(*cache[keep]);
                if (++unused > kUnusedTerrainSetsKept || unusedBytes > kUnusedTerrainBytes)
                    break;
            }
            // (Sorted by last use: everything in use comes before the first one dropped.)
            cache.resize(keep);
        }

        // A height step's entry (its fields filled in by ListField) as the builder reads it; none for a
        // type this engine doesn't know. A heightmap's image is found by the caller.
        std::optional<HeightStep> ReadHeightStep(const Json::Value& entry, std::vector<std::string>* unknown = nullptr)
        {
            auto number = [&](const char* field, float fallback) { return entry[field].isNumeric() ? entry[field].asFloat() : fallback; };
            auto text = [&](const char* field) { return entry[field].isString() ? entry[field].asString() : std::string(); };
            HeightStep step;
            const std::string type = text("type");
            if (type == "Heightmap")
                step.kind = HeightStepKind::Heightmap;
            else if (type == "Noise")
                step.kind = HeightStepKind::Noise;
            else if (type == "Terraces")
                step.kind = HeightStepKind::Terraces;
            else
                return std::nullopt;
            // A blend or style this engine doesn't know (a newer one's) reads as the default, said once.
            auto known = [&](const char* field, std::initializer_list<const char*> names) {
                const std::string value = text(field);
                for (const char* name : names)
                    if (value == name)
                        return;
                if (unknown && !value.empty())
                    unknown->push_back(std::string(field) + " \"" + value + "\"");
            };
            if (step.kind != HeightStepKind::Terraces)
                known("blend", { "Add", "Subtract", "Max", "Min" });
            if (step.kind == HeightStepKind::Noise)
                known("style", { "Fractal", "Ridged", "Billow" });
            const std::string blend = text("blend");
            step.blend = blend == "Subtract" ? HeightBlend::Subtract : blend == "Max" ? HeightBlend::Max : blend == "Min" ? HeightBlend::Min : HeightBlend::Add;
            // (A Noise step's Strength is in twentieths of the Height: kNoiseStrengthUnit, 2026-11-03.)
            step.strength = step.kind == HeightStepKind::Noise ? number("noiseStrength", 1.f) * kNoiseStrengthUnit : number("strength", 1.f);
            step.offset = number("offset", 0.f);
            const std::string style = text("style");
            step.noise.style = style == "Ridged" ? NoiseStyle::Ridged : style == "Billow" ? NoiseStyle::Billow : NoiseStyle::Fractal;
            step.noise.seed = uint32_t(std::clamp(number("seed", 0.f), 0.f, 1.0e9f));
            step.noise.size = number("size", 400.f);
            step.noise.octaves = int(number("octaves", 6.f));
            step.noise.roughness = number("roughness", 0.5f);
            step.noise.warp = number("warp", 0.f);
            step.spacing = number("spacing", 20.f);
            step.sharpness = number("sharpness", 0.7f);
            step.amount = number("amount", 1.f);
            return step;
        }

        TerrainShape ShapeOf(const Terrain& terrain)
        {
            TerrainShape shape;
            shape.width = terrain.width;
            shape.length = terrain.length;
            shape.height = terrain.height;
            shape.resolution = terrain.heightResolution;
            return shape;
        }

        // The heights: the steps' plus the sculpting, kept between 0 and the terrain's Height.
        void SumHeights(TerrainTileSet& set, const TerrainEditStore& store, int x0, int z0, int x1, int z1)
        {
            const int n = set.shape.resolution;
            if (set.heights.size() != set.base->size())
                set.heights = *set.base;
            const TerrainEdits* edits = set.data.empty() ? nullptr : store.Find(set.data);
            std::vector<float> resampled;
            const std::vector<float>* sculpt = nullptr;
            if (edits && !edits->sculpt.empty())
            {
                if (edits->resolution == n)
                    sculpt = &edits->sculpt;
                else
                {
                    resampled = edits->SculptAt(n);
                    sculpt = &resampled;
                }
                if (sculpt->size() != size_t(n) * size_t(n))
                    sculpt = nullptr;   // (not the size it says: none rather than a read past its end)
            }
            for (int z = z0; z < z1; ++z)
                for (int x = x0; x < x1; ++x)
                {
                    const size_t i = size_t(z) * size_t(n) + size_t(x);
                    set.heights[i] = std::clamp((*set.base)[i] + (sculpt ? (*sculpt)[i] : 0.f), 0.f, set.shape.height);
                }
            set.revision = set.data.empty() ? 0 : store.Revision(set.data);
        }
    }

    std::filesystem::path ProjectContent::TerrainDataFolderOf(const std::string& scenePath) const
    {
        return scenePath.empty() ? std::filesystem::path() : TerrainDataFolder(Absolute(scenePath));
    }

    TerrainTileSet* ProjectContent::FindTerrainTiles(uint64_t stepsKey, const std::string& data)
    {
        for (const auto& set : TerrainTileCache())
            if (set->stepsKey == stepsKey && set->data == data)
                return set.get();
        return nullptr;
    }

    std::vector<int> ProjectContent::ApplyTerrainEdits(TerrainTileSet& set, int x0, int z0, int x1, int z1, const TerrainEditStore& store)
    {
        const int n = set.shape.resolution;
        x0 = std::clamp(x0, 0, n);
        z0 = std::clamp(z0, 0, n);
        x1 = std::clamp(x1, 0, n);
        z1 = std::clamp(z1, 0, n);
        if (x0 >= x1 || z0 >= z1)
            return {};
        SumHeights(set, store, x0, z0, x1, z1);
        return UpdateTerrainTiles(set.shape, set.heights, set.tiles, x0, z0, x1, z1);
    }

    TerrainTileSet* ProjectContent::CopyTerrainTiles(const TerrainTileSet& from, const std::string& to)
    {
        if (TerrainTileSet* found = FindTerrainTiles(from.stepsKey, to))
            return found;
        auto copy = std::make_unique<TerrainTileSet>(from);
        copy->data = to;
        copy->revision = ~0ull;   // (not yet summed with its own data's edits)
        copy->used = TerrainCollectStamp();
        TerrainTileSet* made = copy.get();
        TerrainTileCache().push_back(std::move(copy));
        return made;
    }

    void ProjectContent::KeepTerrainTiles(const std::vector<std::pair<uint64_t, std::string>>& inUse)
    {
        ++TerrainCollectStamp();
        for (const auto& [stepsKey, data] : inUse)
            if (TerrainTileSet* set = FindTerrainTiles(stepsKey, data))
                set->used = TerrainCollectStamp();
        TrimTerrainTiles();
    }

    namespace
    {
        // Decoded images the rules read, by file, with the file's time they were read at.
        struct CachedImage
        {
            std::filesystem::file_time_type time;
            std::shared_ptr<const HeightImage> image;
        };
        std::map<std::filesystem::path, CachedImage>& RuleImageCache()
        {
            static std::map<std::filesystem::path, CachedImage> cache;
            return cache;
        }
    }

    const HeightImage* ProjectContent::RuleImage(const std::string& text, const std::string& name,
        std::vector<std::shared_ptr<const HeightImage>>& keep)
    {
        const std::optional<Guid> guid = Guid::Parse(text);
        const AssetRecord* record = guid ? m_assets.Find(*guid) : nullptr;
        if (!record)
        {
            warnings.push_back(name + ": a rule's image points at no asset (deleted?); left out.");
            return nullptr;
        }
        const std::filesystem::path file = Absolute(record->path);
        std::error_code ec;
        const auto time = std::filesystem::last_write_time(file, ec);
        CachedImage& cached = RuleImageCache()[file];
        if (!cached.image || cached.time != time)
        {
            auto read = std::make_shared<HeightImage>();
            std::string error;
            if (!ReadHeightImage(file, *read, error))
            {
                warnings.push_back(name + ": couldn't read " + record->path + " (" + error + "); left out.");
                RuleImageCache().erase(file);
                return nullptr;
            }
            cached = { time, read };
        }
        keep.push_back(cached.image);
        return cached.image.get();
    }

    std::vector<GrassKind> ProjectContent::TerrainGrassKinds(const Json::Value& list, const char* what, const std::string& name,
        const std::function<const HeightImage*(const std::string& layerId)>& layer, std::vector<std::shared_ptr<const HeightImage>>& images)
    {
        std::vector<GrassKind> kinds;
        if (!list.isArray())
            return kinds;
        auto image = [&](const std::string& text) { return RuleImage(text, name, images); };
        for (Json::ArrayIndex i = 0; i < list.size(); ++i)
        {
            std::vector<std::string> unknown;
            kinds.push_back(ReadGrassKind(list[i], image, layer, &unknown));
            if (kinds.back().id.empty())   // (written without ids: each its own scatter all the same)
                kinds.back().seed ^= (i + 1) * 0x85ebca6bu;
            for (const std::string& input : unknown)
                warnings.push_back(name + ": " + what + " " + std::to_string(i + 1) + " has a rule reading \"" + input
                    + "\", which this engine doesn't know (made by a newer one?); left out.");
        }
        return kinds;
    }

    void ProjectContent::CollectGrass(const Json::Value& list, const char* what, uint64_t entity, const std::string& name,
        std::map<uint64_t, std::vector<Content::GrassMeshes>>& out, Content& content)
    {
        if (!list.isArray() || list.empty())
            return;
        std::vector<Content::GrassMeshes>& types = out[entity];
        // (One item per mesh and Materials, shared by every type that uses them.)
        std::map<std::pair<Guid, std::map<std::string, Guid>>, uint32_t> made;
        for (Json::ArrayIndex i = 0; i < list.size(); ++i)
        {
            const Json::Value& entry = list[i];
            Content::GrassMeshes& meshes = types.emplace_back();
            meshes.id = entry["id"].isString() ? entry["id"].asString() : std::string();
            const std::string label = name + ": " + what + " " + std::to_string(i + 1);
            const std::optional<Guid> prefab = entry["prefab"].isString() && !entry["prefab"].asString().empty()
                ? Guid::Parse(entry["prefab"].asString()) : std::nullopt;
            if (!prefab)
                continue;   // (not chosen yet)
            if (!m_document || !m_document->Prefab(*prefab))
            {
                warnings.push_back(label + "'s prefab isn't in the project (deleted?); it doesn't grow.");
                continue;
            }
            for (const SceneDocument::PrefabMeshPart& part : m_document->PrefabMeshParts(*prefab))
            {
                const auto key = std::make_pair(part.mesh, part.slots);
                auto found = made.find(key);
                if (found == made.end())
                {
                    const LoadedMesh& loaded = LoadMesh(part.mesh);
                    const AssetRecord* record = m_assets.Find(part.mesh);
                    if (!loaded.ok || !record || loaded.mesh.indices.empty())
                        continue;
                    MetaMaterials assignments = loaded.assignments;
                    for (const auto& [slot, material] : part.slots)
                        assignments.slots[slot] = material;
                    found = made.emplace(key, uint32_t(content.items.size())).first;
                    std::vector<ResolvedMaterial> materials = ResolveMaterials(record->path, loaded.mesh, assignments, m_assets, Materials(), warnings);
                    // (A Per Instance material's copy each would be thousands, and the pool grows as the
                    // camera moves: grass shares its material's Copies instead.)
                    for (ResolvedMaterial& material : materials)
                        material.perInstance = false;
                    content.items.push_back({ loaded.mesh, std::move(materials) });
                    content.sources.insert(record->path);
                }
                meshes.parts.push_back({ found->second, part.local });
            }
            if (meshes.parts.empty())
                warnings.push_back(label + "'s prefab has no mesh with Materials to draw; it doesn't grow.");
        }
    }

    TerrainRuleSet ProjectContent::TerrainRules(const Terrain& terrain, const std::string& name)
    {
        TerrainRuleSet set;
        set.resolution = TerrainWeightResolution(terrain.splatResolution);
        const Json::Value& layers = terrain.layers;
        const int count = layers.isArray() ? std::min(int(layers.size()), kTerrainLayers) : 0;
        auto image = [&](const std::string& text) { return RuleImage(text, name, set.images); };
        for (int i = 0; i < count; ++i)
        {
            std::vector<std::string> unknown;
            set.layers.push_back(ReadLayerRule(layers[Json::ArrayIndex(i)], i == 0, image, &unknown));
            const Json::Value& id = layers[Json::ArrayIndex(i)]["id"];
            set.layerIds.push_back(id.isString() ? id.asString() : std::string());
            for (const std::string& input : unknown)
                warnings.push_back(name + ": layer " + std::to_string(i + 1) + " has a rule reading \"" + input
                    + "\", which this engine doesn't know (made by a newer one?); left out.");
            set.reach = std::max(set.reach, RuleReach(set.layers.back()));
        }
        return set;
    }

    uint64_t ProjectContent::TerrainRulesKey(const Terrain& terrain, bool* settling) const
    {
        if (settling)
            *settling = false;
        uint64_t hash = 1469598103934665603ull;
        auto mix = [&](const void* data, size_t bytes) {
            const uint8_t* p = static_cast<const uint8_t*>(data);
            for (size_t i = 0; i < bytes; ++i)
                hash = (hash ^ p[i]) * 1099511628211ull;
        };
        mix(&terrain.splatResolution, sizeof(terrain.splatResolution));
        Json::StreamWriterBuilder writer;
        writer["indentation"] = "";
        std::vector<std::string> images;
        const Json::Value& layers = terrain.layers;
        const int count = layers.isArray() ? std::min(int(layers.size()), kTerrainLayers) : 0;
        mix(&count, sizeof(count));
        for (int i = 0; i < count; ++i)
        {
            const Json::Value& layer = layers[Json::ArrayIndex(i)];
            // (Its id too: the painting is added by it, so two alike layers swapped must be noticed.)
            const std::string text = Json::writeString(writer, layer["weight"]) + Json::writeString(writer, layer["rules"])
                + Json::writeString(writer, layer["id"]);
            mix(text.data(), text.size());
            if (layer["weight"].isString())
                images.push_back(layer["weight"].asString());
            for (const Json::Value& rule : layer["rules"])
                if (rule["input"].isString() && rule["input"].asString() == "Map" && rule["map"].isString())
                    images.push_back(rule["map"].asString());
        }
        for (const std::string& text : images)
        {
            const std::optional<Guid> guid = Guid::Parse(text);
            const AssetRecord* record = guid ? m_assets.Find(*guid) : nullptr;
            if (!record)
                continue;
            mix(record->path.data(), record->path.size());
            std::error_code ec;
            const std::filesystem::path file = Absolute(record->path);
            const auto time = std::filesystem::last_write_time(file, ec);
            if (ec)
                continue;
            const auto stamp = time.time_since_epoch().count();
            mix(&stamp, sizeof(stamp));
            const auto age = std::filesystem::file_time_type::clock::now() - time;
            if (settling && age >= decltype(age)::zero() && age < std::chrono::milliseconds(500))
                *settling = true;
        }
        return hash;
    }

    void ProjectContent::ClearTerrainTiles()
    {
        RuleImageCache().clear();   // (another scene: its images are read again when needed)
        TerrainTileCache().clear();
    }

    TerrainTileSet& ProjectContent::TerrainTiles(const Terrain& terrain, const std::string& name)
    {
        TerrainEditStore& store = Terrains();
        const uint64_t stepsKey = TerrainGeometryKey(terrain);
        // Its edits, read from beside the scene the first time (a missing file is said once, here).
        std::string dataWarning;
        if (!terrain.data.empty())
            store.Get(terrain.data, m_terrainDataFolder, &dataWarning);
        const uint64_t revision = terrain.data.empty() ? 0 : store.Revision(terrain.data);
        auto& cache = TerrainTileCache();
        if (TerrainTileSet* found = FindTerrainTiles(stepsKey, terrain.data))
        {
            found->used = TerrainCollectStamp();
            if (found->revision != revision)
            {
                // Edited since (undo after the scene was refreshed, a change not drawn at the time):
                // the tiles again from the steps' heights already made.
                const int n = found->shape.resolution;
                SumHeights(*found, store, 0, 0, n, n);
                found->tiles = MakeTerrainTiles(found->shape, found->heights);
            }
            warnings.insert(warnings.end(), found->warnings.begin(), found->warnings.end());   // (every time, as missing textures are)
            return *found;
        }

        auto set = std::make_unique<TerrainTileSet>();
        set->stepsKey = stepsKey;
        set->data = terrain.data;
        set->shape = ShapeOf(terrain);
        if (!dataWarning.empty())
            set->warnings.push_back(name + ": " + dataWarning + ".");
        // The steps' heights: shared with another set of the same steps (another data), else made.
        for (const auto& other : cache)
            if (other->stepsKey == stepsKey)
            {
                set->base = other->base;
                set->warnings.insert(set->warnings.end(), other->warnings.begin(), other->warnings.end());
                break;
            }
        if (!set->base)
        {
            std::vector<HeightImage> images(terrain.heightSteps.size());
            std::vector<HeightStep> steps;
            for (Json::ArrayIndex i = 0; i < terrain.heightSteps.size(); ++i)
            {
                const Json::Value& entry = terrain.heightSteps[i];
                std::vector<std::string> unknown;
                std::optional<HeightStep> read = ReadHeightStep(entry, &unknown);
                for (const std::string& what : unknown)
                    set->warnings.push_back(name + ": height step " + std::to_string(i + 1) + " has a " + what
                        + " this engine doesn't know (made by a newer one?); read as the default.");
                if (!read)
                {
                    set->warnings.push_back(name + ": height step " + std::to_string(i + 1) + " is a \"" + entry["type"].asString()
                        + "\" step, which this engine doesn't know (made by a newer one?); left out.");
                    continue;
                }
                HeightStep step = *read;
                const std::string text = step.kind == HeightStepKind::Heightmap && entry["texture"].isString() ? entry["texture"].asString() : std::string();
                if (!text.empty())
                {
                    const std::optional<Guid> guid = Guid::Parse(text);
                    const AssetRecord* record = guid ? m_assets.Find(*guid) : nullptr;
                    std::string error;
                    if (!record)
                        set->warnings.push_back(name + ": height step " + std::to_string(i + 1) + "'s heightmap points at no asset (deleted?); left out.");
                    else if (!ReadHeightImage(Absolute(record->path), images[i], error))
                        set->warnings.push_back(name + ": couldn't read the heightmap " + record->path + " (" + error + "); left out.");
                    else
                    {
                        step.image = &images[i];
                        if (images[i].width < terrain.heightResolution / 2)
                            messages.push_back(name + ": the heightmap " + record->path + " is " + std::to_string(images[i].width) + " pixels wide, "
                                "under half the terrain's Heightmap Resolution; it is stretched (smooth, but without fine detail).");
                    }
                }
                steps.push_back(step);
            }
            set->base = std::make_shared<const std::vector<float>>(BuildTerrainHeights(set->shape, steps));
        }
        const int n = set->shape.resolution;
        SumHeights(*set, store, 0, 0, n, n);
        set->tiles = MakeTerrainTiles(set->shape, set->heights);
        warnings.insert(warnings.end(), set->warnings.begin(), set->warnings.end());
        set->used = TerrainCollectStamp();
        cache.push_back(std::move(set));
        return *cache.back();   // (trimmed after the collect: TrimTerrainTiles)
    }

    uint64_t ProjectContent::TerrainGeometryKey(const Terrain& terrain, bool* settling) const
    {
        if (settling)
            *settling = false;
        uint64_t hash = 1469598103934665603ull;
        auto mix = [&](const void* data, size_t bytes) {
            const uint8_t* p = static_cast<const uint8_t*>(data);
            for (size_t i = 0; i < bytes; ++i)
                hash = (hash ^ p[i]) * 1099511628211ull;
        };
        const TerrainShape shape = ShapeOf(terrain);
        mix(&shape.width, sizeof(float));
        mix(&shape.length, sizeof(float));
        mix(&shape.height, sizeof(float));
        mix(&shape.resolution, sizeof(int));
        Json::StreamWriterBuilder writer;
        writer["indentation"] = "";
        const std::string steps = Json::writeString(writer, terrain.heightSteps);
        mix(steps.data(), steps.size());
        for (const Json::Value& step : terrain.heightSteps)
        {
            const std::optional<Guid> guid = step["texture"].isString() ? Guid::Parse(step["texture"].asString()) : std::nullopt;
            const AssetRecord* record = guid ? m_assets.Find(*guid) : nullptr;
            if (!record)
                continue;
            mix(record->path.data(), record->path.size());
            std::error_code ec;
            const std::filesystem::path file = Absolute(record->path);
            // A file written in the last half second may still be being written (a re-export): the
            // caller waits until it has been still that long, so it isn't read half-made.
            const auto written = std::filesystem::last_write_time(file, ec);
            const auto age = std::filesystem::file_time_type::clock::now() - written;
            if (settling && !ec && age >= decltype(age)::zero() && age < std::chrono::milliseconds(500))
                *settling = true;   // (a time in the future, from another clock, isn't waited for)
            const auto size = std::filesystem::file_size(file, ec);
            if (!ec)
                mix(&size, sizeof(size));
            const auto time = std::filesystem::last_write_time(file, ec).time_since_epoch().count();
            if (!ec)
                mix(&time, sizeof(time));
        }
        return hash;
    }

    Json::Value ProjectContent::TerrainLook(const Terrain& terrain, int* droppedLayers)
    {
        Json::Value look = terrain.settings.isObject() ? terrain.settings : Json::Value(Json::objectValue);
        const Json::Value layers = TerrainLayerSettings(terrain.layers, terrain.width, terrain.length, droppedLayers);
        for (const std::string& name : layers.getMemberNames())
            look[name] = layers[name];
        return look;
    }

    void ProjectContent::CollectTerrain(SceneWorld& world, Content& content)
    {
        ++TerrainCollectStamp();
        world.World().each([&](flecs::entity entity, const Terrain& terrain) {
            // (On or off: one switched off is made too, its tiles hidden, so switching it on is at once.)
            if (!terrain.present || !world.InCurrentStage(entity))
                return;
            const WorldTransform* transform = entity.try_get<WorldTransform>();
            if (!transform)
                return;
            const Name* named = entity.try_get<Name>();
            const std::string name = named && !named->value.empty() ? named->value : std::string("Terrain");

            // Its tiles: kept while their inputs stay the same, else made from its steps and its edits.
            const TerrainTileSet& set = TerrainTiles(terrain, name);

            // Its look: its Shader (Terrain without one), its settings and its layers (decision 0007),
            // shared by every tile; named after the entity, so a change of look alone can be written
            // in place (TerrainMaterialKey).
            int dropped = 0;
            const Json::Value look = TerrainLook(terrain, &dropped);
            if (dropped > 0)
                warnings.push_back(name + ": " + std::to_string(dropped) + " layer(s) past the eighth aren't drawn (a terrain draws 8 at most).");
            ResolvedMaterial material = ResolveShaderSettings(name, terrain.shader.IsNull() ? kTerrainShader : terrain.shader, look, m_assets, warnings);
            material.material = TerrainMaterialKey(entity.id());

            // Placed from the entity's position only: a terrain lies level, from its corner along +X
            // and +Z (its rotation and scale don't apply, as Unity's).
            const float3 at = transform->value.m_translation;
            for (size_t t = 0; t < set.tiles.size(); ++t)
            {
                const TerrainTile& tile = set.tiles[t];
                const uint32_t item = uint32_t(content.items.size());
                content.items.push_back({ tile.mesh, { material } });
                ContentPlacement placement{ name, item, at + float3(tile.corner.x, 0.f, tile.corner.y), 0.f, false, entity.id() };
                placement.terrainTile = int(t);
                content.placements.push_back(placement);
            }
            content.bounds = content.bounds | box3(at, at + float3(terrain.width, terrain.height, terrain.length));
            content.terrains[entity.id()] = { set.stepsKey, set.data };
            CollectGrass(terrain.grass, "grass", entity.id(), name, content.grass, content);
            CollectGrass(terrain.trees, "tree", entity.id(), name, content.trees, content);   // (T6b: placed the same way)
        });
        TrimTerrainTiles();
    }

    void ProjectContent::CollectDecalMaterials(SceneWorld& world, Content& content)
    {
        std::set<Guid> made;
        const auto add = [&](flecs::entity entity, const Decal& decal, bool inPrefab) {
            if (decal.material.IsNull() || !decal.present || (!inPrefab && !world.InCurrentStage(entity)) || !made.insert(decal.material).second)
                return;
            const AssetRecord* record = m_assets.Find(decal.material);
            if (!record || Materials().find(decal.material) == Materials().end())
                return;   // (not a material that can be read: the decal isn't drawn; the Inspector shows the field's state)
            // The carrier: one small square, its one slot given the decal's material. Never placed.
            MeshData carrier = MakeWaterTile(float2(0.01f), 1, 1);
            MetaMaterials assignments;
            assignments.slots[carrier.slots.front().name] = decal.material;
            std::vector<std::string> warnings;
            std::vector<ResolvedMaterial> materials = ResolveMaterials("Decal", carrier, assignments, m_assets, Materials(), warnings);
            for (ResolvedMaterial& material : materials)
                material.perInstance = false;
            content.items.push_back({ std::move(carrier), std::move(materials) });
            content.sources.insert(record->path);
        };
        world.World().each([&](flecs::entity entity, const Decal& decal) { add(entity, decal, false); });
        // The decals of the prefabs the project has loaded (what the scene places or names in a field)
        // too, so one a game places while playing (decals D5) doesn't wait for its material.
        world.World().query_builder<const Decal>().with(flecs::Prefab).build().each(
            [&](flecs::entity entity, const Decal& decal) { add(entity, decal, true); });
    }

    void ProjectContent::CollectParticleMeshes(SceneWorld& world, Content& content)
    {
        // (One item per mesh and Materials, shared by every emitter that uses them.)
        std::map<std::pair<Guid, std::map<std::string, Guid>>, uint32_t> made;
        world.World().each([&](flecs::entity entity, const ParticleEmitter& emitter) {
            if (emitter.prefab.IsNull() || !emitter.enabled || !emitter.present || !world.InCurrentStage(entity)
                || !SceneWorld::ActiveInHierarchy(entity))
                return;
            const Name* named = entity.try_get<Name>();
            const std::string name = named ? named->value : std::string("Particle Emitter");
            if (!m_document || !m_document->Prefab(emitter.prefab))
            {
                warnings.push_back(name + ": its Prefab isn't in the project (deleted?); it gives off nothing.");
                return;
            }
            for (const SceneDocument::PrefabMeshPart& part : m_document->PrefabMeshParts(emitter.prefab))
            {
                const auto key = std::make_pair(part.mesh, part.slots);
                auto found = made.find(key);
                if (found == made.end())
                {
                    const LoadedMesh& loaded = LoadMesh(part.mesh);
                    const AssetRecord* record = m_assets.Find(part.mesh);
                    if (!loaded.ok || !record || loaded.mesh.indices.empty())
                        continue;
                    MetaMaterials assignments = loaded.assignments;
                    for (const auto& [slot, material] : part.slots)
                        assignments.slots[slot] = material;
                    found = made.emplace(key, uint32_t(content.items.size())).first;
                    std::vector<ResolvedMaterial> materials = ResolveMaterials(record->path, loaded.mesh, assignments, m_assets, Materials(), warnings);
                    for (ResolvedMaterial& material : materials)
                        material.perInstance = false;   // (hundreds of copies: they share their material's)
                    content.items.push_back({ loaded.mesh, std::move(materials) });
                    content.sources.insert(record->path);
                }
                content.particleMeshes[entity.id()] = found->second;   // (the first drawn mesh: P4 takes one)
                return;
            }
            warnings.push_back(name + ": its Prefab has no mesh with Materials to draw; it gives off nothing.");
        });
    }

    std::vector<std::string> ProjectContent::CreatePrefabs()
    {
        // Meshes that some prefab already uses.
        std::set<Guid> used;
        std::string text;
        for (const auto& [path, guid] : AssetsOfType(AssetType::Prefab))
        {
            PrefabFileData prefab;
            std::string error;
            if (!ReadTextFile(Absolute(path), text) || !ParsePrefabFile(text, prefab, error))
                continue;
            for (const PrefabEntityData& entity : prefab.entities)
                for (const ComponentData& component : entity.components)
                    if (component.Type() == "StaticMesh")
                        if (const auto mesh = Guid::Parse(component.fields["mesh"].asString()))
                            used.insert(*mesh);
        }

        std::vector<std::string> created;
        for (const auto& [path, guid] : AssetsOfType(AssetType::Mesh))
        {
            if (used.count(guid))
                continue;
            const std::filesystem::path meshPath = FromUtf8(path);
            const std::string prefabPath = ToUtf8(meshPath.parent_path() / (ToUtf8(meshPath.stem()) + kPrefabExtension));
            std::error_code ec;
            if (std::filesystem::exists(Absolute(prefabPath), ec))
            {
                warnings.push_back("Didn't make " + prefabPath + " for " + path + ": a file with that name exists.");
                continue;
            }
            std::string error;
            if (!WritePrefabFor(path, guid, prefabPath, error))
            {
                warnings.push_back("Couldn't write " + prefabPath + (error.empty() ? "" : ": " + error));
                continue;
            }
            created.push_back(prefabPath);
            messages.push_back("Made prefab " + prefabPath + " for " + path);
        }
        return created;
    }

    bool ProjectContent::WritePrefabFor(const std::string& meshPath, const Guid& mesh, const std::string& prefabPath, std::string& error)
    {
        // One entity named after the prefab file, drawing the mesh, with a Material Slots component
        // listing the mesh's slots (as its sidecar assigns them, "" where it assigns nothing), so the
        // Inspector shows them and instances can override them; its sidecar too, so it can be
        // placed at once.
        PrefabFileData prefab;
        PrefabEntityData root;
        root.id = NewEntityId();
        root.name = ToUtf8(FromUtf8(prefabPath).stem());
        ComponentData component{ NewComponentId("StaticMesh") };
        component.fields["mesh"] = mesh.ToString();
        root.components.push_back(component);
        ComponentData slots{ NewComponentId("MaterialSlots") };
        slots.fields = Json::Value(Json::objectValue);
        // Importing it (or reading the cache) lists its slots in the sidecar, if not done yet.
        const LoadedMesh& loaded = LoadMesh(mesh);
        if (loaded.ok)
            for (const SlotMaterial& slot : loaded.mesh.slots)
            {
                const auto assigned = loaded.assignments.slots.find(slot.name);
                slots.fields[slot.name] = assigned == loaded.assignments.slots.end() || assigned->second.IsNull()
                    ? std::string() : assigned->second.ToString();
            }
        root.components.push_back(slots);
        prefab.entities.push_back(root);
        if (!WriteMetaGuid(MetaPathFor(Absolute(prefabPath)), Guid::Generate(), error))
            return false;
        if (!WriteTextFile(Absolute(prefabPath), FormatPrefabFile(prefab)))
        {
            error = "couldn't write the file";
            return false;
        }
        return true;
    }

    bool ProjectContent::CreatePrefabFile(const std::string& folder, const std::string& name, PrefabFileData& data,
        std::string& prefabPath, Guid& guid, std::string& error)
    {
        if (data.entities.empty())
        {
            error = "nothing to put in it";
            return false;
        }
        // Characters Windows doesn't allow in file names become "_"; no trailing dots or spaces.
        std::string safe;
        for (char c : name)
            safe += std::string("<>:\"/\\|?*").find(c) != std::string::npos || uint8_t(c) < 32 ? '_' : c;
        while (!safe.empty() && (safe.back() == '.' || safe.back() == ' '))
            safe.pop_back();
        if (safe.empty())
            safe = "Prefab";
        std::error_code ec;
        const std::filesystem::path where = folder.empty() ? m_project.AssetsFolder() : Absolute(folder);
        std::filesystem::create_directories(where, ec);
        std::string stem = safe;
        for (int n = 1; std::filesystem::exists(where / FromUtf8(stem + kPrefabExtension), ec); ++n)
            stem = safe + " " + std::to_string(n);
        prefabPath = (folder.empty() ? std::string() : folder + "/") + stem + kPrefabExtension;
        data.entities.front().name = stem;
        guid = Guid::Generate();
        // The sidecar first, so the watcher finds the GUID already there.
        if (!WriteMetaGuid(MetaPathFor(Absolute(prefabPath)), guid, error))
            return false;
        if (!WriteTextFile(Absolute(prefabPath), FormatPrefabFile(data)))
        {
            error = "couldn't write Assets/" + prefabPath;
            return false;
        }
        m_assets.Refresh({ prefabPath });
        messages.push_back("Made prefab " + prefabPath);
        return true;
    }

    size_t ProjectContent::CountDeletedReferences(const SceneDocument& document, const Guid& prefab, const PrefabDeletion& deletion,
        const std::string& skipScene, size_t& files)
    {
        files = 0;
        size_t total = 0;
        // What hangs inside something, by its owner, relative to it ("a91f03c7/5e7a91c0" ->
        // a91f03c7: 5e7a91c0).
        auto byOwner = [](const std::vector<std::pair<std::string, std::string>>& parents) {
            std::map<std::string, std::vector<std::string>> map;
            for (const auto& [id, parent] : parents)
            {
                const size_t slash = parent.find('/');
                if (slash != std::string::npos)
                    map[parent.substr(0, slash)].push_back(parent.substr(slash + 1));
            }
            return map;
        };
        for (const auto& [path, guid] : AssetsOfType(AssetType::Scene))
        {
            if (path == skipScene)
                continue;
            std::string text, error;
            SceneFileData scene;
            if (!ReadTextFile(Absolute(path), text) || !ParseSceneFile(text, scene, error))
                continue;
            std::vector<std::pair<std::string, std::string>> parents;
            for (const InstanceData& line : scene.instances)
                parents.push_back({ line.id, line.parent });
            const auto hung = byOwner(parents);
            size_t here = 0;
            for (const InstanceData& line : scene.instances)
            {
                const auto under = hung.find(line.id);
                here += document.CountDeletedReferences(prefab, deletion, line.prefab, { line.overrides, line.added, line.removed },
                    under != hung.end() ? under->second : std::vector<std::string>());
            }
            total += here;
            files += here > 0 ? 1 : 0;
        }
        for (const auto& [path, guid] : AssetsOfType(AssetType::Prefab))
        {
            if (guid == prefab)
                continue;
            PrefabFileData other;
            if (!ReadPrefab(path, other))
                continue;
            std::vector<std::pair<std::string, std::string>> parents;
            for (const PrefabEntityData& entity : other.entities)
                parents.push_back({ entity.id, entity.parent });
            const auto hung = byOwner(parents);
            size_t here = 0;
            for (const PrefabEntityData& entity : other.entities)
                if (entity.IsNested())
                {
                    const auto under = hung.find(entity.id);
                    here += document.CountDeletedReferences(prefab, deletion, entity.prefab, entity.edits,
                        under != hung.end() ? under->second : std::vector<std::string>());
                }
            total += here;
            files += here > 0 ? 1 : 0;
        }
        return total;
    }

    bool ProjectContent::NamePrefabAfterFile(const std::string& prefabPath, std::string& error)
    {
        std::string text;
        PrefabFileData prefab;
        if (!ReadTextFile(Absolute(prefabPath), text))
        {
            error = "couldn't read the file";
            return false;
        }
        if (!ParsePrefabFile(text, prefab, error))
            return false;
        PrefabEntityData* root = prefab.entities.empty() ? nullptr : &prefab.entities[0];
        const std::string name = ToUtf8(FromUtf8(prefabPath).stem());
        if (!root || root->name == name)
            return true;   // nothing to change
        root->name = name;
        if (!WriteTextFile(Absolute(prefabPath), FormatPrefabFile(prefab)))
        {
            error = "couldn't write the file";
            return false;
        }
        return true;
    }

    bool ProjectContent::CreatePrefabFor(const std::string& meshPath, std::string& prefabPath, std::string& error)
    {
        const AssetRecord* record = m_assets.FindByPath(meshPath);
        if (!record || record->type != AssetType::Mesh)
        {
            error = meshPath + " isn't a mesh";
            return false;
        }
        // Next to the mesh, named after it; "Rock 2.prefab" and so on if that name is taken.
        // (An object of a split file: named after the object, beside the file.)
        const std::filesystem::path mesh = FromUtf8(record->object.empty() ? meshPath : ToUtf8(AssetFile(std::filesystem::path(), *record)));
        std::string stem = record->object.empty() ? ToUtf8(mesh.stem()) : record->object;
        for (char& c : stem)
            if (std::string_view("<>:\"/\\|?*").find(c) != std::string_view::npos)
                c = '_';
        std::error_code ec;
        for (int n = 1; n < 1000; ++n)
        {
            const std::string name = n == 1 ? stem : stem + " " + std::to_string(n);
            prefabPath = ToUtf8(mesh.parent_path() / (name + kPrefabExtension));
            if (!std::filesystem::exists(Absolute(prefabPath), ec))
                break;
        }
        if (!WritePrefabFor(meshPath, record->guid, prefabPath, error))
            return false;
        messages.push_back("Made prefab " + prefabPath + " for " + meshPath);
        return true;
    }

    bool ProjectContent::CreateScene(const std::string& scenePath, std::string& error, uint32_t scatter)
    {
        if (FromUtf8(scenePath).extension() != kSceneExtension)
        {
            error = "a scene's name should end in .scene";
            return false;
        }
        std::error_code ec;
        if (std::filesystem::exists(Absolute(scenePath), ec))
        {
            error = "Assets/" + scenePath + " already exists";
            return false;
        }

        // Every prefab, in path order. Prefabs made a moment ago aren't in the database yet,
        // so read the folder's prefab files and their sidecars directly.
        struct Entry { std::string path; Guid guid; box3 bounds; };
        std::vector<Entry> prefabs;
        std::string text;
        for (const auto& item : std::filesystem::recursive_directory_iterator(m_project.AssetsFolder(), ec))
        {
            if (item.path().extension() != kPrefabExtension)
                continue;
            Guid guid;
            PrefabFileData prefab;
            std::string problem;
            const std::string path = ToUtf8(std::filesystem::relative(item.path(), m_project.AssetsFolder(), ec));
            if (ReadMetaGuid(MetaPathFor(item.path()), guid, problem) != MetaReadResult::Ok)
            {
                warnings.push_back("Left " + path + " out of the scene: its .meta file can't be used"
                    + (problem.empty() ? "" : " (" + problem + ")") + ".");
                continue;
            }
            if (!ReadTextFile(item.path(), text) || !ParsePrefabFile(text, prefab, problem))
            {
                warnings.push_back("Left " + path + " out of the scene: " + (problem.empty() ? "couldn't read the file" : problem) + ".");
                continue;
            }
            Entry entry{ path, guid, box3::empty() };
            for (const ComponentData& component : prefab.Root()->components)
                if (component.Type() == "StaticMesh")
                    if (const auto mesh = Guid::Parse(component.fields["mesh"].asString()))
                        if (const LoadedMesh& loaded = LoadMesh(*mesh); loaded.ok)
                            entry.bounds = loaded.mesh.bounds;
            prefabs.push_back(entry);
        }
        std::sort(prefabs.begin(), prefabs.end(), [](const Entry& a, const Entry& b) { return a.path < b.path; });

        if (scatter > 0 && prefabs.empty())
        {
            error = "no prefab to scatter (the console says why any were left out; --create-prefabs makes one per mesh)";
            return false;
        }
        SceneFileData scene;
        std::set<std::string> ids;   // random IDs can repeat by chance among many instances
        auto newId = [&] {
            std::string id;
            do
                id = NewEntityId();
            while (!ids.insert(id).second);
            return id;
        };
        if (scatter == 0 || prefabs.empty())
        {
            std::vector<box3> bounds;
            for (const Entry& entry : prefabs)
                bounds.push_back(entry.bounds);
            const PreviewStage stage = BuildPreviewStage(bounds);
            for (size_t i = 0; i < prefabs.size(); ++i)
            {
                InstanceData instance;
                instance.id = newId();
                instance.prefab = prefabs[i].guid;
                instance.prefabPath = prefabs[i].path;
                instance.position = stage.positions[i];
                scene.instances.push_back(instance);
            }
        }
        else
        {
            // A square field, about one prefab-width apart on average, so 100,000 rocks make a
            // field a few hundred metres across. The same seed every time, so runs compare.
            float spacing = 1.f;
            for (const Entry& entry : prefabs)
                if (!entry.bounds.isempty())
                    spacing = std::max(spacing, 2.f * std::max(entry.bounds.diagonal().x, entry.bounds.diagonal().z));
            const float side = spacing * std::sqrt(float(scatter));
            std::mt19937 random(1);
            std::uniform_real_distribution<float> unit(0.f, 1.f);
            scene.instances.reserve(scatter);
            for (uint32_t i = 0; i < scatter; ++i)
            {
                const Entry& prefab = prefabs[i % prefabs.size()];
                InstanceData instance;
                instance.id = newId();
                instance.prefab = prefab.guid;
                instance.prefabPath = prefab.path;
                const float scale = 0.8f + 0.4f * unit(random);
                const float lift = prefab.bounds.isempty() ? 0.f : -prefab.bounds.m_mins.y * scale;   // stand on the ground
                // Rounded to centimetres and whole degrees: shorter lines in the file, same look.
                instance.position = float3(std::round((unit(random) - 0.5f) * side * 100.f) / 100.f,
                    std::round(lift * 100.f) / 100.f, std::round((unit(random) - 0.5f) * side * 100.f) / 100.f);
                instance.rotation = float3(0.f, std::round(unit(random) * 360.f), 0.f);
                instance.scale = float3(std::round(scale * 100.f) / 100.f);
                scene.instances.push_back(std::move(instance));
            }
        }

        std::filesystem::create_directories(Absolute(scenePath).parent_path(), ec);
        if (!WriteTextFile(Absolute(scenePath), FormatSceneFile(UniqueInstanceIds(scene))))
        {
            error = "couldn't write Assets/" + scenePath;
            return false;
        }
        messages.push_back("Made scene " + scenePath + " with " + std::to_string(scene.instances.size()) + " prefab instances"
            + (prefabs.empty() ? " (no prefabs yet: try --create-prefabs)" : ""));
        return true;
    }
}
