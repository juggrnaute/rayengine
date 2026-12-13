// RayEngine - the engine's terrain (terrain T1, decision 0007): heightmaps read, heights built from
// the height steps, tile meshes, the layers as the Terrain shader's properties, the component's
// fields, and the Terrain shader's header.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include <tinyexr.h>
#include "TerrainContent.h"
#include "ProjectContent.h"
#include "project/AssetDatabase.h"
#include "project/Project.h"
#include "TestFiles.h"

#include "assets/ShaderHeader.h"
#include "editor/Commands.h"
#include "scene/ComponentReflection.h"
#include "scene/SceneFiles.h"
#include "assets/SurfaceShaders.h"
#include "scene/ValueComponents.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>

using namespace ray;
using namespace donut::math;

TEST_CASE("Terrain: a .raw heightmap is 16-bit little-endian, square, row 0 at the top")
{
    // 2 x 2: top-left 0, top-right 65535, bottom-left 32768, bottom-right 256.
    const std::vector<uint8_t> bytes = { 0x00, 0x00, 0xff, 0xff, 0x00, 0x80, 0x00, 0x01 };
    HeightImage image;
    std::string error;
    REQUIRE(DecodeRawHeights(bytes, image, error));
    CHECK(image.width == 2);
    CHECK(image.height == 2);
    CHECK(image.values[0] == doctest::Approx(0.f));
    CHECK(image.values[1] == doctest::Approx(1.f));
    CHECK(image.values[2] == doctest::Approx(32768.f / 65535.f));
    CHECK(image.values[3] == doctest::Approx(256.f / 65535.f));
    // Not square, or an odd byte count: refused, saying why.
    CHECK_FALSE(DecodeRawHeights({ 0, 0, 0, 0, 0, 0 }, image, error));
    CHECK(error.find("as many rows as columns") != std::string::npos);
    CHECK_FALSE(DecodeRawHeights({ 0, 0, 0 }, image, error));
}

TEST_CASE("Terrain: heightmap files are read (PNG and .r16), and a broken one says so")
{
    const test::TempFolder temp;
    const std::filesystem::path folder = temp.Path();
    // An 8-bit PNG, 3 x 2: a ramp along each row.
    const std::vector<uint8_t> pixels = { 0, 128, 255, 0, 128, 255 };
    REQUIRE(WritePng(folder / "ramp.png", 3, 2, 1, pixels));
    HeightImage image;
    std::string error;
    REQUIRE(ReadHeightImage(folder / "ramp.png", image, error));
    CHECK(image.width == 3);
    CHECK(image.height == 2);
    CHECK(image.values[2] == doctest::Approx(1.f));
    CHECK(image.values[1] == doctest::Approx(128.f / 255.f));
    // A .r16 as written for the sample.
    REQUIRE(WriteRawHeights(folder / "tiny.r16", 2, { 0, 65535, 65535, 0 }));
    REQUIRE(ReadHeightImage(folder / "tiny.r16", image, error));
    CHECK(image.values[1] == doctest::Approx(1.f));
    // Not an image.
    std::ofstream(folder / "notes.png") << "hello";
    CHECK_FALSE(ReadHeightImage(folder / "notes.png", image, error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(ReadHeightImage(folder / "missing.png", image, error));
}

TEST_CASE("Terrain: EXR heightmaps and weight maps are read, their first channel as floats (2026-11-16)")
{
    const test::TempFolder temp;
    const std::filesystem::path folder = temp.Path();
    const char* message = nullptr;
    // 0 to 1 already (a normalised heightmap, a weight map): as it is, 16-bit floats included.
    const float unit[] = { 0.f, 0.25f, 0.5f, 1.f };
    REQUIRE(SaveEXR(unit, 2, 2, 1, 0, (folder / "unit.exr").string().c_str(), &message) == TINYEXR_SUCCESS);
    HeightImage image;
    std::string error;
    REQUIRE(ReadHeightImage(folder / "unit.exr", image, error));
    CHECK(image.width == 2);
    CHECK(image.height == 2);
    CHECK(image.values[1] == doctest::Approx(0.25f));
    CHECK(image.values[3] == doctest::Approx(1.f));
    REQUIRE(SaveEXR(unit, 2, 2, 1, 1, (folder / "half.exr").string().c_str(), &message) == TINYEXR_SUCCESS);
    REQUIRE(ReadHeightImage(folder / "half.exr", image, error));
    CHECK(image.values[2] == doctest::Approx(0.5f));
    // In metres (outside 0 to 1): brought to 0 to 1 by its lowest and highest. Colour: red is read.
    const float metres[] = { 100.f, 0.f, 0.f, 1.f, 300.f, 9.f, 9.f, 1.f, 200.f, 0.f, 0.f, 1.f, 500.f, 0.f, 0.f, 1.f };
    REQUIRE(SaveEXR(metres, 2, 2, 4, 0, (folder / "metres.exr").string().c_str(), &message) == TINYEXR_SUCCESS);
    REQUIRE(ReadHeightImage(folder / "metres.exr", image, error));
    CHECK(image.values[0] == doctest::Approx(0.f));
    CHECK(image.values[1] == doctest::Approx(0.5f));
    CHECK(image.values[3] == doctest::Approx(1.f));
    // Not an EXR, though it says so: refused, saying why.
    std::ofstream(folder / "notes.exr") << "hello";
    CHECK_FALSE(ReadHeightImage(folder / "notes.exr", image, error));
    CHECK(error.find("EXR") != std::string::npos);
}

namespace
{
    HeightStep ImageStep(const HeightImage* image, float strength, float offset)
    {
        HeightStep step;
        step.image = image;
        step.strength = strength;
        step.offset = offset;
        return step;
    }
}

TEST_CASE("Terrain: heights come from the steps, the image lying as seen in the Top view (its top along z = Length), kept within Height")
{
    // An image white along its top row, black along its bottom.
    HeightImage image;
    image.width = 2;
    image.height = 2;
    image.values = { 1.f, 1.f, 0.f, 0.f };
    TerrainShape shape;
    shape.width = 100.f;
    shape.length = 100.f;
    shape.height = 50.f;
    shape.resolution = 5;
    const std::vector<float> flat = BuildTerrainHeights(shape, {});
    REQUIRE(flat.size() == 25);
    CHECK(flat[12] == doctest::Approx(0.f));

    // Seen in the Top view, +Z up the screen (right-handed: +X to the left): the image's top row lies
    // along z = Length (2026-11-03; along z = 0 before).
    const std::vector<float> heights = BuildTerrainHeights(shape, { ImageStep(&image, 1.f, 0.f) });
    CHECK(heights[4 * 5 + 2] == doctest::Approx(50.f));     // z = Length: the image's top (white), at the full Height
    CHECK(heights[2] == doctest::Approx(0.f));              // z = 0: its bottom (black)
    CHECK(heights[2 * 5 + 2] == doctest::Approx(25.f));     // halfway between, read between samples
    // Its left column along x = Width.
    HeightImage left;
    left.width = 2;
    left.height = 2;
    left.values = { 1.f, 0.f, 1.f, 0.f };
    const std::vector<float> sideways = BuildTerrainHeights(shape, { ImageStep(&left, 1.f, 0.f) });
    CHECK(sideways[2 * 5 + 4] == doctest::Approx(50.f));    // x = Width: the image's left (white)
    CHECK(sideways[2 * 5 + 0] == doctest::Approx(0.f));     // x = 0: its right (black)

    // Strength and Offset; and the sum stays between 0 and Height.
    const std::vector<float> half = BuildTerrainHeights(shape, { ImageStep(&image, 0.5f, 10.f) });
    CHECK(half[0] == doctest::Approx(10.f));
    CHECK(half[24] == doctest::Approx(35.f));
    const std::vector<float> over = BuildTerrainHeights(shape, { ImageStep(&image, 1.f, 0.f), ImageStep(nullptr, 1.f, 30.f) });
    CHECK(over[24] == doctest::Approx(50.f));
    const std::vector<float> under = BuildTerrainHeights(shape, { ImageStep(nullptr, 1.f, -5.f) });
    CHECK(under[3] == doctest::Approx(0.f));
}

TEST_CASE("Terrain: tiles of 64 squares, sharing their edges exactly, facing up, at full detail")
{
    CHECK(TerrainTileQuads(513) == 64);
    CHECK(TerrainTileQuads(129) == 64);
    CHECK(TerrainTileQuads(4097) == 128);   // (at most 32 x 32 tiles)
    CHECK(TerrainTileQuads(2) == 1);

    TerrainShape shape;
    shape.width = 1000.f;
    shape.length = 500.f;
    shape.height = 100.f;
    shape.resolution = 129;
    // A slope rising along X and a bump, so normals vary.
    std::vector<float> heights(size_t(129) * 129);
    for (int z = 0; z < 129; ++z)
        for (int x = 0; x < 129; ++x)
            heights[size_t(z) * 129 + size_t(x)] = float(x) * 0.3f + 10.f * std::sin(float(z) * 0.2f);
    const std::vector<TerrainTile> tiles = MakeTerrainTiles(shape, heights);
    REQUIRE(tiles.size() == 4);   // 128 squares a side, 64 a tile
    for (const TerrainTile& tile : tiles)
    {
        CHECK(ValidateMesh(tile.mesh).empty());
        CHECK(tile.mesh.VertexCount() == 65 * 65);
        CHECK(tile.mesh.TriangleCount() == 64 * 64 * 2);
        CHECK(tile.mesh.tangents.size() == tile.mesh.positions.size());
        // Every triangle faces up (counter-clockwise seen from above).
        for (size_t i = 0; i + 2 < tile.mesh.indices.size(); i += 3)
        {
            const float3 a = tile.mesh.positions[tile.mesh.indices[i]], b = tile.mesh.positions[tile.mesh.indices[i + 1]],
                         c = tile.mesh.positions[tile.mesh.indices[i + 2]];
            REQUIRE(cross(b - a, c - a).y > 0.f);
        }
    }
    // Tile 0 (corner 0, 0) and tile 1 (along X) meet at x = 500 m: the same points, the same normals.
    const TerrainTile& left = tiles[0];
    const TerrainTile& right = tiles[1];
    CHECK(right.corner.x == doctest::Approx(500.f));
    CHECK(right.corner.y == doctest::Approx(0.f));
    CHECK(tiles[2].corner.y == doctest::Approx(250.f));
    for (int z = 0; z <= 64; ++z)
    {
        const size_t l = size_t(z) * 65 + 64, r = size_t(z) * 65;
        const float3 pl = left.mesh.positions[l] + float3(left.corner.x, 0.f, left.corner.y);
        const float3 pr = right.mesh.positions[r] + float3(right.corner.x, 0.f, right.corner.y);
        CHECK(length(pl - pr) < 1e-3f);
        CHECK(length(left.mesh.normals[l] - right.mesh.normals[r]) < 1e-5f);
        CHECK(left.mesh.uvs[l].x == doctest::Approx(right.mesh.uvs[r].x));
    }
    // Texture coordinates span the terrain: u along +X, v along +Z (an image's top along z = 0).
    CHECK(left.mesh.uvs[0].x == doctest::Approx(0.f));
    CHECK(left.mesh.uvs[0].y == doctest::Approx(0.f));
    CHECK(tiles[3].mesh.uvs.back().x == doctest::Approx(1.f));
    CHECK(tiles[3].mesh.uvs.back().y == doctest::Approx(1.f));
    // The slope rises along +X, so the normal leans back towards -X; the tangent lies on it.
    const float3 n = left.mesh.normals[32 * 65 + 32];
    CHECK(n.x < 0.f);
    CHECK(n.y > 0.f);
    const float4 t = left.mesh.tangents[32 * 65 + 32];
    CHECK(std::abs(dot(float3(t.x, t.y, t.z), n)) < 1e-4f);
    CHECK(t.w == doctest::Approx(1.f));   // (the image's top is -Z: sign x cross(normal, +X) points there)
    CHECK(cross(n, float3(t.x, t.y, t.z)).z < 0.f);
    // A height list of the wrong size makes nothing.
    CHECK(MakeTerrainTiles(shape, std::vector<float>(10, 0.f)).empty());
}

TEST_CASE("Terrain: layers become the Terrain shader's engine-filled properties, eight at most")
{
    Json::Value layers(Json::arrayValue);
    for (int i = 0; i < 10; ++i)
    {
        Json::Value layer(Json::objectValue);
        layer["id"] = "l" + std::to_string(i);
        layer["color"] = i == 1 ? "0123456789abcdef0123456789abcdef" : "";
        layer["weight"] = "not a guid";
        layer["tiling"] = 2.f + float(i);
        layer["heightBlend"] = 3.f;   // (clamped to 1)
        layers.append(layer);
    }
    int dropped = 0;
    const Json::Value settings = TerrainLayerSettings(layers, 800.f, 600.f, &dropped);
    CHECK(dropped == 2);
    CHECK(settings["LayerCount"].asInt() == kTerrainLayers);
    CHECK(settings["TerrainWidth"].asFloat() == doctest::Approx(800.f));
    CHECK(settings["TerrainLength"].asFloat() == doctest::Approx(600.f));
    CHECK(settings["Layer1ColorMap"].asString() == "0123456789abcdef0123456789abcdef");
    CHECK(settings["Layer0ColorMap"].asString().empty());
    CHECK(settings["Layer0WeightMap"].asString().empty());
    CHECK(settings["Layer3Tiling"].asFloat() == doctest::Approx(5.f));
    CHECK(settings["Layer2HeightBlend"].asFloat() == doctest::Approx(1.f));
    CHECK(settings["Layer7ParallaxDepth"].asFloat() == doctest::Approx(0.f));
    CHECK_FALSE(settings.isMember("Layer8ColorMap"));
    // Every name is one of the shader's properties.
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"T\" model Standard terrain\n", header, errors));
    for (const std::string& name : settings.getMemberNames())
    {
        INFO(name);
        REQUIRE(header.Find(name));
        CHECK(header.Find(name)->engine);
    }
}

TEST_CASE("Terrain shader header: `terrain` adds the layers' properties after the shader's own")
{
    ShaderHeader header;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"Ground\" model Standard terrain\n"
                              "// [Property] float Sharpness = 4 range(1, 16) \"Sharpness\"\n",
        header, errors));
    CHECK(header.terrain);
    REQUIRE(header.properties.size() == 1 + 3 + size_t(kTerrainLayers * kTerrainLayerFieldCount));
    CHECK(header.properties[0].name == "Sharpness");
    CHECK_FALSE(header.properties[0].engine);
    CHECK(header.properties[1].name == "LayerCount");
    CHECK(header.properties[2].name == "TerrainWidth");
    CHECK(header.properties[3].name == "TerrainLength");
    CHECK(header.properties[4].name == "Layer0ColorMap");
    CHECK(header.properties[4].srgb);
    CHECK(header.Find("Layer0NormalMap")->fallback == TextureFallback::FlatNormal);
    CHECK(header.Find("Layer5WeightMap")->fallback == TextureFallback::Black);
    CHECK(header.Find("Layer5Tiling")->type == ShaderPropertyType::Float);
    // As surface/Terrain.hlsli reads them: the size right after LayerCount, layer 0 three words after
    // it, each layer nine words after the one before (TERRAIN_LAYER_WORDS); and it all fits.
    std::vector<uint32_t> words;
    REQUIRE(PropertyWords(header, words));
    CHECK(words[2] == words[1] + 1);
    CHECK(words[3] == words[1] + 2);
    CHECK(words[4] == words[1] + 3);
    for (int layer = 1; layer < kTerrainLayers; ++layer)
        CHECK(words[size_t(4 + layer * kTerrainLayerFieldCount)] - words[size_t(4 + (layer - 1) * kTerrainLayerFieldCount)] == 9u);
    // The generated binding names where they are, and leaves the engine's properties unnamed.
    SurfaceShader shader{ "library/Ground.surface.hlsl", header, "" };
    const std::string generated = GenerateSurfaceShaders({ shader });
    CHECK(generated.find("#define TerrainLayers MakeTerrainLayers(" + std::to_string(words[1]) + ")") != std::string::npos);
    CHECK(generated.find("#define Layer0ColorMap") == std::string::npos);
    CHECK(generated.find("#define Sharpness") != std::string::npos);

    // Only on the Standard model, without cutout, lean or deform; its own names can't start "Layer".
    CHECK_FALSE(ParseShaderHeader("// [Shader] name \"G\" model Translucent terrain\n", header, errors));
    CHECK_FALSE(ParseShaderHeader("// [Shader] name \"G\" model Standard terrain deform\n", header, errors));
    errors.clear();
    CHECK_FALSE(ParseShaderHeader("// [Shader] name \"G\" model Standard terrain\n// [Property] float LayerTint = 1 \"Tint\"\n", header, errors));
}

TEST_CASE("Terrain component: Unity's sizes, one Ground layer, lists checked and filled in")
{
    const ValueType* type = FindValueType("Terrain");
    REQUIRE(type);
    const Json::Value fields = WithDefaults(*type, Json::Value(Json::objectValue));
    CHECK(fields["width"].asFloat() == doctest::Approx(1000.f));
    CHECK(fields["height"].asFloat() == doctest::Approx(600.f));
    CHECK(fields["heightResolution"].asString() == "1025");   // (the default since 2026-10-18; Unity's is 513)
    CHECK(fields["splatResolution"].asString() == "512");
    CHECK(fields["detailResolution"].asString() == "1024");
    CHECK(fields["heightSteps"].isArray());
    CHECK(fields["heightSteps"].size() == 0);
    REQUIRE(fields["layers"].size() == 1);
    CHECK(fields["layers"][0]["name"].asString() == "Ground");
    CHECK(fields["layers"][0]["id"].asString() == "ground");   // (the same every time)
    CHECK(fields["layers"][0]["tiling"].asFloat() == doctest::Approx(4.f));
    CHECK(fields["data"].asString().empty());
    CHECK(HoldsShaderSettings(*type));

    // A list is an array of objects whose known fields fit.
    std::string error;
    Json::Value good = Json::Value(Json::arrayValue);
    Json::Value step(Json::objectValue);
    step["type"] = "Heightmap";
    step["strength"] = 0.5;
    good.append(step);
    CHECK(CheckValueField(*type, "heightSteps", good, error));
    CHECK_FALSE(CheckValueField(*type, "heightSteps", Json::Value(3), error));
    Json::Value notObjects(Json::arrayValue);
    notObjects.append(3);
    CHECK_FALSE(CheckValueField(*type, "heightSteps", notObjects, error));
    CHECK(error.find("entry 1") != std::string::npos);
    // One unreadable entry field, or a step type a newer engine added, doesn't lose the list: each
    // entry is mended on its own (the unknown type kept, for the terrain to skip that step).
    Json::Value odd = good;
    odd[0]["type"] = "Volcano";
    odd[0]["texture"] = "not a guid";
    odd.append(step);
    CHECK(CheckValueField(*type, "heightSteps", odd, error));
    Json::Value oddFields(Json::objectValue);
    oddFields["heightSteps"] = odd;
    const Json::Value mended = ListField(*type, oddFields, "heightSteps");
    REQUIRE(mended.size() == 2);
    CHECK(mended[0]["type"].asString() == "Volcano");
    CHECK(mended[0]["texture"].asString().empty());
    CHECK(mended[0]["strength"].asFloat() == doctest::Approx(0.5f));

    // Reading fills in each entry's missing fields and gives an id to one without.
    Json::Value written(Json::objectValue);
    written["heightSteps"] = good;
    const Json::Value steps = ListField(*type, written, "heightSteps");
    REQUIRE(steps.size() == 1);
    CHECK(steps[0]["strength"].asFloat() == doctest::Approx(0.5f));
    CHECK(steps[0]["offset"].asFloat() == doctest::Approx(0.f));
    CHECK(steps[0]["texture"].asString().empty());
    CHECK(steps[0]["id"].asString() == "entry1");

    // A new entry: defaults and a fresh id each time.
    const ValueField* layersField = FindValueField(*type, "layers");
    REQUIRE(layersField);
    const Json::Value a = NewListEntry(*layersField), b = NewListEntry(*layersField);
    CHECK(a["id"].asString() != b["id"].asString());
    CHECK(a["heightBlend"].asFloat() == doctest::Approx(0.5f));
}

TEST_CASE("Terrain on a prefab: an instance's Layers override as a whole, undo goes back; the Inspector's fields")
{
    const Guid prefabGuid = Guid::Parse("7e44a0b1c2d34e5f8a9b0c1d2e3f4a5b").value();
    PrefabFileData prefab;
    PrefabEntityData root;
    root.id = "a1b2c3d4";
    root.name = "Terrain";
    ComponentData terrain{ "Terrain#7a7a" };
    terrain.fields = WithDefaults(*FindValueType("Terrain"), Json::Value(Json::objectValue));
    root.components.push_back(terrain);
    prefab.entities.push_back(root);
    SceneWorld world;
    SceneDocument document{ world };
    EditorScene scene{ world, document };
    CommandHistory history;
    document.SetPrefab(prefabGuid, "Terrain.prefab", prefab);
    const flecs::entity a = document.AddInstance(prefabGuid, float3(0.f));
    const flecs::entity b = document.AddInstance(prefabGuid, float3(2000.f, 0.f, 0.f));
    REQUIRE(a.try_get<Terrain>());
    CHECK(a.get<Terrain>().heightResolution == 1025);   // (the default since 2026-10-18)
    CHECK(a.get<Terrain>().layers.size() == 1);

    // Two layers on instance a only: one override of the whole list, through the editor's command.
    Json::Value layers = a.get<Terrain>().layers;
    Json::Value rock = NewListEntry(*FindValueField(*FindValueType("Terrain"), "layers"));
    rock["name"] = "Rock";
    layers.append(rock);
    const std::string id = document.AddressOf(a);
    REQUIRE(history.Execute(std::make_unique<OverrideCommand>(
                                std::vector<OverrideCommand::Change>{ { id, "Terrain#7a7a", "layers", layers } }, "Layers"),
        scene));
    CHECK(a.get<Terrain>().layers.size() == 2);
    CHECK(a.get<Terrain>().layers[1]["name"].asString() == "Rock");
    CHECK(b.get<Terrain>().layers.size() == 1);
    history.Undo(scene);
    CHECK(a.get<Terrain>().layers.size() == 1);
    history.Redo(scene);
    CHECK(a.get<Terrain>().layers.size() == 2);
    // A list that doesn't fit is refused.
    std::string error;
    CHECK_FALSE(document.SetOverride(a, "Terrain#7a7a", "layers", Json::Value("rock"), error));

    // The Inspector: the lists as List fields with their entries' fields; the data file's name hidden.
    const std::vector<ComponentView> view = InspectInstance(a, nullptr);
    REQUIRE(view.size() == 1);
    CHECK(view[0].label == "Terrain");
    bool sawLayers = false, sawSteps = false, sawData = false;
    for (const FieldView& field : view[0].fields)
    {
        sawData = sawData || field.name == "data";
        if (field.name == "layers")
        {
            sawLayers = true;
            CHECK(field.kind == FieldKind::List);
            CHECK(field.overridden);
            CHECK(field.value.size() == 2);
            REQUIRE(field.spec);
            REQUIRE(field.spec->entries);
            CHECK(std::string(field.spec->entryLabel) == "Layer");
        }
        if (field.name == "heightSteps")
        {
            sawSteps = true;
            CHECK(field.kind == FieldKind::List);
            CHECK_FALSE(field.overridden);
        }
    }
    CHECK(sawLayers);
    CHECK(sawSteps);
    CHECK_FALSE(sawData);
    bool addable = false;
    for (const auto& [type, label] : AddableComponents())
        addable = addable || type == "Terrain";
    CHECK(addable);
}

TEST_CASE("Hierarchy > Create > Terrain, Water, Point Light: a Group with the component, one undo step")
{
    SceneWorld world;
    SceneDocument document{ world };
    EditorScene scene{ world, document };
    CommandHistory history;
    const Guid group = BuiltinPrefabGuid(kGroupPrefab);
    for (const auto& [type, name] : std::vector<std::pair<std::string, std::string>>{
             { "Terrain", "Terrain" }, { "Water", "Water" }, { "PointLight", "Point Light" }, { "SpotLight", "Spot Light" } })
    {
        INFO(type);
        auto command = std::make_unique<CreateObjectCommand>(group, type, UniqueInstanceName(document, name));
        const CreateObjectCommand* created = command.get();
        REQUIRE(history.Execute(std::move(command), scene));
        const std::string id = created->PlacedId();
        flecs::entity made = document.FindInstance(id);
        REQUIRE(made);
        CHECK(SceneDocument::NameOf(made) == name);
        CHECK(scene.Selection() == std::vector<std::string>{ id });
        CHECK(SceneDocument::AddedComponents(made).size() == 1);
        if (type == "Terrain")
        {
            REQUIRE(made.try_get<Terrain>());
            CHECK(made.get<Terrain>().layers.size() == 1);   // (at its defaults: Ground)
        }
        if (type == "Water")
        {
            REQUIRE(made.try_get<Water>());
            CHECK(made.get<Water>().mode == Water::Mode::Ocean);   // (the default since 2026-10-17)
        }
        // One undo takes away both the Group and its component; redo brings back the same.
        REQUIRE(history.Undo(scene));
        CHECK_FALSE(document.FindInstance(id));
        REQUIRE(history.Redo(scene));
        made = document.FindInstance(id);
        REQUIRE(made);
        CHECK(SceneDocument::AddedComponents(made).size() == 1);
    }
    CHECK(document.InstanceCount() == 4);
}

TEST_CASE("Terrain noise: the same seed gives the same ground; another seed, other ground; 0 to 1; the styles differ")
{
    NoiseSettings settings;
    settings.seed = 7;
    settings.size = 100.f;
    // The same on every call (no hidden state), and not the same for another seed.
    CHECK(TerrainNoise(settings, 123.4f, 567.8f) == TerrainNoise(settings, 123.4f, 567.8f));
    NoiseSettings other = settings;
    other.seed = 8;
    int differ = 0;
    float lo = 1.f, hi = 0.f;
    for (int i = 0; i < 400; ++i)
    {
        const float x = float(i % 20) * 37.f, z = float(i / 20) * 41.f;
        const float a = TerrainNoise(settings, x, z);
        lo = std::min(lo, a);
        hi = std::max(hi, a);
        differ += std::abs(a - TerrainNoise(other, x, z)) > 0.01f;
        CHECK(a >= 0.f);
        CHECK(a <= 1.f);
    }
    CHECK(differ > 300);
    CHECK(hi - lo > 0.3f);   // (it varies: hills, not a plateau)
    // Smooth: neighbours a centimetre apart barely differ.
    CHECK(std::abs(TerrainNoise(settings, 50.f, 50.f) - TerrainNoise(settings, 50.01f, 50.f)) < 0.01f);
    // Ridged and Billow aren't Fractal; warp moves it.
    NoiseSettings ridged = settings, billow = settings, warped = settings;
    ridged.style = NoiseStyle::Ridged;
    billow.style = NoiseStyle::Billow;
    warped.warp = 0.8f;
    int ridgedDiffers = 0, billowDiffers = 0, warpDiffers = 0;
    for (int i = 0; i < 100; ++i)
    {
        const float x = float(i) * 13.f, z = float(i) * 7.f;
        const float plain = TerrainNoise(settings, x, z);
        ridgedDiffers += std::abs(plain - TerrainNoise(ridged, x, z)) > 0.01f;
        billowDiffers += std::abs(plain - TerrainNoise(billow, x, z)) > 0.01f;
        warpDiffers += std::abs(plain - TerrainNoise(warped, x, z)) > 0.01f;
    }
    CHECK(ridgedDiffers > 80);
    CHECK(billowDiffers > 80);
    CHECK(warpDiffers > 80);
}

TEST_CASE("Terrain steps: noise in metres keeps its shape at another resolution; blends; terraces")
{
    TerrainShape shape;
    shape.width = shape.length = 512.f;
    shape.height = 100.f;
    HeightStep noise;
    noise.kind = HeightStepKind::Noise;
    noise.noise.seed = 3;
    noise.noise.size = 200.f;
    noise.strength = 0.5f;
    shape.resolution = 257;
    const std::vector<float> coarse = BuildTerrainHeights(shape, { noise });
    shape.resolution = 513;
    const std::vector<float> fine = BuildTerrainHeights(shape, { noise });
    // The same point (x = z = 256 m) at both: sample 128 of 257, 256 of 513.
    CHECK(coarse[128 * 257 + 128] == doctest::Approx(fine[256 * 513 + 256]));
    for (float h : fine)
    {
        CHECK(h >= 0.f);
        CHECK(h <= 50.f + 1e-3f);   // (Strength 0.5 of 100 m)
    }

    // Blends against a flat 30 m: Add raises, Subtract lowers, Max keeps the higher, Min the lower.
    shape.resolution = 33;
    HeightStep base;
    base.offset = 30.f;
    const std::vector<float> plain = BuildTerrainHeights(shape, { noise });
    auto with = [&](HeightBlend blend) {
        HeightStep step = noise;
        step.blend = blend;
        return BuildTerrainHeights(shape, { base, step });
    };
    const std::vector<float> added = with(HeightBlend::Add), subtracted = with(HeightBlend::Subtract);
    const std::vector<float> highest = with(HeightBlend::Max), lowest = with(HeightBlend::Min);
    for (size_t i = 0; i < plain.size(); ++i)
    {
        CHECK(added[i] == doctest::Approx(std::min(30.f + plain[i], 100.f)));
        CHECK(subtracted[i] == doctest::Approx(std::max(30.f - plain[i], 0.f)));
        CHECK(highest[i] == doctest::Approx(std::max(30.f, plain[i])));
        CHECK(lowest[i] == doctest::Approx(std::min(30.f, plain[i])));
    }

    // Terraces: sharp ones sit on flat treads (heights near a multiple of the spacing), the riser
    // between; none at Amount 0; the height so far is what they reshape.
    CHECK(TerraceHeight(23.f, 10.f, 1.f, 1.f) == doctest::Approx(20.f));          // on the tread
    CHECK(TerraceHeight(29.95f, 10.f, 1.f, 1.f) > 20.f);                          // the riser up to 30
    CHECK(TerraceHeight(23.f, 10.f, 0.7f, 0.f) == doctest::Approx(23.f));
    CHECK(TerraceHeight(40.f, 10.f, 0.7f, 1.f) == doctest::Approx(40.f));         // a step's edge stays put
    HeightStep terraces;
    terraces.kind = HeightStepKind::Terraces;
    terraces.spacing = 10.f;
    terraces.sharpness = 1.f;
    const std::vector<float> stepped = BuildTerrainHeights(shape, { noise, terraces });
    int onTread = 0;
    for (float h : stepped)
        onTread += std::abs(h - 10.f * std::round(h / 10.f)) < 0.5f;
    CHECK(onTread > int(stepped.size()) * 9 / 10);
}

TEST_CASE("Height steps: each type shows its own fields; a Noise step reaches the terrain's tiles")
{
    const ValueType* type = FindValueType("Terrain");
    REQUIRE(type);
    const ValueField* steps = FindValueField(*type, "heightSteps");
    REQUIRE(steps);
    REQUIRE(steps->entries);
    auto shown = [&](const char* stepType, const char* field) {
        Json::Value entry = NewListEntry(*steps);
        entry["type"] = stepType;
        for (const ValueField& sub : *steps->entries)
            if (std::string(sub.name) == field)
                return EntryFieldShown(*steps, sub, entry);
        FAIL("no field " << field);
        return false;
    };
    CHECK(shown("Heightmap", "texture"));
    CHECK_FALSE(shown("Heightmap", "seed"));
    CHECK(shown("Noise", "seed"));
    CHECK(shown("Noise", "blend"));
    CHECK(shown("Noise", "noiseStrength"));
    CHECK_FALSE(shown("Noise", "strength"));
    CHECK_FALSE(shown("Heightmap", "noiseStrength"));
    CHECK_FALSE(shown("Noise", "texture"));
    CHECK(shown("Terraces", "spacing"));
    CHECK_FALSE(shown("Terraces", "blend"));
    CHECK_FALSE(shown("Terraces", "strength"));
    CHECK(shown("Terraces", "type"));
    // A new entry is a Heightmap at Add, with the noise's defaults waiting.
    const Json::Value fresh = NewListEntry(*steps);
    CHECK(fresh["type"].asString() == "Heightmap");
    CHECK(fresh["blend"].asString() == "Add");
    CHECK(fresh["octaves"].asInt() == 6);

    // A Terrain with a Noise step then Terraces: hilly, on treads.
    const test::TempFolder temp;
    std::string error;
    std::optional<Project> project = Project::Create(temp.Path() / "Noise", error);
    REQUIRE(project);
    AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
    assets.Refresh();
    ProjectContent::ClearTerrainTiles();
    SceneWorld world;
    flecs::entity entity = world.CreateEntity("Hills", Transform{});
    Json::Value fields(Json::objectValue);
    fields["width"] = 512.0;
    fields["length"] = 512.0;
    fields["height"] = 100.0;
    fields["heightResolution"] = "129";
    Json::Value noise = NewListEntry(*steps);
    noise["type"] = "Noise";
    noise["style"] = "Ridged";
    noise["seed"] = 42;
    noise["size"] = 200.0;
    noise["noiseStrength"] = 20.0;   // (all of the Height)
    Json::Value terraces = NewListEntry(*steps);
    terraces["type"] = "Terraces";
    terraces["spacing"] = 10.0;
    terraces["sharpness"] = 1.0;
    fields["heightSteps"].append(noise);
    fields["heightSteps"].append(terraces);
    type->set(entity, fields, true);
    world.UpdateTransforms();
    ProjectContent content(*project, assets);
    Content made;
    RenderVariants variants;
    content.CollectRenderMeshes(world, variants, made);
    CHECK(content.warnings.empty());
    REQUIRE(made.terrains.size() == 1);
    const Content::TerrainSource& source = made.terrains.begin()->second;
    const TerrainTileSet* set = ProjectContent::FindTerrainTiles(source.stepsKey, source.data);
    REQUIRE(set);
    float lo = 1e9f, hi = -1e9f;
    int onTread = 0;
    for (float h : set->heights)
    {
        lo = std::min(lo, h);
        hi = std::max(hi, h);
        onTread += std::abs(h - 10.f * std::round(h / 10.f)) < 0.5f;
    }
    CHECK(hi - lo > 20.f);
    CHECK(onTread > int(set->heights.size()) * 9 / 10);
    // Another seed: another key (the tiles made again), other ground.
    Json::Value reseeded = fields;
    reseeded["heightSteps"][0]["seed"] = 43;
    const uint64_t before = content.TerrainGeometryKey(entity.get<Terrain>());
    type->set(entity, reseeded, true);
    CHECK(content.TerrainGeometryKey(entity.get<Terrain>()) != before);
    ProjectContent::ClearTerrainTiles();
}

TEST_CASE("A Noise step's Strength: 1 is a twentieth of the Height; an older step's strength is read as it was")
{
    CHECK(kNoiseStrengthUnit == 0.05f);
    const ValueType* type = FindValueType("Terrain");
    REQUIRE(type);
    const ValueField* steps = FindValueField(*type, "heightSteps");
    REQUIRE(steps);
    // Before 2026-11-03 a noise step's height was "strength" (0.05: the new 1).
    Json::Value old(Json::arrayValue);
    Json::Value entry(Json::objectValue);
    entry["id"] = "a";
    entry["type"] = "Noise";
    entry["strength"] = 0.5;
    old.append(entry);
    const Json::Value mended = MendList(*steps, old);
    REQUIRE(mended.size() == 1);
    CHECK(mended[0]["noiseStrength"].asDouble() == doctest::Approx(10.0));
    // A new noise step: Strength 1.
    Json::Value fresh = NewListEntry(*steps);
    CHECK(fresh["noiseStrength"].asDouble() == 1.0);
    // A heightmap's keeps its own strength.
    entry["type"] = "Heightmap";
    old[0] = entry;
    CHECK(MendList(*steps, old)[0]["strength"].asDouble() == 0.5);
}

TEST_CASE("Terrain noise: every style spreads over nearly 0 to 1, at any Octaves and Roughness; detail finer than the samples is left out")
{
    for (NoiseStyle style : { NoiseStyle::Fractal, NoiseStyle::Ridged, NoiseStyle::Billow })
        for (int octaves : { 1, 6, 12 })
            for (float roughness : { 0.3f, 0.8f })
            {
                NoiseSettings settings;
                settings.style = style;
                settings.seed = 11;
                settings.size = 10.f;
                settings.octaves = octaves;
                settings.roughness = roughness;
                std::vector<float> values;
                for (int i = 0; i < 200; ++i)
                    for (int j = 0; j < 200; ++j)
                        values.push_back(TerrainNoise(settings, float(i) * 0.73f, float(j) * 0.69f));
                std::sort(values.begin(), values.end());
                INFO("style " << int(style) << ", octaves " << octaves << ", roughness " << roughness);
                CHECK(values[values.size() / 100] < 0.2f);        // (the lowest 1 in 100: near the bottom)
                CHECK(values[values.size() * 99 / 100] > 0.8f);   // (the highest: near the top)
            }
    // Never cut flat: one octave of Ridged keeps its crests (no plateau of samples at the top).
    {
        NoiseSettings ridged;
        ridged.style = NoiseStyle::Ridged;
        ridged.octaves = 1;
        ridged.size = 10.f;
        int atTop = 0;
        for (int i = 0; i < 100; ++i)
            for (int j = 0; j < 100; ++j)
                atTop += TerrainNoise(ridged, float(i) * 0.73f, float(j) * 0.69f) > 0.999f;
        CHECK(atTop == 0);
    }
    // With samples 50 m apart, a 100 m noise's octaves finer than 100 m are left out: the same as 1 octave.
    NoiseSettings fine;
    fine.size = 100.f;
    fine.octaves = 8;
    fine.spacing = 50.f;
    NoiseSettings one = fine;
    one.octaves = 1;
    one.spacing = 0.f;
    CHECK(TerrainNoise(fine, 123.f, 456.f) == doctest::Approx(TerrainNoise(one, 123.f, 456.f)));
    // The same terrain twice (built on several threads): exactly the same.
    TerrainShape shape;
    shape.resolution = 257;
    HeightStep noise;
    noise.kind = HeightStepKind::Noise;
    noise.noise.warp = 0.5f;
    CHECK(BuildTerrainHeights(shape, { noise }) == BuildTerrainHeights(shape, { noise }));
}

TEST_CASE("Terrain tiles: KeepTerrainTiles keeps the sets in use (a shared one, the one without data) and drops the rest")
{
    const test::TempFolder temp;
    std::string error;
    std::optional<Project> project = Project::Create(temp.Path() / "Keep", error);
    REQUIRE(project);
    AssetDatabase assets(project->AssetsFolder(), project->CacheFolder() / "AssetHashes.json");
    assets.Refresh();
    ProjectContent::ClearTerrainTiles();
    SceneWorld world;
    const ValueType* type = FindValueType("Terrain");
    REQUIRE(type);
    std::vector<flecs::entity> terrains;
    for (int i = 0; i < 8; ++i)
    {
        Json::Value fields(Json::objectValue);
        fields["heightResolution"] = "129";
        fields["height"] = 100.0 + i;   // (each its own steps key)
        flecs::entity entity = world.CreateEntity("T" + std::to_string(i), Transform{});
        type->set(entity, fields, true);
        terrains.push_back(entity);
    }
    world.UpdateTransforms();
    ProjectContent content(*project, assets);
    Content made;
    RenderVariants variants;
    content.CollectRenderMeshes(world, variants, made);
    REQUIRE(made.terrains.size() == 8);
    // Only the first two are said to be in use: both kept, plus at most 4 others.
    std::vector<std::pair<uint64_t, std::string>> inUse;
    for (int i = 0; i < 2; ++i)
    {
        const Content::TerrainSource& source = made.terrains.at(terrains[size_t(i)].id());
        inUse.push_back({ source.stepsKey, source.data });
    }
    ProjectContent::KeepTerrainTiles(inUse);
    for (const auto& [key, data] : inUse)
        CHECK(ProjectContent::FindTerrainTiles(key, data) != nullptr);
    int left = 0;
    for (const auto& [owner, source] : made.terrains)
        left += ProjectContent::FindTerrainTiles(source.stepsKey, source.data) != nullptr;
    CHECK(left == 2 + 4);
    ProjectContent::ClearTerrainTiles();
}
