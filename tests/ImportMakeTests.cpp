// RayEngine - the Import Assistant's last step (ImportMake.h): a messy pack in, the layout, its
// source, materials and prefabs out.

#include <doctest/doctest.h>
#include "ImportMake.h"
#include "ImportShowroom.h"
#include "assets/MaterialAsset.h"
#include "assets/SurfaceShaders.h"
#include "project/AssetMeta.h"
#include "scene/SceneFiles.h"

#include <json/json.h>

#include <filesystem>

using namespace ray;
using namespace donut::math;
namespace fs = std::filesystem;

namespace
{
    struct TempAssets
    {
        fs::path root, bin;
        TempAssets()
        {
            root = fs::temp_directory_path() / ("rayengine-import-" + Guid::Generate().ToString());
            bin = root.parent_path() / (root.filename().string() + "-bin");
            fs::create_directories(root);
            fs::create_directories(bin);
        }
        ~TempAssets()
        {
            std::error_code ec;
            fs::remove_all(root, ec);
            fs::remove_all(bin, ec);
        }
        void File(const std::string& relative, bool sidecar = true)
        {
            const fs::path file = root / relative;
            fs::create_directories(file.parent_path());
            WriteTextFile(file, "x");
            std::string error;
            if (sidecar)
                WriteMetaGuid(MetaPathFor(file), Guid::Generate(), error);
        }
        bool Exists(const std::string& relative) const { return fs::exists(root / relative); }
    };
}

TEST_CASE("Import make: what each file is, the pack's folder, and the layout")
{
    CHECK(ImportFileKindOf("a/SM_Rock.FBX") == ImportFileKind::Mesh);
    CHECK(ImportFileKindOf("T_Rock_N.png") == ImportFileKind::Texture);
    CHECK(ImportFileKindOf("Theme.mp3") == ImportFileKind::Sound);
    CHECK(ImportFileKindOf("License.txt") == ImportFileKind::License);
    CHECK(ImportFileKindOf("README") == ImportFileKind::License);
    CHECK(ImportFileKindOf("Column_01.mat") == ImportFileKind::Other);
    CHECK(ImportFileKindOf("Scene.bin") == ImportFileKind::MeshBuffer);
    CHECK(std::string(LayoutFolderOf(ImportFileKind::MeshBuffer)) == "Meshes");

    AssetSource source;
    source.assetName = "Ruins Kit";
    source.author = "Moss & Stone";
    CHECK(PackFolderFor(source) == "Packages/Ruins Kit - Moss & Stone");
    source.author = "A/B: C";
    CHECK(PackFolderFor(source) == "Packages/Ruins Kit - A-B- C");

    const std::string pack = "Packages/Ruins Kit - Moss & Stone";
    const auto layout = PlanLayout(pack, {
        pack + "/Ruins Kit/Assets/Art/Models/SM_Column_01.fbx",
        pack + "/Ruins Kit/Assets/Art/Tex/T_Column_01_BaseColor.png",
        pack + "/Ruins Kit/Other Textures/T_Column_01_BaseColor.png",   // a second of the same name
        pack + "/Ruins Kit/License.txt",
        pack + "/Ruins Kit/Unity/Column_01.mat",
        pack + "/Meshes/SM_Arch_01.fbx",                                // already in place
    });
    CHECK(layout.at(pack + "/Ruins Kit/Assets/Art/Models/SM_Column_01.fbx") == pack + "/Meshes/SM_Column_01.fbx");
    CHECK(layout.at(pack + "/Ruins Kit/Assets/Art/Tex/T_Column_01_BaseColor.png") == pack + "/Textures/T_Column_01_BaseColor.png");
    CHECK(layout.at(pack + "/Ruins Kit/Other Textures/T_Column_01_BaseColor.png") == pack + "/Textures/T_Column_01_BaseColor 2.png");
    CHECK(layout.at(pack + "/Ruins Kit/License.txt") == pack + "/License.txt");
    CHECK(layout.at(pack + "/Ruins Kit/Unity/Column_01.mat") == pack + "/Other/Column_01.mat");
    CHECK(layout.at(pack + "/Meshes/SM_Arch_01.fbx") == pack + "/Meshes/SM_Arch_01.fbx");
}

TEST_CASE("Import make: a pack made into its layout, source, materials and prefabs")
{
    TempAssets assets;
    const std::string pack = "Packages/Ruins Kit - Moss & Stone";
    const std::string in = pack + "/Ruins Kit/Assets";
    assets.File(in + "/Models/SM_Column_01.fbx");
    assets.File(in + "/Tex/T_Column_01_BaseColor.png", false);   // no sidecar yet: one is made, kept
    assets.File(in + "/Tex/T_Column_01_ORM.png");
    assets.File(in + "/Tex/T_Column_01_AO.png");
    assets.File(in + "/License.txt");
    assets.File(in + "/Unity/Column_01.prefab.meta.bak");
    Guid meshGuid;
    std::string error;
    ReadMetaGuid(MetaPathFor(assets.root / (in + "/Models/SM_Column_01.fbx")), meshGuid, error);

    ImportPlan plan;
    plan.pack = pack;
    plan.source.assetName = "Ruins Kit";
    plan.source.author = "Moss & Stone";
    plan.source.license = "Store license";
    plan.source.generativeAi = GenerativeAi::No;
    plan.files = { in + "/Models/SM_Column_01.fbx", in + "/Tex/T_Column_01_BaseColor.png", in + "/Tex/T_Column_01_ORM.png",
        in + "/Tex/T_Column_01_AO.png", in + "/License.txt", in + "/Unity/Column_01.prefab.meta.bak" };
    plan.recycle = { in + "/Tex/T_Column_01_AO.png" };
    MaterialPlan material;
    material.name = "M_Column_01";
    material.shader = kStandardShader;
    material.slots = { { "BaseColorMap", in + "/Tex/T_Column_01_BaseColor.png", 0, false },
        { "RoughnessMap", in + "/Tex/T_Column_01_ORM.png", 1, false }, { "MetallicMap", in + "/Tex/T_Column_01_ORM.png", 2, false } };
    plan.materials = { material };
    PrefabPlan prefab;
    prefab.name = "Prop_Column_01";
    prefab.mesh = in + "/Models/SM_Column_01.fbx";
    prefab.slots = { { "MI_Column_01", "M_Column_01" } };
    prefab.collider = ColliderGuess::Box;
    prefab.pivotBottomCentre = true;
    prefab.bounds = box3(float3(-0.3f, -2.f, -0.3f), float3(0.3f, 2.f, 0.3f));
    plan.prefabs = { prefab };

    const ImportResult result = MakeImport(assets.root, plan, [&](const std::vector<fs::path>& files) {
        std::error_code ec;
        for (const fs::path& file : files)
            fs::rename(file, assets.bin / file.filename(), ec);
        return !ec;
    });
    for (const std::string& problem : result.problems)
        MESSAGE(problem);
    CHECK(result.problems.empty());

    // Tidied to the bin; the rest in the layout, the old folders gone.
    CHECK(fs::exists(assets.bin / "T_Column_01_AO.png"));
    CHECK(assets.Exists(pack + "/Meshes/SM_Column_01.fbx"));
    CHECK(assets.Exists(pack + "/Textures/T_Column_01_BaseColor.png"));
    CHECK(assets.Exists(pack + "/Textures/T_Column_01_BaseColor.png.meta"));
    CHECK(assets.Exists(pack + "/License.txt"));
    CHECK(assets.Exists(pack + "/Other/Column_01.prefab.meta.bak"));
    CHECK_FALSE(assets.Exists(pack + "/Ruins Kit"));
    // The mesh kept its GUID.
    Guid moved;
    ReadMetaGuid(MetaPathFor(assets.root / (pack + "/Meshes/SM_Column_01.fbx")), moved, error);
    CHECK(moved == meshGuid);

    // Its source.
    AssetSource source;
    REQUIRE(FindAssetSource(assets.root, assets.root / (pack + "/Meshes/SM_Column_01.fbx"), source));   // (in each file's sidecar)
    CHECK(source.author == "Moss & Stone");
    CHECK_FALSE(assets.Exists(pack + "/Source.json"));
    CHECK(source.generativeAi == GenerativeAi::No);

    // The material: the textures by GUID, the ORM's channels.
    MaterialAsset made;
    REQUIRE(ReadMaterialFile(assets.root / (pack + "/Materials/M_Column_01.material"), made, error));
    CHECK(made.shader == kStandardShader);
    REQUIRE(made.values.count("RoughnessMap"));
    CHECK(made.values.at("RoughnessMap").channel == 1);
    CHECK(made.values.at("MetallicMap").channel == 2);
    Guid baseColor;
    ReadMetaGuid(MetaPathFor(assets.root / (pack + "/Textures/T_Column_01_BaseColor.png")), baseColor, error);
    CHECK(made.values.at("BaseColorMap").texture == baseColor);

    // The mesh's sidecar: its slot's material, and Pivot.
    MetaMaterials slots;
    REQUIRE(ReadMetaMaterials(MetaPathFor(assets.root / (pack + "/Meshes/SM_Column_01.fbx")), slots, error));
    Guid materialGuid;
    ReadMetaGuid(MetaPathFor(assets.root / (pack + "/Materials/M_Column_01.material")), materialGuid, error);
    CHECK(slots.slots.at("MI_Column_01") == materialGuid);
    MeshImportSettings import;
    REQUIRE(ReadMetaMeshImport(MetaPathFor(assets.root / (pack + "/Meshes/SM_Column_01.fbx")), import, error));
    CHECK(import.pivotBottomCentre);

    // The prefab: its mesh, slot and a Box fitting the mesh standing on its new pivot.
    std::string text;
    REQUIRE(ReadTextFile(assets.root / (pack + "/Prefabs/Prop_Column_01.prefab"), text));
    PrefabFileData data;
    REQUIRE(ParsePrefabFile(text, data, error));
    REQUIRE(data.entities.size() == 1);
    CHECK(data.entities[0].name == "Prop_Column_01");
    const ComponentData* collider = nullptr;
    for (const ComponentData& c : data.entities[0].components)
        if (c.id.rfind("Collider#", 0) == 0)
            collider = &c;
    REQUIRE(collider);
    CHECK(collider->fields["shape"].asString() == "Box");
    CHECK(collider->fields["size"][1].asFloat() == doctest::Approx(4.f));
    CHECK(collider->fields["offset"][1].asFloat() == doctest::Approx(2.f));
    CHECK(result.made.size() == 2);
}

TEST_CASE("Import make: Tidy's offers, grouped, ticked or not")
{
    const std::vector<std::string> files = { "P/Unity/Column.prefab", "P/Unity/Column_01.mat", "P/T_Column_AO.png",
        "P/2K/T_Column_BaseColor.png", "P/T_Column_BaseColor.png", "P/Preview.jpg", "P/SM_Column.fbx", "P/License.txt",
        "P/Notes.docx", "P/Leaf_Opacity.png" };
    const std::vector<UnusedTexture> unused = { { "P/T_Column_AO.png", "occlusion: the path tracer works it out itself", false },
        { "P/2K/T_Column_BaseColor.png", "another size of a texture already used", false },
        { "P/Preview.jpg", "its name doesn't say, and it looks coloured", false },
        { "P/Leaf_Opacity.png", "opacity: kept", true } };
    const std::vector<TidyItem> items = TidyItems(files, unused, { "P/T_Column_BaseColor.png" });
    auto find = [&](const std::string& path) -> const TidyItem* {
        for (const TidyItem& i : items)
            if (i.path == path)
                return &i;
        return nullptr;
    };
    REQUIRE(find("P/Unity/Column.prefab"));
    CHECK(find("P/Unity/Column.prefab")->group == TidyGroup::OtherEngines);
    CHECK(find("P/Unity/Column.prefab")->ticked);
    REQUIRE(find("P/Unity/Column_01.mat"));              // read into the guesses, then offered
    CHECK(find("P/Unity/Column_01.mat")->group == TidyGroup::OtherEngines);
    REQUIRE(find("P/T_Column_AO.png"));
    CHECK(find("P/T_Column_AO.png")->group == TidyGroup::NotNeeded);
    CHECK(find("P/2K/T_Column_BaseColor.png")->group == TidyGroup::Duplicates);
    CHECK_FALSE(find("P/T_Column_BaseColor.png"));       // used
    REQUIRE(find("P/Preview.jpg"));
    CHECK(find("P/Preview.jpg")->group == TidyGroup::NotSure);
    CHECK_FALSE(find("P/Preview.jpg")->ticked);
    CHECK_FALSE(find("P/SM_Column.fbx"));
    CHECK_FALSE(find("P/License.txt"));
    CHECK(find("P/Notes.docx")->group == TidyGroup::NotSure);
    CHECK_FALSE(find("P/Leaf_Opacity.png"));             // kept: a kind not read yet
}

TEST_CASE("Import make: the pack's old folders left with only sidecars go to the Recycle Bin")
{
    TempAssets assets;
    const std::string pack = "Packages/Kit - Me";
    assets.File(pack + "/Models/Architecture/Wall.fbx");
    assets.File(pack + "/Models/Items/Cup.fbx");
    // Another engine's folder sidecars, unticked in Tidy (still there), and an empty folder.
    WriteTextFile(assets.root / (pack + "/Models/Architecture/Materials.meta~"), "fileFormatVersion: 2\n");
    WriteTextFile(assets.root / (pack + "/Models/Items.meta"), "fileFormatVersion: 2\n");
    WriteTextFile(assets.root / (pack + "/Models.meta~"), "fileFormatVersion: 2\n");
    fs::create_directories(assets.root / (pack + "/Scenes"));

    ImportPlan plan;
    plan.pack = pack;
    plan.files = { pack + "/Models/Architecture/Wall.fbx", pack + "/Models/Items/Cup.fbx" };
    plan.layout = true;
    size_t calls = 0;
    const ImportResult result = MakeImport(assets.root, plan, [&](const std::vector<fs::path>& files) {
        ++calls;
        std::error_code ec;
        for (const fs::path& file : files)
            fs::rename(file, assets.bin / file.filename(), ec);
        return true;
    });
    CHECK(result.problems.empty());
    CHECK(assets.Exists(pack + "/Meshes/Wall.fbx"));
    CHECK(assets.Exists(pack + "/Meshes/Cup.fbx"));
    CHECK_FALSE(assets.Exists(pack + "/Models"));      // only sidecars were left: recycled, as one folder
    CHECK_FALSE(assets.Exists(pack + "/Models.meta~"));  // with the sidecar beside it
    CHECK_FALSE(assets.Exists(pack + "/Scenes"));      // empty: removed
    CHECK(calls == 1);                                 // one Recycle Bin call for them all
}

TEST_CASE("Import make: drafts, then Cancel puts everything back")
{
    TempAssets assets;
    const std::string pack = "Packages/Kit";
    assets.File(pack + "/Models/Crate.fbx");
    const fs::path meshSidecar = MetaPathFor(assets.root / (pack + "/Models/Crate.fbx"));
    std::string before;
    REQUIRE(ReadTextFile(meshSidecar, before));

    ImportPlan plan;
    plan.pack = pack;
    MaterialPlan wood;
    wood.name = "M_Wood";
    wood.shader = kStandardShader;
    plan.materials.push_back(wood);
    PrefabPlan crate;
    crate.name = "Crate";
    crate.mesh = pack + "/Models/Crate.fbx";
    crate.slots = { { "Material #27", "M_Wood" } };
    crate.collider = ColliderGuess::Box;
    crate.pivotBottomCentre = true;
    crate.bounds = donut::math::box3(donut::math::float3(-0.5f, -0.5f, -0.5f), donut::math::float3(0.5f, 0.5f, 0.5f));
    plan.prefabs.push_back(crate);

    const ImportResult drafts = MakeDrafts(assets.root, plan);
    CHECK(drafts.problems.empty());
    REQUIRE(drafts.drafts.size() == 2);
    CHECK(drafts.drafts[0].kind == DraftKind::Material);
    CHECK(drafts.drafts[1].kind == DraftKind::Prefab);
    CHECK_FALSE(drafts.drafts[1].guid.IsNull());
    CHECK(assets.Exists(pack + "/Materials/M_Wood.material"));
    CHECK(assets.Exists(pack + "/Prefabs/Crate.prefab"));
    CHECK(assets.Exists(pack + "/Models/Crate.fbx"));   // the pack's files stay where they are until Finish
    std::string after;
    REQUIRE(ReadTextFile(meshSidecar, after));
    CHECK(after != before);                              // its slot and Pivot written
    REQUIRE(drafts.sidecarsBefore.size() == 1);

    const std::vector<std::string> problems = CancelImport(assets.root, drafts.made, drafts.sidecarsBefore,
        [&](const std::vector<fs::path>& files) {
            std::error_code ec;
            for (const fs::path& file : files)
                fs::rename(file, assets.bin / file.filename(), ec);
            return true;
        });
    CHECK(problems.empty());
    CHECK_FALSE(assets.Exists(pack + "/Materials/M_Wood.material"));
    CHECK_FALSE(assets.Exists(pack + "/Prefabs/Crate.prefab"));
    CHECK(fs::exists(assets.bin / "Crate.prefab"));
    REQUIRE(ReadTextFile(meshSidecar, after));
    CHECK(after == before);                              // as it was

    // Taken up again after the editor closed half way through: what's gone already is no problem.
    bool asked = false;
    CHECK(CancelImport(assets.root, drafts.made, drafts.sidecarsBefore, [&](const std::vector<fs::path>&) {
        asked = true;
        return false;
    }).empty());
    CHECK_FALSE(asked);
}

TEST_CASE("Import showroom: prefabs in rows on the floor, a sphere for each lone material")
{
    std::vector<ShowroomPrefab> prefabs;
    for (int i = 0; i < 12; ++i)
    {
        ShowroomPrefab p;
        p.prefab = Guid::Generate();
        p.path = "Packages/Kit/Prefabs/P" + std::to_string(i) + ".prefab";
        // Modelled around their middles, 2 m wide: standing on the floor means lifted by half their height.
        p.bounds = donut::math::box3(donut::math::float3(-1.f, -0.5f, -0.5f), donut::math::float3(1.f, 0.5f, 0.5f));
        if (i < 3)
            p.group = "Desk.fbx";   // (a file split into three)
        prefabs.push_back(p);
    }
    const Guid lone = Guid::Generate();
    const Showroom room = BuildShowroom(prefabs, { { lone, "M_Lone" } }, Guid::Generate());

    CHECK(room.instanceOfPrefab.size() == 12);
    REQUIRE(room.instanceOfMaterial.count(lone.ToString()));
    for (const InstanceData& i : room.scene.instances)
        if (i.id == room.instanceOfMaterial.at(lone.ToString()))
            CHECK(i.name == "M_Lone");   // (the sphere named after its material)
    std::map<std::string, const InstanceData*> byId;
    for (const InstanceData& i : room.scene.instances)
        byId[i.id] = &i;
    float minZ = 1e9f, maxZ = -1e9f;
    for (const auto& [guid, id] : room.instanceOfPrefab)
    {
        REQUIRE(byId.count(id));
        CHECK(byId[id]->position.y == doctest::Approx(0.5f));   // standing on the floor
        minZ = std::min(minZ, byId[id]->position.z);
        maxZ = std::max(maxZ, byId[id]->position.z);
    }
    CHECK(maxZ > minZ);   // more than one row: a block, not a line
    // No two in the same row overlap.
    for (const auto& [a, ida] : room.instanceOfPrefab)
        for (const auto& [b, idb] : room.instanceOfPrefab)
            if (a != b && byId[ida]->position.z == byId[idb]->position.z)
                CHECK(std::abs(byId[ida]->position.x - byId[idb]->position.x) >= 2.f);
    // Sorted under Empties (2026-11-22): the spheres under Materials, the prefabs under Prefabs, a split
    // file's under an Empty of its own there; Empties at the origin, so the places are the scene's. The sphere is
    // a Material Preview.
    std::map<std::string, std::string> idOfName;
    for (const InstanceData& i : room.scene.instances)
        if (i.added.empty() && i.overrides.empty())
            idOfName[i.name] = i.id;
    REQUIRE(idOfName.count("Materials"));
    REQUIRE(idOfName.count("Prefabs"));
    REQUIRE(idOfName.count("Desk.fbx"));
    CHECK(byId[idOfName["Desk.fbx"]]->parent == idOfName["Prefabs"]);
    CHECK(byId[room.instanceOfMaterial.at(lone.ToString())]->parent == idOfName["Materials"]);
    CHECK(byId[room.instanceOfMaterial.at(lone.ToString())]->added.begin()->second.isMember("MaterialPreview#0004"));
    size_t inDesk = 0;
    for (size_t i = 0; i < prefabs.size(); ++i)
    {
        const std::string& parent = byId[room.instanceOfPrefab.at(prefabs[i].prefab.ToString())]->parent;
        CHECK(parent == (i < 3 ? idOfName["Desk.fbx"] : idOfName["Prefabs"]));
        inDesk += i < 3 ? 1 : 0;
    }
    CHECK(inDesk == 3);
    for (const InstanceData& i : room.scene.instances)   // (each Empty before what's under it)
        if (!i.parent.empty())
        {
            bool before = false;
            for (const InstanceData& j : room.scene.instances)
            {
                if (j.id == i.parent)
                    before = true;
                if (j.id == i.id)
                    break;
            }
            CHECK(before);
        }
    // The sky, a sun, the floor, and the sphere standing on it.
    bool floor = false, sun = false;
    for (const InstanceData& i : room.scene.instances)
    {
        floor = floor || i.name == "Floor";
        sun = sun || i.name == "Sun";
    }
    CHECK(floor);
    CHECK(sun);
    // Clear air: the fog seen through for a kilometre, not 200 m.
    CHECK(FormatSceneFile(room.scene).find("\"attenuationDistance\" : 1000") != std::string::npos);
    CHECK(byId[room.instanceOfMaterial.at(lone.ToString())]->position.y == doctest::Approx(0.5f));
    // It round-trips through a scene file.
    SceneFileData parsed;
    std::string error;
    CHECK(ParseSceneFile(FormatSceneFile(room.scene), parsed, error));
    CHECK(parsed.instances.size() == room.scene.instances.size());
}

TEST_CASE("Import make: a prefab for one object of a file of several, the file split, the object its GUID")
{
    TempAssets assets;
    const std::string pack = "Packages/Kit";
    assets.File(pack + "/Sheet.fbx");
    ImportPlan plan;
    plan.pack = pack;
    PrefabPlan barrel;
    barrel.name = "Barrel";
    barrel.mesh = pack + "/Sheet.fbx>Barrel";
    barrel.collider = ColliderGuess::None;
    plan.prefabs.push_back(barrel);
    const ImportResult drafts = MakeDrafts(assets.root, plan);
    CHECK(drafts.problems.empty());
    REQUIRE(drafts.drafts.size() == 1);

    const fs::path meta = MetaPathFor(assets.root / (pack + "/Sheet.fbx"));
    MeshImportSettings settings;
    MetaObjects objects;
    std::string error;
    REQUIRE(ReadMetaMeshImport(meta, settings, error));
    CHECK(settings.splitObjects);
    REQUIRE(ReadMetaObjects(meta, objects, error));
    REQUIRE(objects.objects.count("Barrel"));
    std::string prefab;
    REQUIRE(ReadTextFile(assets.root / drafts.drafts[0].path, prefab));
    CHECK(prefab.find(objects.objects["Barrel"].ToString()) != std::string::npos);   // the object, not the file
    CHECK(drafts.sidecarsBefore.size() == 1);                                         // Cancel puts the file's back
}

TEST_CASE("Import make: objects of one file sharing a slot name each keep their own material (the author's desk, 2026-11-21)")
{
    // Model_Desk_01a.fbx: a desk, knobs and legs, every one with the file's one material, "Material"; the desk
    // wood, the knobs metal.
    TempAssets assets;
    const std::string pack = "Packages/Desk";
    assets.File(pack + "/Desk.fbx");
    ImportPlan plan;
    plan.pack = pack;
    MaterialPlan wood, metal;
    wood.name = "M_Wood";
    metal.name = "M_Metal";
    plan.materials = { wood, metal };
    PrefabPlan desk, knob;
    desk.name = "Desk";
    desk.mesh = pack + "/Desk.fbx>Model_Desk_01a";
    desk.slots = { { "Material", "M_Wood" } };
    desk.collider = ColliderGuess::None;
    knob.name = "Knob";
    knob.mesh = pack + "/Desk.fbx>Model_Desk_Knob_01a";
    knob.slots = { { "Material", "M_Metal" } };
    knob.collider = ColliderGuess::None;
    plan.prefabs = { desk, knob };
    const ImportResult drafts = MakeDrafts(assets.root, plan);
    CHECK(drafts.problems.empty());
    std::map<std::string, std::string> prefabText;
    for (const auto& draft : drafts.drafts)
        if (draft.path.size() > 7 && draft.path.substr(draft.path.size() - 7) == ".prefab")
        {
            std::string text;
            REQUIRE(ReadTextFile(assets.root / draft.path, text));
            prefabText[fs::path(draft.path).stem().string()] = text;
        }
    REQUIRE(prefabText.count("Desk"));
    REQUIRE(prefabText.count("Knob"));
    std::map<std::string, std::string> materialGuid;
    for (const auto& draft : drafts.drafts)
        if (draft.path.size() > 9 && draft.path.substr(draft.path.size() - 9) == ".material")
        {
            Guid guid;
            std::string error;
            REQUIRE(ReadMetaGuid(MetaPathFor(assets.root / draft.path), guid, error) == MetaReadResult::Ok);
            materialGuid[fs::path(draft.path).stem().string()] = guid.ToString();
        }
    REQUIRE(materialGuid.size() == 2);
    MESSAGE(prefabText["Desk"]);
    MESSAGE(prefabText["Knob"]);
    CHECK(prefabText["Desk"].find(materialGuid["M_Wood"]) != std::string::npos);
    CHECK(prefabText["Knob"].find(materialGuid["M_Metal"]) != std::string::npos);
    CHECK(prefabText["Knob"].find(materialGuid["M_Wood"]) == std::string::npos);
}

TEST_CASE("Import make: Parts: one prefab, an Empty with a part per object, each its own mesh and material")
{
    TempAssets assets;
    const std::string pack = "Packages/Desk";
    assets.File(pack + "/Desk.fbx");
    ImportPlan plan;
    plan.pack = pack;
    MaterialPlan wood, metal;
    wood.name = "M_Wood";
    metal.name = "M_Metal";
    plan.materials = { wood, metal };
    PrefabPlan desk;
    desk.name = "Desk";
    desk.mesh = pack + "/Desk.fbx";
    desk.collider = ColliderGuess::None;
    PrefabPlan top, knob;
    top.name = "Model_Desk_01a";
    top.mesh = pack + "/Desk.fbx>Model_Desk_01a";
    top.slots = { { "Material 001", "M_Wood" } };
    top.collider = ColliderGuess::Box;
    top.bounds = box3(float3(-1.f, 0.f, -0.5f), float3(1.f, 0.8f, 0.5f));
    knob.name = "Model_Desk_Knob_01a";
    knob.mesh = pack + "/Desk.fbx>Model_Desk_Knob_01a";
    knob.slots = { { "Material 001", "M_Metal" } };
    knob.collider = ColliderGuess::None;
    knob.position = float3(0.6f, 0.7f, 0.4f);   // (its pivot in the file)
    desk.parts = { top, knob };
    plan.prefabs = { desk };
    const ImportResult drafts = MakeDrafts(assets.root, plan);
    CHECK(drafts.problems.empty());
    std::string text;
    for (const auto& draft : drafts.drafts)
        if (draft.kind == DraftKind::Prefab)
            REQUIRE(ReadTextFile(assets.root / draft.path, text));
    PrefabFileData prefab;
    std::string error;
    REQUIRE(ParsePrefabFile(text, prefab, error));
    REQUIRE(prefab.entities.size() == 3);
    CHECK(prefab.entities[0].name == "Desk");
    CHECK(prefab.entities[0].components.empty());   // (the Empty)
    CHECK(prefab.entities[1].parent == prefab.entities[0].id);
    CHECK(prefab.entities[2].parent == prefab.entities[0].id);
    CHECK(prefab.entities[1].name == "Model_Desk_01a");
    CHECK(prefab.entities[2].position.x == doctest::Approx(0.6f));   // (where the file put it)
    CHECK(prefab.entities[2].position.z == doctest::Approx(0.4f));
    // Each part its object's mesh (listed in the file's sidecar, the file split) and its own material.
    MetaObjects objects;
    REQUIRE(ReadMetaObjects(MetaPathFor(assets.root / (pack + "/Desk.fbx")), objects, error));
    REQUIRE(objects.objects.size() == 2);
    std::map<std::string, std::string> materialGuid;
    for (const auto& draft : drafts.drafts)
        if (draft.kind == DraftKind::Material)
            materialGuid[draft.name] = draft.guid.ToString();
    const std::string topText = FormatPrefabFile(prefab);
    CHECK(topText.find(objects.objects["Model_Desk_01a"].ToString()) != std::string::npos);
    CHECK(topText.find(objects.objects["Model_Desk_Knob_01a"].ToString()) != std::string::npos);
    auto componentsOf = [&](const PrefabEntityData& e) {
        std::string all;
        for (const ComponentData& c : e.components)
            all += c.id + Json::FastWriter().write(c.fields);
        return all;
    };
    CHECK(componentsOf(prefab.entities[1]).find(materialGuid["M_Wood"]) != std::string::npos);
    CHECK(componentsOf(prefab.entities[2]).find(materialGuid["M_Metal"]) != std::string::npos);
    CHECK(componentsOf(prefab.entities[1]).find("Collider") != std::string::npos);   // (its own)
    CHECK(componentsOf(prefab.entities[2]).find("Collider") == std::string::npos);
}

TEST_CASE("Import make: prefabs drafted again use the materials drafted already; a whole-file prefab unsplits its file")
{
    TempAssets assets;
    const std::string pack = "Packages/Kit";
    assets.File(pack + "/Sheet.fbx");
    MeshImportSettings split;
    split.splitObjects = true;
    bool changed = false;
    std::string error;
    REQUIRE(WriteMetaMeshImport(MetaPathFor(assets.root / (pack + "/Sheet.fbx")), split, changed, error));
    ImportPlan plan;
    plan.pack = pack;
    const Guid stone = Guid::Generate();
    plan.knownMaterials["M_Stone"] = stone;
    PrefabPlan whole;
    whole.name = "Sheet";
    whole.mesh = pack + "/Sheet.fbx";
    whole.slots = { { "Stone", "M_Stone" } };
    plan.prefabs.push_back(whole);
    const ImportResult drafts = MakeDrafts(assets.root, plan);
    CHECK(drafts.problems.empty());
    REQUIRE(drafts.drafts.size() == 1);   // no material made again
    std::string prefab;
    REQUIRE(ReadTextFile(assets.root / drafts.drafts[0].path, prefab));
    CHECK(prefab.find(stone.ToString()) != std::string::npos);
    MeshImportSettings after;
    REQUIRE(ReadMetaMeshImport(MetaPathFor(assets.root / (pack + "/Sheet.fbx")), after, error));
    CHECK_FALSE(after.splitObjects);      // joined
}

TEST_CASE("Import: materials set on drafts are carried into the drafts made again (Split, Join, Parts)")
{
    // 2026-11-22: "it really needs to be foolproof". By object mesh and slot first; else by slot name when
    // every old draft agreed.
    const fs::path folder = fs::temp_directory_path() / ("rayengine-carry-" + Guid::Generate().ToString());
    fs::create_directories(folder);
    auto prefab = [&](const char* file, std::vector<std::pair<std::string, std::vector<std::pair<std::string, std::string>>>> entities) {
        PrefabFileData data;
        for (size_t i = 0; i < entities.size(); ++i)
        {
            PrefabEntityData e;
            e.id = "0000000" + std::to_string(i + 1);
            e.name = "E" + std::to_string(i);
            if (i > 0)
                e.parent = "00000001";
            ComponentData mesh{ "StaticMesh#a00" + std::to_string(i) };
            mesh.fields["mesh"] = entities[i].first;
            ComponentData slots{ "MaterialSlots#b00" + std::to_string(i) };
            slots.fields = Json::Value(Json::objectValue);
            for (const auto& [slot, material] : entities[i].second)
                slots.fields[slot] = material;
            e.components = { mesh, slots };
            data.entities.push_back(e);
        }
        REQUIRE(WriteTextFile(folder / file, FormatPrefabFile(data)));
        return folder / file;
    };
    auto read = [&](const fs::path& file, size_t entity, const std::string& slot) {
        std::string text, error;
        PrefabFileData data;
        REQUIRE(ReadTextFile(file, text));
        REQUIRE(ParsePrefabFile(text, data, error));
        for (const ComponentData& c : data.entities[entity].components)
            if (c.Type() == "MaterialSlots")
                return c.fields[slot].asString();
        return std::string();
    };
    const std::string top = "11111111111111111111111111111111", knob = "22222222222222222222222222222222";
    const std::string wood = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", metal = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb", guess = "cccccccccccccccccccccccccccccccc";

    // Split drafts, set by hand: the top wood, the knob metal, both on a slot called Material.
    CarriedMaterials carried;
    ReadCarriedMaterials(prefab("Top.prefab", { { top, { { "Material", wood } } } }), carried);
    ReadCarriedMaterials(prefab("Knob.prefab", { { knob, { { "Material", metal } } } }), carried);
    // Made again as Parts: each part keeps its own, by its object's mesh.
    const fs::path parts = prefab("Desk.prefab", { { "", {} }, { top, { { "Material", guess } } }, { knob, { { "Material", guess } } } });
    CarryMaterials(parts, carried);
    CHECK(read(parts, 1, "Material") == wood);
    CHECK(read(parts, 2, "Material") == metal);
    // Made again as Join (one mesh, the file's): the old drafts disagree on Material, so the guess stays.
    const std::string file = "33333333333333333333333333333333";
    const fs::path joined = prefab("Joined.prefab", { { file, { { "Material", guess }, { "Trim", guess } } } });
    CarryMaterials(joined, carried);
    CHECK(read(joined, 0, "Material") == guess);
    // A joined draft set by hand, made again as Split: each object's slot by its name.
    CarriedMaterials fromJoin;
    ReadCarriedMaterials(prefab("Whole.prefab", { { file, { { "Material", metal } } } }), fromJoin);
    const fs::path split = prefab("TopAgain.prefab", { { top, { { "Material", guess } } } });
    CarryMaterials(split, fromJoin);
    CHECK(read(split, 0, "Material") == metal);
    std::error_code ec;
    fs::remove_all(folder, ec);
}
