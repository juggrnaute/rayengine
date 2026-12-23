// RayEngine - the Import Assistant's guesses (assets/ImportGuess.h): texture maps from names and
// pictures, materials from shared names, materials onto mesh slots, shaders and colliders.

#include <doctest/doctest.h>
#include "assets/ImportGuess.h"
#include "assets/MeshData.h"
#include "assets/PackFiles.h"
#include "assets/SurfaceShaders.h"

using namespace ray;
using namespace donut::math;

namespace
{
    // A picture of one colour, or of a different colour per channel's pattern.
    TextureImage Flat(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255, int size = 32)
    {
        TextureImage image;
        image.width = image.height = size;
        for (int i = 0; i < size * size; ++i)
            image.rgba.insert(image.rgba.end(), { r, g, b, a });
        return image;
    }
    // Nearly one colour: green wobbling a little (a smooth floor's roughness map, say).
    TextureImage NearFlat(uint8_t r, uint8_t g, uint8_t b, int size = 32)
    {
        TextureImage image;
        image.width = image.height = size;
        for (int i = 0; i < size * size; ++i)
            image.rgba.insert(image.rgba.end(), { r, uint8_t(g + (i * 7) % 9), b, uint8_t(255) });
        return image;
    }
    // Grey noise (a roughness map): the three colour channels the same, varying.
    TextureImage GreyNoise(int size = 32)
    {
        TextureImage image;
        image.width = image.height = size;
        for (int i = 0; i < size * size; ++i)
        {
            const uint8_t v = uint8_t((i * 37) % 200 + 30);
            image.rgba.insert(image.rgba.end(), { v, v, v, 255 });
        }
        return image;
    }
    // A packed map: occlusion mostly white, roughness varying, metallic black.
    TextureImage Packed(int size = 32)
    {
        TextureImage image;
        image.width = image.height = size;
        for (int i = 0; i < size * size; ++i)
            image.rgba.insert(image.rgba.end(), { uint8_t(240), uint8_t((i * 53) % 255), uint8_t(0), uint8_t(255) });
        return image;
    }
    // Stone colour with some variation.
    TextureImage Stone(int size = 32)
    {
        TextureImage image;
        image.width = image.height = size;
        for (int i = 0; i < size * size; ++i)
        {
            const uint8_t v = uint8_t((i * 29) % 60);
            image.rgba.insert(image.rgba.end(), { uint8_t(120 + v), uint8_t(100 + v), uint8_t(70 + v / 2), uint8_t(255) });
        }
        return image;
    }
    TextureInput Input(const std::string& path, const TextureImage& image, int size = 2048)
    {
        return { path, size, size, LookAtImage(image) };
    }
}

TEST_CASE("Import guesses: a texture's map from its name")
{
    CHECK(MapFromName("T_Rock_BaseColor.png") == TextureMap::BaseColor);
    CHECK(MapFromName("rock_albedo.jpg") == TextureMap::BaseColor);
    CHECK(MapFromName("Rock_Base_Color_4K.png") == TextureMap::BaseColor);
    CHECK(MapFromName("T_Rock_BC.png") == TextureMap::BaseColor);
    CHECK(MapFromName("Wall_D.tga") == TextureMap::BaseColor);
    CHECK(MapFromName("T_Rock_N.png") == TextureMap::Normal);
    CHECK(MapFromName("Rock_NormalGL.png") == TextureMap::Normal);
    CHECK(MapFromName("Rock_Roughness.png") == TextureMap::Roughness);
    CHECK(MapFromName("Rock_Gloss.png") == TextureMap::Smoothness);
    CHECK(MapFromName("Rock_Metalness.png") == TextureMap::Metallic);
    CHECK(MapFromName("Rock_AO.png") == TextureMap::Occlusion);
    CHECK(MapFromName("Rock_AmbientOcclusion.png") == TextureMap::Occlusion);
    CHECK(MapFromName("T_Rock_ORM.png") == TextureMap::Packed);
    CHECK(MapFromName("Rock_MaskMap.png") == TextureMap::Packed);
    CHECK(MapFromName("Rock_MetallicSmoothness.png") == TextureMap::Packed);
    CHECK(MapFromName("Rock_Displacement.exr") == TextureMap::Height);
    CHECK(MapFromName("Lamp_Emissive.png") == TextureMap::Emission);
    CHECK(MapFromName("Leaf_Opacity.png") == TextureMap::Opacity);
    CHECK(MapFromName("Rock_Specular.png") == TextureMap::Specular);
    CHECK(MapFromName("Leaf_Transmission.png") == TextureMap::Translucency);
    CHECK(MapFromName("Rock_Tex2.png") == TextureMap::Unknown);
    CHECK(MapFromName("Column_01.png") == TextureMap::Unknown);
}

TEST_CASE("Import guesses: a texture's material from its name")
{
    CHECK(MaterialKey("T_Column_01_BaseColor_4K.png") == "Column_01");
    CHECK(MaterialKey("Textures/T_Column_01_Normal.png") == "Column_01");
    CHECK(MaterialKey("T_Column_01_ORM.png") == "Column_01");
    CHECK(MaterialKey("Alambic02_MaskMap 1.png") == "Alambic02");   // a copy's number after the map: dropped
    CHECK(MaterialKey("Rock_01.png") == "Rock_01");                   // a variant's: kept
    CHECK(MaterialKey("Rock_Base_Color.png") == "Rock");
    CHECK(MaterialKey("Wall_Broken_N.png") == "Wall_Broken");
    CHECK(MaterialKey("Glass_Window_Albedo.png") == "Glass_Window");
    CHECK(MaterialKey("Crate-Diffuse-2048.jpg") == "Crate");
}

TEST_CASE("Import guesses: what a picture looks like")
{
    const ImageLook normal = LookAtImage(Flat(128, 128, 255));
    CHECK(normal.known);
    CHECK(normal.normalLike);
    CHECK_FALSE(normal.grey);
    const ImageLook grey = LookAtImage(GreyNoise());
    CHECK(grey.grey);
    CHECK_FALSE(grey.normalLike);
    CHECK_FALSE(grey.channelsDiffer);
    const ImageLook packed = LookAtImage(Packed());
    CHECK(packed.channelsDiffer);
    const ImageLook stone = LookAtImage(Stone());
    CHECK_FALSE(stone.grey);
    CHECK_FALSE(stone.normalLike);
    CHECK_FALSE(stone.channelsDiffer);
    // A green picture: its channels' averages far apart, but rising and falling together: colour.
    TextureImage grass;
    grass.width = grass.height = 32;
    for (int i = 0; i < 32 * 32; ++i)
    {
        const int v = (i * 31) % 90;
        grass.rgba.insert(grass.rgba.end(), { uint8_t(40 + v / 2), uint8_t(110 + v), uint8_t(20 + v / 3), uint8_t(255) });
    }
    CHECK_FALSE(LookAtImage(grass).channelsDiffer);
    CHECK(LookAtImage(Flat(200, 200, 200, 0)).usesAlpha);
    CHECK(LookAtImage(Flat(200, 200, 200, 0)).lowestAlpha == 0);
    CHECK(LookAtImage(Flat(200, 200, 200, 255)).lowestAlpha == 255);
    CHECK_FALSE(LookAtImage(TextureImage{}).known);
}

TEST_CASE("Import guesses: sure when name and picture agree, a guess with one, none when they disagree")
{
    CHECK(GuessTexture(Input("T_Rock_Normal.png", Flat(128, 128, 255))).confidence == ImportConfidence::Sure);
    CHECK(GuessTexture(Input("T_Rock_Roughness.png", GreyNoise())).confidence == ImportConfidence::Sure);
    CHECK(GuessTexture(Input("T_Rock_ORM.png", Packed())).confidence == ImportConfidence::Sure);
    // The picture unread: the name alone.
    TextureInput unread{ "T_Rock_Normal.png", 1024, 1024, ImageLook{} };
    CHECK(GuessTexture(unread).confidence == ImportConfidence::Guess);
    // The name says normal, the picture is grey.
    const TextureGuess conflict = GuessTexture(Input("T_Rock_Normal.png", GreyNoise()));
    CHECK(conflict.confidence == ImportConfidence::None);
    CHECK(conflict.why.find("looks grey") != std::string::npos);
    // Nothing in the name: a bluish picture is a normal map, a guess.
    const TextureGuess blue = GuessTexture(Input("Rock_Tex2.png", Flat(128, 128, 255)));
    CHECK(blue.map == TextureMap::Normal);
    CHECK(blue.confidence == ImportConfidence::Guess);
    // Nothing in the name, grey: can't tell which map.
    CHECK(GuessTexture(Input("Rock_Tex3.png", GreyNoise())).map == TextureMap::Unknown);
}

TEST_CASE("Import guesses: a pack's materials, their slots, and what's left over")
{
    const std::vector<TextureInput> textures = {
        Input("Textures/T_Column_01_BaseColor.png", Stone(), 4096),
        Input("Textures/2K/T_Column_01_BaseColor.png", Stone(), 2048),   // another size
        Input("Textures/T_Column_01_Normal.png", Flat(128, 128, 255)),
        Input("Textures/T_Column_01_ORM.png", Packed()),
        Input("Textures/T_Column_01_AO.png", GreyNoise()),
        Input("Textures/T_Glass_Window_BaseColor.png", Stone()),
        Input("Textures/Leaf_Albedo.png", Stone()),
        Input("Textures/Leaf_Opacity.png", GreyNoise()),
        Input("Textures/Rock_Tex3.png", GreyNoise()),
    };
    const ImportGuesses guesses = GuessImport(textures, {});
    REQUIRE(guesses.materials.size() == 3);
    const MaterialGuess& column = guesses.materials[0];
    CHECK(column.name == "Column_01");
    CHECK(column.shader == kStandardShader);
    auto slot = [&](const MaterialGuess& m, const char* property) -> const SlotGuess* {
        for (const SlotGuess& s : m.slots)
            if (s.property == property)
                return &s;
        return nullptr;
    };
    REQUIRE(slot(column, "BaseColorMap"));
    CHECK(slot(column, "BaseColorMap")->texture == "Textures/T_Column_01_BaseColor.png");   // the 4K one
    REQUIRE(slot(column, "NormalMap"));
    CHECK(slot(column, "NormalMap")->confidence == ImportConfidence::Sure);
    // The ORM fills roughness (green) and metallic (blue).
    REQUIRE(slot(column, "RoughnessMap"));
    CHECK(slot(column, "RoughnessMap")->channel == 1);
    REQUIRE(slot(column, "MetallicMap"));
    CHECK(slot(column, "MetallicMap")->channel == 2);
    // Glass and the leaf get their shaders, as guesses.
    CHECK(guesses.materials[1].name == "Glass_Window");
    CHECK(guesses.materials[1].shader == kTransparentShader);
    CHECK(guesses.materials[1].shaderConfidence == ImportConfidence::Guess);
    CHECK(guesses.materials[2].shader == kTranslucentShader);
    REQUIRE(slot(guesses.materials[2], "OpacityMap"));
    CHECK(slot(guesses.materials[2], "OpacityMap")->channel == 0);
    CHECK(guesses.materials[2].cutout);
    // Left over: the smaller size, the occlusion map, the unknown one.
    auto unused = [&](const std::string& path) -> const UnusedTexture* {
        for (const UnusedTexture& u : guesses.unused)
            if (u.path == path)
                return &u;
        return nullptr;
    };
    REQUIRE(unused("Textures/2K/T_Column_01_BaseColor.png"));
    REQUIRE(unused("Textures/T_Column_01_AO.png"));
    CHECK(unused("Textures/T_Column_01_AO.png")->why.find("path tracer") != std::string::npos);
    CHECK_FALSE(unused("Textures/Leaf_Opacity.png"));
    REQUIRE(unused("Textures/Rock_Tex3.png"));
    CHECK_FALSE(unused("Textures/Rock_Tex3.png")->needed);
}

TEST_CASE("Import guesses: hair cards, and an opacity map's channel")
{
    ImageLook shape;   // white, its shape in its alpha
    shape.known = shape.grey = shape.usesAlpha = shape.flat = true;
    shape.mean[0] = shape.mean[1] = shape.mean[2] = 1.f;
    shape.lowestAlpha = 0;
    TextureInput alpha{ "Textures/Eyelash_Opacity.png", 1024, 1024 };
    alpha.look = shape;
    TextureInput solid{ "Textures/Skull_Opacity.png", 1024, 1024 };
    solid.look = shape;
    solid.look.usesAlpha = false;
    solid.look.lowestAlpha = 255;
    const ImportGuesses guesses = GuessImport({ Input("Textures/Hair_Long_BaseColor.png", Stone()), Input("Textures/Hair_Long_Opacity.png", GreyNoise()),
        Input("Textures/Eyelash_BaseColor.png", Stone()), alpha, Input("Textures/Skull_BaseColor.png", Stone()), solid }, {});
    auto material = [&](const std::string& name) -> const MaterialGuess& {
        for (const MaterialGuess& m : guesses.materials)
            if (m.name == name)
                return m;
        FAIL("no material " << name);
        return guesses.materials[0];
    };
    auto channel = [](const MaterialGuess& m) {
        for (const SlotGuess& s : m.slots)
            if (s.property == "OpacityMap")
                return int(s.channel);
        return -1;
    };
    CHECK(material("Hair_Long").shader == kHairSimpleShader);
    CHECK(material("Hair_Long").cutout);
    CHECK(channel(material("Hair_Long")) == 0);
    CHECK(material("Eyelash").shader == kHairSimpleShader);
    CHECK(channel(material("Eyelash")) == 3);
    CHECK_FALSE(material("Skull").cutout);   // (solid all over: exporters write one for every material)
    CHECK(channel(material("Skull")) == -1);
}

TEST_CASE("Import guesses: a Specular map with unrelated channels is the metal-rough packed map")
{
    // Amazon Lumberyard Bistro's and Zero-Day's layout (their READMEs): BaseColor, Normal, and a Specular
    // holding occlusion red, roughness green, metalness blue.
    const std::vector<TextureInput> textures = {
        Input("Textures/Lamp_Post_BaseColor.dds", Stone()),
        Input("Textures/Lamp_Post_Normal.dds", Flat(128, 128, 255)),
        Input("Textures/Lamp_Post_Specular.dds", Packed()),
        Input("Textures/Old_Wall_Diffuse.png", Stone()),
        Input("Textures/Old_Wall_Specular.png", GreyNoise()),   // an old-style grey specular map: still not read
        Input("Textures/Antenna_Specular.dds", Flat(0, 188, 255), 16),   // a swatch: a metal, roughness 0.74
        Input("Textures/Paint_Specular.png", Flat(90, 90, 90), 16),     // a flat grey: an old specular level
        Input("Textures/Floor_Specular.dds", NearFlat(255, 9, 0)),       // Zero-Day's floor: shiny, a little varied
        Input("Textures/Gold_Specular.png", NearFlat(255, 196, 87)),     // a gold specular colour: still old-style
    };
    const TextureGuess packed = GuessTexture(textures[2]);
    CHECK(packed.map == TextureMap::Packed);
    CHECK(packed.confidence == ImportConfidence::Guess);
    CHECK(GuessTexture(textures[4]).map == TextureMap::Specular);
    CHECK(GuessTexture(textures[5]).map == TextureMap::Packed);
    CHECK(GuessTexture(textures[6]).map == TextureMap::Specular);
    CHECK(GuessTexture(textures[7]).map == TextureMap::Packed);
    CHECK(GuessTexture(textures[8]).map == TextureMap::Specular);
    const ImportGuesses guesses = GuessImport(textures, {});
    const MaterialGuess* antenna = nullptr;
    for (const MaterialGuess& m : guesses.materials)
        if (m.name == "Lamp_Post")
            antenna = &m;
    REQUIRE(antenna);
    auto slot = [&](const char* property) -> const SlotGuess* {
        for (const SlotGuess& s : antenna->slots)
            if (s.property == property)
                return &s;
        return nullptr;
    };
    REQUIRE(slot("RoughnessMap"));
    CHECK(slot("RoughnessMap")->channel == 1);
    CHECK_FALSE(slot("RoughnessMap")->invert);
    REQUIRE(slot("MetallicMap"));
    CHECK(slot("MetallicMap")->channel == 2);
    bool oldSpecularUnused = false;
    for (const UnusedTexture& u : guesses.unused)
        oldSpecularUnused |= u.path == "Textures/Old_Wall_Specular.png";
    CHECK(oldSpecularUnused);
}

TEST_CASE("Import guesses: a mesh file's own materials, by the pictures it links")
{
    // A link names its picture as the maker's computer had it: found beside the mesh file, else by name
    // (sharing the most folders), else by its name with another extension.
    const std::vector<std::string> files = { "Bistro/Meshes/Bistro.fbx", "Bistro/Textures/Till_BaseColor.dds",
        "Bistro/Textures/Till_Normal.dds", "Bistro/Textures/Till_Specular.dds", "Bistro/Textures/Glass_BaseColor.dds",
        "Bistro/Textures/Ivy_BaseColor.dds", "Bistro/Old/Till_BaseColor.dds", "Bistro/Textures/Wall_Diffuse.png",
        "Bistro/Textures/Wall_Specular.png", "Bistro/Meshes/Local/Sign.png" };
    CHECK(FindLinkedTexture("Bistro/Meshes/Bistro.fbx", "Local\\Sign.png", files) == "Bistro/Meshes/Local/Sign.png");
    CHECK(FindLinkedTexture("Bistro/Meshes/Bistro.fbx", "../Textures/Till_Normal.dds", files) == "Bistro/Textures/Till_Normal.dds");
    CHECK(FindLinkedTexture("Bistro/Meshes/Bistro.fbx", "C:/Users/maker/Bistro/Textures/till_basecolor.dds", files)
        == "Bistro/Textures/Till_BaseColor.dds");
    CHECK(FindLinkedTexture("Bistro/Meshes/Bistro.fbx", "Textures\\Wall_Diffuse.tga", files) == "Bistro/Textures/Wall_Diffuse.png");
    CHECK(FindLinkedTexture("Bistro/Meshes/Bistro.fbx", "Nowhere.png", files).empty());

    // The file's materials: a till (an occlusion-roughness-metalness map named Specular), glass, ivy with
    // holes, a wall with an old grey specular map, and one whose pictures are all missing.
    std::vector<SlotMaterial> slots(5);
    slots[0].name = "Material #27";   // (a slot name that says nothing: the link decides)
    slots[0].textures = { { "BaseColor", "Textures\\Till_BaseColor.dds" }, { "Normal", "Textures\\Till_Normal.dds" },
        { "Specular", "Textures\\Till_Specular.dds" } };
    slots[1].name = "Shop_Glass";
    slots[1].textures = { { "BaseColor", "Textures\\Glass_BaseColor.dds" } };
    slots[2].name = "Ivy";
    slots[2].textures = { { "BaseColor", "Textures\\Ivy_BaseColor.dds" } };
    slots[3].name = "Wall";
    slots[3].textures = { { "BaseColor", "Textures\\Wall_Diffuse.png" }, { "Specular", "Textures\\Wall_Specular.png" } };
    slots[4].name = "Gone";
    slots[4].textures = { { "BaseColor", "D:/elsewhere/Gone.png" } };
    PackFiles none;
    std::vector<std::string> problems;
    SlotMaterial embedded = slots[4];
    embedded.textures.emplace_back("Normal", "<not readable>");
    AddModelMaterials(none, "Bistro/Meshes/Bistro.fbx", { embedded }, files, &problems);
    CHECK(none.Empty());   // (a file whose links all miss: names decide)
    REQUIRE(problems.size() == 1);   // (and says why, once)
    CHECK(problems[0].find("1 weren't found in the pack (D:/elsewhere/Gone.png)") != std::string::npos);
    CHECK(problems[0].find("1 are pictures this engine can't read") != std::string::npos);
    PackFiles pack;
    AddModelMaterials(pack, "Bistro/Meshes/Bistro.fbx", slots, files);
    AddModelMaterials(pack, "Bistro/Meshes/Bistro.fbx", slots, files);   // (another file with the same materials: one each)
    REQUIRE(pack.materials.size() == 5);
    CHECK(pack.materials[0].fromModel);

    TextureImage ivy = Stone();
    for (size_t i = 3; i < ivy.rgba.size(); i += 8)
        ivy.rgba[i] = 0;   // holes
    TextureImage glass = Stone();
    for (size_t i = 3; i < glass.rgba.size(); i += 4)
        glass.rgba[i] = 40;
    const std::vector<TextureInput> textures = {
        Input("Bistro/Textures/Till_BaseColor.dds", Stone()), Input("Bistro/Textures/Till_Normal.dds", Flat(128, 128, 255)),
        Input("Bistro/Textures/Till_Specular.dds", Packed()), Input("Bistro/Textures/Glass_BaseColor.dds", glass),
        Input("Bistro/Textures/Ivy_BaseColor.dds", ivy), Input("Bistro/Textures/Wall_Diffuse.png", Stone()),
        Input("Bistro/Textures/Wall_Specular.png", GreyNoise()), Input("Bistro/Old/Till_BaseColor.dds", Stone()) };
    MeshFacts mesh;
    mesh.path = "Bistro/Meshes/Bistro.fbx";
    mesh.slots = { "Material #27", "Shop_Glass", "Ivy", "Wall", "Gone" };
    const ImportGuesses guesses = GuessImport(textures, { mesh }, pack);
    auto material = [&](const char* name) -> const MaterialGuess* {
        for (const MaterialGuess& m : guesses.materials)
            if (m.name == name)
                return &m;
        return nullptr;
    };
    auto slot = [&](const MaterialGuess* m, const char* property) -> const SlotGuess* {
        for (const SlotGuess& s : m->slots)
            if (s.property == property)
                return &s;
        return nullptr;
    };
    const MaterialGuess* till = material("Material #27");
    REQUIRE(till);
    REQUIRE(slot(till, "BaseColorMap"));
    CHECK(slot(till, "BaseColorMap")->texture == "Bistro/Textures/Till_BaseColor.dds");
    CHECK(slot(till, "BaseColorMap")->confidence == ImportConfidence::Sure);
    REQUIRE(slot(till, "NormalMap"));
    REQUIRE(slot(till, "RoughnessMap"));
    CHECK(slot(till, "RoughnessMap")->channel == 1);
    REQUIRE(slot(till, "MetallicMap"));
    CHECK(slot(till, "MetallicMap")->channel == 2);
    CHECK_FALSE(till->cutout);   // (no clear pixels)
    REQUIRE(material("Shop_Glass"));
    CHECK(material("Shop_Glass")->shader == kTransparentShader);
    CHECK_FALSE(material("Shop_Glass")->cutout);
    REQUIRE(material("Ivy"));
    CHECK(material("Ivy")->cutout);
    CHECK(material("Ivy")->shader == kTranslucentShader);   // (its name says a plant)
    REQUIRE(material("Wall"));
    CHECK_FALSE(slot(material("Wall"), "RoughnessMap"));
    bool oldSpecular = false;
    for (const UnusedTexture& u : guesses.unused)
        oldSpecular |= u.path == "Bistro/Textures/Wall_Specular.png";
    CHECK(oldSpecular);
    REQUIRE(material("Gone"));   // (its picture missing: made by its colour)
    CHECK(material("Gone")->slots.empty());
    // The mesh's slots: each its own material, by the file's links.
    REQUIRE(guesses.prefabs.size() == 1);
    const PrefabGuess& prefab = guesses.prefabs[0];
    REQUIRE(prefab.materials.size() == 5);
    CHECK(prefab.materials[4].material == "Gone");
    CHECK(prefab.materials[0].material == "Material #27");
    CHECK(prefab.materials[0].confidence == ImportConfidence::Sure);
    CHECK(prefab.materials[0].why == "the mesh file's own material");
    CHECK(prefab.materials[1].material == "Shop_Glass");
    CHECK(prefab.materials[3].material == "Wall");
}

TEST_CASE("Import guesses: a mesh slot's material, by the slot's name, then the mesh's")
{
    const std::vector<TextureInput> textures = {
        Input("T_Column_01_BaseColor.png", Stone()),
        Input("T_Column_02_BaseColor.png", Stone()),
        Input("T_Glass_Window_BaseColor.png", Stone()),
    };
    MeshFacts column;
    column.path = "Meshes/SM_Column_01.fbx";
    column.slots = { "MI_Column_01" };
    column.bounds = box3(float3(-0.3f, 0.f, -0.3f), float3(0.3f, 4.f, 0.3f));
    MeshFacts window;
    window.path = "Meshes/SM_Glass_Window.fbx";
    window.slots = { "Material.001" };
    const ImportGuesses guesses = GuessImport(textures, { column, window });
    REQUIRE(guesses.prefabs.size() == 2);
    CHECK(guesses.prefabs[0].name == "Column_01");
    REQUIRE(guesses.prefabs[0].materials.size() == 1);
    CHECK(guesses.prefabs[0].materials[0].material == "Column_01");   // not Column_02
    CHECK(guesses.prefabs[0].materials[0].confidence == ImportConfidence::Sure);
    CHECK(guesses.prefabs[1].materials[0].material == "Glass_Window");
    CHECK(guesses.prefabs[1].materials[0].confidence == ImportConfidence::Guess);
    CHECK(guesses.prefabs[1].materials[0].why == "the mesh's name");

    // One material in the pack: every slot gets it, as a guess.
    const ImportGuesses one = GuessImport({ Input("Rock_Albedo.png", Stone()) }, { window });
    CHECK(one.prefabs[0].materials[0].material == "Rock");
    CHECK(one.prefabs[0].materials[0].why == "the pack's only material");
}

TEST_CASE("Import guesses: colliders from shapes, and heavy meshes")
{
    // A unit cube measured from its triangles.
    MeshData cube;
    for (float x : { 0.f, 1.f })
        for (float y : { 0.f, 1.f })
            for (float z : { 0.f, 1.f })
                cube.positions.push_back(float3(x, y, z));
    // (index = x*4 + y*2 + z) Twelve outward triangles.
    cube.indices = { 0, 1, 3, 0, 3, 2, 4, 6, 7, 4, 7, 5, 0, 4, 5, 0, 5, 1, 2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 5, 7, 1, 7, 3 };
    cube.bounds = box3(float3(0.f), float3(1.f));
    const MeshFacts box = MeasureMesh("SM_Crate.fbx", cube);
    CHECK(box.volume == doctest::Approx(1.0));
    ImportConfidence confidence;
    std::string why;
    CHECK(GuessCollider(box, confidence, why) == ColliderGuess::Box);
    CHECK(confidence == ImportConfidence::Sure);

    MeshFacts rock;
    rock.bounds = box3(float3(0.f), float3(1.f));
    rock.triangles = 2000;
    rock.volume = 0.55;   // rounded
    CHECK(GuessCollider(rock, confidence, why) == ColliderGuess::Convex);
    MeshFacts arch = rock;
    arch.volume = 0.2;    // hollow
    CHECK(GuessCollider(arch, confidence, why) == ColliderGuess::Mesh);
    MeshFacts building = rock;
    building.bounds = box3(float3(0.f), float3(10.f, 6.f, 8.f));
    CHECK(GuessCollider(building, confidence, why) == ColliderGuess::Mesh);
    MeshFacts open = rock;
    open.volume = 0.0;    // a single-sided plane: no volume to tell
    CHECK(GuessCollider(open, confidence, why) == ColliderGuess::Convex);

    MeshFacts statue;
    statue.triangles = 2400000;
    statue.vertices = 1200000;
    CHECK(MeshIsHeavy(statue));
    CHECK(MeshMemoryEstimate(statue) > 200ull * 1024 * 1024);
    CHECK_FALSE(MeshIsHeavy(rock));
}

// A real pack's names (and the meshes given), the guesses printed: for tuning, run by hand.
// RAY_IMPORT_SAMPLE: a file listing the pack's files, one per line; RAY_IMPORT_SAMPLE_MESHES: a
// folder holding some of its meshes under the same paths; RAY_IMPORT_SAMPLE_TEXT: a folder holding
// its own material, prefab and sidecar files under the same paths. Skipped without them.
#include "ImportMake.h"
#include "project/AssetMeta.h"
#include <cstdlib>
#include <filesystem>
#include <fstream>
TEST_CASE("Import guesses: a real pack, printed" * doctest::test_suite("sample") * doctest::skip(std::getenv("RAY_IMPORT_SAMPLE") == nullptr))
{
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / "rayengine-sample-pack";
    fs::remove_all(root);
    std::ifstream list(std::getenv("RAY_IMPORT_SAMPLE"));
    const char* meshes = std::getenv("RAY_IMPORT_SAMPLE_MESHES");
    std::string line;
    while (std::getline(list, line))
    {
        const fs::path file = root / "Pack" / line;
        fs::create_directories(file.parent_path());
        const fs::path mesh = meshes ? fs::path(meshes) / line : fs::path();
        if (meshes && fs::exists(mesh))
            fs::copy_file(mesh, file, fs::copy_options::overwrite_existing);
        else
            WriteTextFile(file, "");
    }
    if (const char* text = std::getenv("RAY_IMPORT_SAMPLE_TEXT"))
        fs::copy(text, root / "Pack", fs::copy_options::recursive | fs::copy_options::overwrite_existing);
    const PackScan scan = ScanPack(root, "Pack");
    const ImportGuesses g = GuessImport(scan.textures, scan.meshes, scan.pack);
    MESSAGE("pack files: " << scan.pack.materials.size() << " materials, " << scan.pack.meshes.size() << " mesh uses, "
                           << scan.pack.nestedPrefabs << " prefabs made of prefabs, " << scan.pack.sidecars.size() << " sidecars");
    size_t sure = 0, guess = 0, none = 0;
    for (const MaterialGuess& m : g.materials)
    {
        std::string slots;
        for (const SlotGuess& s : m.slots)
        {
            slots += " " + s.property + "(" + ImportConfidenceName(s.confidence) + (std::getenv("RAY_IMPORT_WHY") ? ": " + s.texture + " " + s.why : std::string()) + ")";
            (s.confidence == ImportConfidence::Sure ? sure : s.confidence == ImportConfidence::Guess ? guess : none)++;
        }
        MESSAGE(std::string(m.make ? "" : "(not made) ") << m.name << " [" << m.shaderWhy << "]" << (m.cutout ? " cutout" : "") << slots);
    }
    for (const PrefabGuess& p : g.prefabs)
    {
        std::string slots;
        for (const SlotMaterialGuess& s : p.materials)
            slots += " " + s.slot + "->" + (s.material.empty() ? "?" : s.material) + "(" + ImportConfidenceName(s.confidence) + ")";
        MESSAGE(p.name << " " << std::string(ColliderGuessName(p.collider)) << " (" << p.colliderWhy << ")" << slots);
    }
    for (const UnusedTexture& u : g.unused)
        MESSAGE("unused " << u.path << ": " << u.why);
    MESSAGE(g.materials.size() << " materials, " << g.prefabs.size() << " prefabs, slots " << sure << " sure " << guess << " guess " << none << " none");
    for (const std::string& p : scan.problems)
        MESSAGE("problem " << p);
}
