// RayEngine - what to draw from a game project, as plain data: the asset preview row (no scene
// open), or an open scene's prefabs and instances. Imports meshes (or reads them from the cache),
// resolves materials, and lays out the stage. No GPU types, so it is covered by tests; the viewer
// uploads the result.
//
// Also the two project commands that exist until the editor does (step 6): making a prefab for
// every mesh, and making a scene that places every prefab once.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "assets/Humanoid.h"
#include "assets/MaterialResolve.h"
#include "assets/MeshData.h"
#include "TerrainContent.h"
#include "TerrainGrass.h"
#include "TerrainRules.h"
#include "project/AssetDatabase.h"
#include "project/Project.h"
#include "scene/RenderVariants.h"
#include "scene/SceneDocument.h"
#include "scene/Theme.h"

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <unordered_set>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace ray
{
    class TerrainEditStore;
    // The test scenes' cube prefab (a new project's until 2026-11-13; made for a test scene when
    // missing). New projects have no prefabs: their scene is plain objects (scene/StarterObjects).
    inline constexpr const char* kStockCubePrefab = "Prefabs/Cube.prefab";

    // A scene line as Hierarchy > Create makes it: a built-in Group named `name` with a component of
    // `componentType` added at its defaults (the sample scenes' Sun).
    InstanceData PlainObject(const std::string& name, const std::string& componentType);
    // An Empty with a plain object's components (scene/StarterObjects: Settings, Cube, Sphere).
    InstanceData PlainObjectFrom(const PrefabFileData& object);
    // The root prefab entities of the prefabs `document`'s scene names without placing them
    // (SceneDocument::ReferencedPrefabs): with what it places, what a scene loads (RenderVariants).
    std::vector<flecs::entity_t> ReferencedPrefabRoots(const SceneDocument& document);
    // A new scene's sun (Unity's order, degrees): just above the horizon, a sunset (2026-10-16).
    // (1.5 degrees up: decision 0017's +Z front; shining back towards the editor's camera, which starts
    // looking along +Z since 2026-11-03, so the sun is in view.)
    inline constexpr donut::math::float3 kDefaultSunRotation = { 1.5f, 160.f, 0.f };

    // A mesh to upload, with what each of its slots renders with.
    struct ContentItem
    {
        MeshData mesh;
        std::vector<ResolvedMaterial> materials;   // empty = the mesh file's own colours
    };

    // A plain entity to create (preview row entries, the stage's floor and light).
    // What a Water's tiles' material is known by (water W3, decision 0006): its settings live in
    // the component, so this stands in for a material asset's path when they change in place.
    inline std::string WaterMaterialKey(uint64_t entity) { return "#water:" + std::to_string(entity); }
    // The terrain sample's land, 0 to 1 of its Height, at (u, v) across its heightmap (v = 0 at the
    // image's top, the terrain's -Z side): for tests and for picking where to stand (TerrainSample.cpp).
    float TerrainSampleHeight(float u, float v);
    // A Terrain's look (terrain T1): its shader, its settings and its layers, shared by its tiles.
    inline std::string TerrainMaterialKey(uint64_t entity) { return "#terrain:" + std::to_string(entity); }

    struct ContentPlacement
    {
        std::string name;
        uint32_t item = 0;
        donut::math::float3 position = { 0.f, 0.f, 0.f };
        float yaw = 0.f;                // degrees around the up axis (a turned Plane's tiles)
        bool followsCamera = false;     // an Ocean's tile: `position` is from the Ocean's centre (OceanCentre)
        uint64_t owner = 0;             // a water or terrain tile's Water or Terrain entity (a click on the tile selects it)
        int terrainTile = -1;           // a terrain tile's index among its Terrain's (sculpting updates it in place)
    };

    // A terrain's tiles as the engine keeps them (terrain T1, T2): from its height steps (`base`, the
    // heightmaps read once) and its hand edits (its data), kept between uploads; sculpting updates
    // the heights and the tiles it touches in place (ProjectContent::ApplyTerrainEdits).
    struct TerrainTileSet
    {
        uint64_t stepsKey = 0;          // TerrainGeometryKey
        std::string data;               // its data file's name ("" none)
        uint64_t revision = 0;          // the edits' revision the tiles show
        TerrainShape shape;
        std::shared_ptr<const std::vector<float>> base;   // the steps' heights, shared by sets of the same steps
        std::vector<float> heights;     // base + sculpting
        std::vector<TerrainTile> tiles;
        std::vector<std::string> warnings;
        uint64_t used = 0;              // the collect that last used it (sets in use are never dropped)
    };

    // A Terrain's layer rules as the engine works them out (terrain T4, decision 0008): one per
    // drawn layer, the images they read kept alive with them.
    struct TerrainRuleSet
    {
        std::vector<LayerRule> layers;
        std::vector<std::string> layerIds;  // each layer's list entry `id` (its painting is kept by it: T4b)
        std::vector<std::shared_ptr<const HeightImage>> images;
        int resolution = 512;           // the weights' texels a side (the Terrain's Splat Resolution)
        float reach = 0.f;              // metres the largest curvature filter reaches
    };

    struct Content
    {
        std::vector<ContentItem> items;
        std::vector<ContentPlacement> placements;
        std::vector<int32_t> variantItems;   // scene: the item of each RenderVariants entry (-1: none)
        donut::math::box3 bounds = donut::math::box3::empty();   // what the camera should frame
        // Each drawn Terrain's tiles: which TerrainTileSet they were made from (terrain T2: the
        // viewer updates them in place as it's sculpted), by Terrain entity.
        struct TerrainSource
        {
            uint64_t stepsKey = 0;
            std::string data;
        };
        std::map<uint64_t, TerrainSource> terrains;
        // Each drawn Terrain's grass types' meshes (terrain T7, decision 0009), in its `grass` list's
        // order: the items to place for each clump, where they sit from the clump. A type without a
        // prefab (or whose prefab has no drawn mesh) has none. The viewer places them itself.
        struct GrassPart
        {
            uint32_t item = 0;
            Transform local;
        };
        struct GrassMeshes
        {
            std::string id;
            std::vector<GrassPart> parts;
        };
        std::map<uint64_t, std::vector<GrassMeshes>> grass;
        std::map<uint64_t, std::vector<GrassMeshes>> trees;   // (T6b: its `trees` list, as grass)
        // Particles P4: each Particle Emitter with a Prefab: the item its solid particles are copies of
        // (the prefab's first drawn mesh, with its materials), by emitter entity. The viewer gives the
        // ones whose shader is `solid` slots in the GPU scene.
        std::map<uint64_t, uint32_t> particleMeshes;
        // Animation A2: the skeletons of the skinned meshes drawn, by mesh asset (the Animator poses
        // them; a still one's for its sockets, A4); and every skinned mesh drawn (A3: the Inspector's Animated).
        std::unordered_map<Guid, std::vector<Bone>> skeletons;
        // Their blend shapes' names, by mesh asset (only meshes with any).
        std::unordered_map<Guid, std::vector<std::string>> shapes;
        // Animation A5: their body parts (guessed from the bones' names, then the sidecar's choices).
        std::unordered_map<Guid, HumanoidMap> humanoids;
        std::unordered_set<Guid> skinnedMeshes;
        // Every mesh, material and texture asset drawn (Assets-relative paths): an asset deleted or
        // changed that isn't among them doesn't rebuild the view (2026-10-27: deleting assets
        // in the Explorer held the editor while everything was uploaded again).
        // (The meshes' paths; the viewer adds the materials' and textures' from the items.)
        std::unordered_set<std::string> sources;
    };

    class ProjectContent
    {
    public:
        ProjectContent(const Project& project, AssetDatabase& assets) : m_project(project), m_assets(assets) {}

        // An empty scene file (Explorer > Create > Scene, and a new project's SampleScene):
        // "<name>.scene" in `folder` (Assets-relative, made if missing), numbered when taken.
        bool CreateEmptyScene(const std::string& folder, const std::string& name, std::string& scenePath, std::string& error);

        // A new project's starting content (2026-10-12; named by the convention, 2026-10-16): Models/SM_Cube.fbx (a 1 m cube,
        // pivot at the bottom), Materials/M_Standard.material (the standard material's defaults),
        // the material applied to the cube (its sidecar's slot assignment), the cube's prefab
        // (Prefabs/Cube.prefab, named Cube after its file) and
        // Scenes/SampleScene.scene with
        // one cube at the origin. Returns the scene's path. Leaves existing files alone.
        bool CreateStarterContent(std::string& scenePath, std::string& error);

        // The fog test scenes (the fog spike, --create-fog-sample): Scenes/FogTest.scene, a closed
        // room built from the starter cube (scaled walls, floor, ceiling, a doorway), an emissive
        // panel outside the doorway shining in, and a Height Fog; and Scenes/FogTorches.scene, the
        // same with 30 small torches along the walls (many small lights, step F4b). Needs a new
        // project's cube; makes whichever scene is missing and leaves existing files alone
        // (refuses if both exist). Returns the first scene it made.
        bool CreateFogSample(std::string& scenePath, std::string& error);

        // The glass test scene (master shaders S5a, --create-glass-sample): Scenes/GlassTest.scene,
        // Transparent materials in front of a red, white and blue striped wall under a light panel:
        // a clear, a frosted and a diamond sphere, a green glass block, a block of water with a red
        // cube in it, and two window panes (solid glass 2 cm thick, and a Thin single sheet). Adds
        // Models/SM_Sphere.fbx and SM_Quad.fbx; its materials and prefabs go in GlassTest
        // folders. Needs a new project's cube; refuses if the scene exists. Returns its path.
        bool CreateGlassSample(std::string& scenePath, std::string& error);

        // The wind test scene (Deform D1, --create-wind-sample): Scenes/WindTest.scene, a 40 by 40
        // field of tall stalks (the cube) whose material's shader, a project shader
        // (Shaders/WindTest/LeanTest.surface.hlsl), has a Lean function, with a Wind of its own and
        // the project's Settings and Sun. Needs a new project's cube; refuses if the scene exists.
        bool CreateWindSample(std::string& scenePath, std::string& error);

        // The deform test scene (Deform D2, --create-deform-sample): Scenes/DeformTest.scene, a 30 by
        // 30 field of grass clumps (Models/SM_Grass.fbx) whose material's shader, a project shader
        // (Shaders/DeformTest/BendTest.surface.hlsl), leans them and bends their blades in the wind,
        // with the project's Settings and Sun (or its own). Needs a new project's cube (it is a
        // project made by the engine); refuses if the scene exists.
        bool CreateDeformSample(std::string& scenePath, std::string& error);

        // The wave test scene (Deform D5, --create-wave-sample): Scenes/WaveTest.scene, 3 by 3 water
        // tiles (Models/SM_WaterTile.fbx, 8 m) each turned its own way, whose material is Per
        // Instance on a project shader of summed Gerstner waves (Shaders/WaveTest/WaveTest.surface.hlsl),
        // with a few pillars and the project's Settings and Sun (or its own). Needs a project the
        // engine made; refuses if the scene exists.
        bool CreateWaveSample(std::string& scenePath, std::string& error);

        // The field test scene (Deform D6, --create-field-sample, for measuring): Scenes/FieldTest.scene,
        // a 60 by 60 m field of kFieldSide squared grass clumps (SM_Grass) on the library's Grass
        // (the project's M_Grass, or a material of its own), and 4 by 4 Per Instance water tiles
        // (the wave test's), with the project's Settings and Sun (or its own). Needs a project the
        // engine made; refuses if the scene exists.
        static constexpr int kFieldSide = 200;
        bool CreateFieldSample(std::string& scenePath, std::string& error);
        // Bounce light's test scene (performance P6): a closed room lit by the sun through one window.
        bool CreateBounceSample(std::string& scenePath, std::string& error);
        // Physics' test scene (PH1, --create-physics-sample): a floor, a pyramid of crates, a wall of
        // them, balls dropped from above, a heavy one rolling down a ramp into the wall. All
        // Colliders and Rigidbodies, on the stock cube and the sample sphere; Play makes it move.
        bool CreatePhysicsSample(std::string& scenePath, std::string& error);

        // The water test scene (water plan W1, --create-water-sample): Scenes/WaterTest.scene, 3 by 3
        // tiles (SM_WaterTile) on the library's Water (the project's M_Water, or a material of its
        // own) over a sand floor sloping from a beach to about 3 m deep, with rocks, the project's
        // Settings and Sun (or its own). Needs a project the engine made; refuses if the scene exists.
        bool CreateWaterSample(std::string& scenePath, std::string& error);

        // The ocean test scene (water W3, --create-ocean-sample): Scenes/OceanTest.scene, a Water in
        // Ocean mode at height 0 (the project's M_Water, or the sample's own), rocks in it, and an
        // island with a walled pond (a Water in Plane mode, 5 m), the project's Settings and Sun (or
        // its own). Needs a project the engine made; refuses if the scene exists.
        bool CreateOceanSample(std::string& scenePath, std::string& error);

        // The beach test scene (water realism R1, --create-beach-sample; docs/research/water-realism.md):
        // Scenes/BeachTest.scene, a Water in Ocean mode on the Water shader at height 0 off a sand beach
        // sloping from 1.5 m above the water to 7 m below it over 160 m (the shore near the origin, the
        // sea towards +Z), rocks in the surf, the project's Settings and an afternoon Sun (or its own).
        // Needs a project the engine made; refuses if the scene exists.
        bool CreateBeachSample(std::string& scenePath, std::string& error);

        // The terrain test scene (terrain T1, --create-terrain-sample, TerrainSample.cpp):
        // Scenes/TerrainTest.scene, a 1 km Terrain centred on the origin from a heightmap the engine
        // makes (hills, a valley, mountains), with four layers (grass, dirt, rock, snow) whose
        // textures and weight maps it makes too (Textures/TerrainTest), and the project's Settings
        // and Sun (or its own). Needs a project the engine made; refuses if the scene exists.
        bool CreateTerrainSample(std::string& scenePath, std::string& error);

        // The scene to open when the project opens without --open: `lastOpened` (remembered in
        // UserSettings) if it still exists, else the first scene in the project, else a new
        // Scenes/SampleScene.scene. "" only if even that can't be written. (There is no asset
        // preview any more: a project always has a scene open, as in Unity.)
        std::string StartupScene(const std::string& lastOpened);

        // An open scene: LoadScene, then CollectRenderMeshes. Fails (with `error`) only if the
        // scene file itself can't be used.
        bool CollectScene(const std::string& scenePath, SceneWorld& world, SceneDocument& document, RenderVariants& variants,
            Content& content, std::string& error, const SceneFileData* edited = nullptr);

        // Every prefab asset into `document`, then the scene file at `scenePath` (Assets-relative).
        // With `edited`, that scene data instead of the file: the editor's unsaved version, kept
        // through a reload from scratch (a prefab was deleted).
        bool LoadScene(const std::string& scenePath, SceneDocument& document, std::string& error,
            const SceneFileData* edited = nullptr);

        // Ctrl+S: writes the document's scene to its file. `written` is the exact text, so the
        // viewer can recognise its own write when the file watcher reports the change.
        bool SaveScene(const std::string& scenePath, const SceneDocument& document, std::string& written, std::string& error);
        // The fingerprint used to recognise a scene file's text (the engine's own save, or the
        // version it loaded) when the file watcher says the file changed.
        [[nodiscard]] static size_t SceneTextHash(const std::string& text);

        // Reads every prefab file again and updates the prefabs in place: instances follow without
        // being recreated. Returns how many prefabs were read.
        size_t ReloadPrefabs(SceneDocument& document);

        // What the scene's instances need drawn: one mesh per render variant (with the mesh's
        // current file, materials and textures), plus the stage around them.
        void CollectRenderMeshes(SceneWorld& world, RenderVariants& variants, Content& content);
        // The water the scene's Water components make (water W3): tile meshes as items, and where
        // they go as placements (an Ocean's follow the camera). Part of CollectRenderMeshes.
        void CollectWater(SceneWorld& world, Content& content);
        // The Ocean's rings' detail its tiles are made at (OceanRingQuads: OCEAN_DETAIL_HIGH, MEDIUM or
        // LOW; View > Debug > Ocean Detail).
        uint32_t oceanDetail = 2;   // (Low by default: Viewer sets it)
        // The terrain the scene's Terrain components make (terrain T1): one item per tile, placed
        // from the Terrain's position. Part of CollectRenderMeshes. The tiles are kept between
        // calls while their heights' inputs stay the same (TerrainGeometryKey).
        void CollectTerrain(SceneWorld& world, Content& content);
        // Water and Terrain switched off are made all the same, their tiles hidden (Viewer: shown or
        // hidden, moved up and down, without making the scene again; 2026-11-04). Whether one
        // is drawn now (on, there, in this stage, active).
        [[nodiscard]] static bool Drawn(const SceneWorld& world, flecs::entity entity, bool enabled, bool present);
        // The Ocean that's made (only one is): the first drawn one, by entity number, else the first
        // of them all (made, hidden). 0: none.
        [[nodiscard]] static flecs::entity_t ChosenOcean(SceneWorld& world);
        // Particles P4: each Particle Emitter's Prefab's mesh into `content` (particleMeshes).
        void CollectParticleMeshes(SceneWorld& world, Content& content);
        // Decals D1: each different material the scene's Decals use gets an item of its own, a tiny
        // mesh nothing places, so the material is uploaded with a property block as a mesh's is (its
        // textures loaded, its edits shown in place). The renderer finds the block by the material's path.
        void CollectDecalMaterials(SceneWorld& world, Content& content);
        // What a Terrain's tiles depend on: its size, resolution and height steps, and each
        // heightmap file's size and modification time (a re-export changes it). Not its place
        // (tiles are placed from it), its look, nor its hand edits (TerrainTileSet).
        // `settling` (optional): set when one of its heightmaps was written in the last half second
        // (it may still be being written: wait before reading it).
        [[nodiscard]] uint64_t TerrainGeometryKey(const Terrain& terrain, bool* settling = nullptr) const;
        // Where the open scene keeps its terrains' data files (TerrainDataFolder of the scene file):
        // set before CollectRenderMeshes.
        void SetScenePath(const std::string& scenePath) { m_terrainDataFolder = TerrainDataFolderOf(scenePath); }
        // The document whose prefabs a terrain's grass types name (decision 0009): set before
        // CollectRenderMeshes (CollectScene sets it); without one, grass isn't drawn.
        void SetDocument(const SceneDocument* document) { m_document = document; }
        [[nodiscard]] std::filesystem::path TerrainDataFolderOf(const std::string& scenePath) const;
        // A terrain's tiles: kept, or made from its steps and its edits (read from the scene's data
        // folder the first time). `name` names it in warnings.
        TerrainTileSet& TerrainTiles(const Terrain& terrain, const std::string& name);
        // The kept tiles of a terrain's steps and data, if any.
        static TerrainTileSet* FindTerrainTiles(uint64_t stepsKey, const std::string& data);
        // Sculpting changed samples x0..x1, z0..z1 (exclusive) of the set's data: its heights and
        // the tiles there brought up to date. Returns the tiles changed.
        static std::vector<int> ApplyTerrainEdits(TerrainTileSet& set, int x0, int z0, int x1, int z1, const TerrainEditStore& store);
        static void ClearTerrainTiles();
        // A Terrain's layer rules (its Weight Maps and Rules), the images they read decoded once and
        // kept while unchanged on disk. Warnings name what's missing or unknown.
        [[nodiscard]] TerrainRuleSet TerrainRules(const Terrain& terrain, const std::string& name);
        // What its rules depend on (the layers' Weight Maps, Rules and ids, Splat Resolution, the images'
        // files); `settling` as TerrainGeometryKey's.
        [[nodiscard]] uint64_t TerrainRulesKey(const Terrain& terrain, bool* settling = nullptr) const;
        // A Terrain's grass types, ready to place (decision 0009), in its `grass` list's order.
        // `layer(id)`: how much of that layer shows (null: gone). Images are kept in `images`.
        // `list`: the Terrain's `grass` or `trees` (T6b: trees are placed the same way); `what` names
        // an entry in warnings ("grass", "tree").
        [[nodiscard]] std::vector<GrassKind> TerrainGrassKinds(const Json::Value& list, const char* what, const std::string& name,
            const std::function<const HeightImage*(const std::string& layerId)>& layer,
            std::vector<std::shared_ptr<const HeightImage>>& images);
        // Keeps the sets these (height steps key, data) pairs name, and a few others; drops the rest
        // (terrain T3: a drag on a step's setting makes a set a frame).
        static void KeepTerrainTiles(const std::vector<std::pair<uint64_t, std::string>>& inUse);
        // A copy of `from` (its heights shared, its tiles copied) for data `to`: a terrain just given
        // its own data (copy on write) shows what it showed, and its old tiles stay for the old data.
        static TerrainTileSet* CopyTerrainTiles(const TerrainTileSet& from, const std::string& to);
        // A Terrain's look as its shader's settings: its own (shader.*) and its layers' (decision
        // 0007), by property name.
        [[nodiscard]] static Json::Value TerrainLook(const Terrain& terrain, int* droppedLayers = nullptr);

        // Makes `<mesh name>.prefab` next to every mesh that no prefab uses yet. Returns the new
        // prefabs' paths. Their sidecars are written too, so they can be placed right away.
        std::vector<std::string> CreatePrefabs();

        // Makes a prefab for one mesh (Explorer > Create Prefab), next to it: "<mesh name>.prefab",
        // or "<mesh name> 2.prefab" and so on when that's taken. Its sidecar is written too.
        bool CreatePrefabFor(const std::string& meshPath, std::string& prefabPath, std::string& error);
        // A new prefab file "<name>.prefab" in `folder` (Assets-relative; numbered when taken, the
        // name made safe for Windows), with its sidecar. The root takes the file's name (a prefab's
        // name is its file's). Returns the path and GUID; `data` gets the root's final name.
        bool CreatePrefabFile(const std::string& folder, const std::string& name, PrefabFileData& data, std::string& prefabPath,
            Guid& guid, std::string& error);

        // Prefab edit mode deleting something of `prefab`: how many changes in the project's scene
        // files (all but `skipScene`, the open one, counted live) and other prefabs' files point at
        // it; `files` gets how many files hold any. `document` knows where prefabs nest each other.
        size_t CountDeletedReferences(const SceneDocument& document, const Guid& prefab, const PrefabDeletion& deletion,
            const std::string& skipScene, size_t& files);

        // Explorer > Create > Material: "<name>.material" in `folder` (Assets-relative; numbered when
        // taken) with the standard material's defaults (or `material`'s values: an agent's), and its sidecar.
        bool CreateMaterialFile(const std::string& folder, const std::string& name, std::string& materialPath, Guid& guid,
            std::string& error, const MaterialAsset& material = MaterialAsset());

        // Explorer > Create > Theme: "<name>.theme" in `folder` (numbered when taken) holding `theme`, and its
        // sidecar (game UI U4b, scene/Theme.h).
        bool CreateThemeFile(const std::string& folder, const std::string& name, const ThemeData& theme, std::string& themePath,
            Guid& guid, std::string& error);

        // Explorer > Create > Shader and Engine Shaders > Copy to Assets: "<name>.surface.hlsl" in
        // `folder` (numbered when taken) holding `text`, and its sidecar (the shader's id).
        bool CreateShaderFile(const std::string& folder, const std::string& name, const std::string& text, std::string& shaderPath,
            Guid& guid, std::string& error);

        // A mesh asset as imported (from the cache when current), for the Inspector: null (with a
        // warning) if it can't be read. `assignments` gets its sidecar's material assignments.
        const MeshData* Mesh(const Guid& mesh, MetaMaterials* assignments = nullptr);

        // Animation A2: a clip by its GUID: the mesh file it's in (its GUID and Assets-relative path)
        // and its name there, from the mesh files' sidecars (which list their clips' GUIDs once the
        // file is imported). Nothing if no sidecar lists it.
        struct ClipLocation
        {
            Guid file;
            std::string path;
            std::string name;
        };
        std::optional<ClipLocation> FindClip(const Guid& clip);
        // Every clip the project's mesh files have, for the Inspector's picker, sorted by file. A file
        // whose sidecar lists none is looked into when its import is cached or the file is small (16 MB
        // or less, as files of animations are), which lists its clips; a large file never imported is
        // left out until it is (selecting it in the Explorer imports it).
        struct ClipChoice
        {
            Guid guid;
            std::string name;           // the clip's
            std::string path;           // its file's
            float seconds = 0.f;        // its length (0: not known without importing)
        };
        // `lookInto` false: only the clips sidecars list already (a built game's, whose sidecars were
        // filled when it was packed).
        std::vector<ClipChoice> ClipChoices(bool lookInto = true);
        // A mesh file's clips (name and GUID) in the file's order, importing it if need be (which
        // lists them in its sidecar).
        std::vector<std::pair<std::string, Guid>> ClipsOf(const Guid& mesh);
        // Animation A3: a held pose (CollectRenderMeshes' key: "<clip GUID>|<moment>|<loop>") on a
        // skeleton: each bone's place in the mesh's space. False (with a warning) if its clip can't be found.
        bool HeldPoseOf(const std::string& key, const std::vector<Bone>& bones, std::vector<donut::math::affine3>& boneToMesh,
            const HumanoidMap* humanoid = nullptr);
        // Animation A5: a mesh file's body parts (guessed from its bones' names, then its sidecar's
        // choices) and the choices themselves. A choice naming a bone the file hasn't is warned about.
        HumanoidMap HumanoidOf(const Guid& mesh, MetaHumanoid* choices = nullptr);
        // Decision 0017 (objects face +Z): every Camera, Directional Light and Spot Light in the
        // project's prefab and scene files turned half round about its own up, so it looks and shines
        // where it did (FrontFix.h); the files written back. `turned`: "<file>: <object>" for each.
        // False (nothing written) if a file couldn't be read or written.
        bool TurnToFrontPlusZ(std::vector<std::string>& turned, std::string& error);
        // Animation A6b: a mesh file's clips' events (its sidecar's).
        MetaEvents EventsOf(const Guid& mesh);

        // Gives a prefab's root entity the prefab file's name, as Unity keeps them equal (after
        // the Explorer renames or duplicates it). The engine takes the name from the file's name
        // anyway (SceneDocument::SetPrefab); this keeps the file's text saying the same.
        bool NamePrefabAfterFile(const std::string& prefabPath, std::string& error);

        // Makes a scene placing every prefab once, in a row; or, with `scatter` > 0, that many
        // instances of the prefabs (picked in turn) at random spots on the ground, each turned
        // and sized a little differently. Refuses an existing file.
        bool CreateScene(const std::string& scenePath, std::string& error, uint32_t scatter = 0);

        // A fingerprint of the scene file LoadScene last read (0: none read), so a later change
        // report can be checked against it (see SceneTextHash).
        size_t sceneFileHash = 0;

        // A prefab file, read (a warning names it if it can't be).
        bool ReadPrefab(const std::string& path, PrefabFileData& prefab);

        // Messages from the last call: things to fix, and things that happened.
        std::vector<std::string> warnings;
        std::vector<std::string> messages;

    private:
        struct LoadedMesh
        {
            bool ok = false;
            MeshData mesh;
            MetaMaterials assignments;   // from the mesh's sidecar
            MetaClips clips;             // its clips' GUIDs (the sidecar's; animation A1)
            MetaHumanoid humanoid;       // its body parts picked by hand (the sidecar's; animation A5)
            MetaEvents events;           // its clips' events (the sidecar's; animation A6b)
        };

        const LoadedMesh& LoadMesh(const Guid& guid);
        // Files from before decision 0006: a Sky's or Water's `material` (in its own fields, an
        // instance's overrides or its added components) becomes that material's shader and
        // settings, as `shader` and `shader.<Property>` fields. Written so when next saved.
        // True when something was upgraded (the file is then written back in the new form, so it
        // no longer leans on the material it named).
        bool UpgradeShaderHolders(PrefabFileData& prefab, const std::string& where);
        bool UpgradeShaderHolders(SceneFileData& scene, const std::string& where);
        bool UpgradeShaderFields(const std::string& type, Json::Value& fields, const std::string& where);
        bool UpgradeShaderEdits(std::map<std::string, Json::Value>& overrides, std::map<std::string, Json::Value>& added,
            const std::string& where);
        bool WritePrefabFor(const std::string& meshPath, const Guid& mesh, const std::string& prefabPath, std::string& error);
        // The test scenes' cube mesh (the engine's) and cube prefab (Prefabs/Cube.prefab, if made).
        const AssetRecord* StockCubeMesh() const;
        const AssetRecord* StockCubePrefab() const;
        // The test scenes' cube prefab: the project's own, else Prefabs/Cube.prefab made from the engine's cube.
        const AssetRecord* EnsureStockCubePrefab(std::string& error);
        // The wave test's water tile and pillar prefabs (Prefabs/WaveTest), with their mesh, shader and
        // materials, made where missing (their paths go into `made`); kept where they exist.
        bool EnsureWaveAssets(std::vector<std::string>& made, Guid& tile, Guid& pillar, std::string& error);
        // A test scene's light and air (the wind, deform and other samples): Settings and a Sun, plain
        // objects as a new project's scene has them.
        bool AddSampleSettings(SceneFileData& scene, const std::string& folder, std::vector<std::string>& made, std::string& error);
        const std::unordered_map<Guid, MaterialAsset>& Materials();
        std::vector<std::pair<std::string, Guid>> AssetsOfType(AssetType type) const;
        std::filesystem::path Absolute(const std::string& path) const { return m_project.AssetsFolder() / FromUtf8(path); }

        const Project& m_project;
        AssetDatabase& m_assets;
        std::filesystem::path m_terrainDataFolder;
        const SceneDocument* m_document = nullptr;
        // A rule's image (a Map filter's, a T1 Weight Map), decoded once and kept while unchanged on
        // disk; null (with a warning naming `name`) when missing or unreadable.
        const HeightImage* RuleImage(const std::string& guid, const std::string& name, std::vector<std::shared_ptr<const HeightImage>>& keep);
        // Terrain T7: a Terrain's grass prefabs' meshes into `content`.
        void CollectGrass(const Json::Value& list, const char* what, uint64_t entity, const std::string& name,
            std::map<uint64_t, std::vector<Content::GrassMeshes>>& out, Content& content);
        std::unordered_map<Guid, LoadedMesh> m_meshes;
        std::unordered_map<Guid, MaterialAsset> m_materials;
        bool m_materialsLoaded = false;
        uint32_t m_fromCache = 0;
        uint32_t m_imported = 0;
    };
}
