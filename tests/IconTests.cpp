// RayEngine - tests: the editor's icons (editor/IconKinds.h, EditorIcons.generated.h; 2026-11-18).
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "editor/EditorIcons.generated.h"
#include "editor/IconKinds.h"
#include "scene/ComponentReflection.h"
#include "scene/SceneDocument.h"
#include "scene/SceneFiles.h"

#include <map>

#include <string>

using namespace ray;

TEST_CASE("Icons: each kind of asset has its icon; files the engine doesn't import by their extension")
{
    CHECK(IconFor(AssetType::Scene, "Main.scene") == Icon::Scene);
    CHECK(IconFor(AssetType::Prefab, "Rock.prefab") == Icon::Prefab);
    CHECK(IconFor(AssetType::Material, "M.material") == Icon::Material);
    CHECK(IconFor(AssetType::Texture, "T.png") == Icon::Texture);
    CHECK(IconFor(AssetType::Mesh, "SM.fbx") == Icon::Mesh);
    CHECK(IconFor(AssetType::Mesh, "Player.fbx", true) == Icon::AnimatedMesh);
    CHECK(IconFor(AssetType::Sound, "Wind.ogg") == Icon::Sound);
    CHECK(IconFor(AssetType::Shader, "Glow.surface.hlsl") == Icon::Shader);
    CHECK(IconFor(AssetType::Theme, "Menu.theme") == Icon::Theme);
    CHECK(IconFor(AssetType::Font, "Inter.ttf") == Icon::Font);
    CHECK(IconFor(AssetType::Other, "Code/PlayerMove.cpp") == Icon::Script);
    CHECK(IconFor(AssetType::Other, "Code/Player.H") == Icon::Script);
    CHECK(IconFor(AssetType::Other, "LICENSE.txt") == Icon::Text);
    CHECK(IconFor(AssetType::Other, "README.md") == Icon::Text);
    CHECK(IconFor(AssetType::Other, "LICENSE") == Icon::Text);
    CHECK(IconFor(AssetType::Other, "Mesh.bin") == Icon::None);
}

TEST_CASE("Icons: the drawn shapes are the ones the editor names, in its order, each with something to draw")
{
    // (tools/icons/make_icons.py writes them: run it again after changing an icon or the list.)
    REQUIRE(sizeof(icons::kShapes) / sizeof(icons::kShapes[0]) == size_t(Icon::None));
    const int strokes = int(sizeof(icons::kStrokes) / sizeof(icons::kStrokes[0]));
    const int points = int(sizeof(icons::kPoints) / sizeof(float) / 2);
    for (int i = 0; i < int(Icon::None); ++i)
    {
        const icons::Shape& shape = icons::kShapes[i];
        CHECK(std::string(shape.name) == IconName(Icon(i)));
        CHECK(shape.strokes + shape.dots + shape.circles > 0);
        CHECK(shape.firstStroke + shape.strokes <= strokes);
        for (int s = shape.firstStroke; s < shape.firstStroke + shape.strokes; ++s)
        {
            CHECK(icons::kStrokes[s].count >= 2);
            CHECK(icons::kStrokes[s].first + icons::kStrokes[s].count <= points);
        }
    }
    for (int p = 0; p < points * 2; ++p)
    {
        CHECK(icons::kPoints[p] >= -0.5f);
        CHECK(icons::kPoints[p] <= 24.5f);
    }
}

TEST_CASE("Icons: an object shows its first component's icon; with only a Transform, Group or Marker")
{
    CHECK(ComponentIcon("PointLight") == Icon::Lightbulb);
    CHECK(ComponentIcon("StaticMesh") == Icon::Mesh);
    CHECK(ComponentIcon("SoundSource") == Icon::Sound);
    // The Atmosphere components share a cloud; every post effect the sliders, every UI one its icon.
    CHECK(ComponentIcon("Sky") == Icon::Sky);
    CHECK(ComponentIcon("Clouds") == Icon::Sky);
    CHECK(ComponentIcon("HeightFog") == Icon::Sky);
    CHECK(ComponentIcon("Wind") == Icon::Sky);
    CHECK(ComponentIcon("Water") == Icon::Water);
    CHECK(ComponentIcon("Terrain") == Icon::Terrain);
    // A Material Preview: the material icon, though its sphere's Static Mesh comes first (2026-11-22).
    CHECK(ObjectIcon({ "StaticMesh", "MaterialSlots", "Collider", "MaterialPreview" }, false, false) == Icon::Material);
    CHECK(ComponentIcon("Bloom") == Icon::PostProcessing);
    CHECK(ComponentIcon("LensFlare") == Icon::PostProcessing);
    CHECK(ComponentIcon("Button") == Icon::Ui);
    CHECK(ComponentIcon("NotAComponent") == Icon::None);
    // Every component Add Component offers has one, but those never alone on an object.
    CHECK(ComponentIcon("MaterialSlots") == Icon::None);
    CHECK(ComponentIcon("Collider") == Icon::None);
    CHECK(ComponentIcon("Rigidbody") == Icon::None);
    CHECK(ComponentIcon("Saved") == Icon::None);
    for (const auto& [type, label] : AddableComponents())
    {
        CAPTURE(type);
        if (type != "MaterialSlots" && type != "Collider" && type != "Rigidbody" && type != "Saved")
            CHECK(ComponentIcon(type) != Icon::None);
    }

    CHECK(ObjectIcon({ "Bloom", "Sky" }, false, false) == Icon::PostProcessing);   // (the first)
    // An engine component's icon before a project's own, wherever each comes; the code icon with only that.
    CHECK(FirstComponentIcon({ Icon::Script, Icon::None, Icon::Sun }) == Icon::Sun);
    CHECK(FirstComponentIcon({ Icon::Sun, Icon::Script }) == Icon::Sun);
    CHECK(FirstComponentIcon({ Icon::Script, Icon::Sky, Icon::Sun }) == Icon::Sky);
    CHECK(FirstComponentIcon({ Icon::None, Icon::Script }) == Icon::Script);
    CHECK(FirstComponentIcon({ Icon::None }) == Icon::None);
    CHECK(FirstComponentIcon({}) == Icon::None);
    CHECK(ObjectIcon({ "NotAComponent", "Terrain" }, false, true) == Icon::Terrain);
    CHECK(ObjectIcon({}, false, true) == Icon::Group);
    CHECK(ObjectIcon({}, false, false) == Icon::Marker);
    CHECK(ObjectIcon({ "StaticMesh" }, false, false) == Icon::Mesh);   // (an Empty with a mesh on it)
}

TEST_CASE("Icons: a prefab instance shows its first component's icon but its mesh's, else the prefab icon")
{
    CHECK(ObjectIcon({ "StaticMesh", "MaterialSlots" }, true, false) == Icon::Prefab);
    CHECK(ObjectIcon({ "StaticMesh", "MaterialSlots", "PointLight" }, true, true) == Icon::Lightbulb);
    CHECK(ObjectIcon({ "StaticMesh", "Collider", "Rigidbody" }, true, false) == Icon::Prefab);
    CHECK(ObjectIcon({ "Collider", "MaterialSlots", "StaticMesh" }, false, false) == Icon::Mesh);   // (static mesh takes priority)
    CHECK(ObjectIcon({}, true, true) == Icon::Prefab);   // (children don't make a prefab a Group)
}

TEST_CASE("An instance's added components are listed Static Mesh and Materials first, as a prefab's")
{
    // (2026-11-18: an Empty with a mesh, materials and a collider listed the Collider first,
    // alphabetically, and showed its icon.)
    const std::map<std::string, Json::Value> added = {
        { "Collider#aa01", Json::Value() }, { "MaterialSlots#aa02", Json::Value() }, { "StaticMesh#aa03", Json::Value() },
        { "Bloom#aa04", Json::Value() } };
    const std::vector<std::string> order = SceneDocument::AddedComponentOrder(added);
    REQUIRE(order.size() == 4);
    CHECK(order[0] == "StaticMesh#aa03");
    CHECK(order[1] == "MaterialSlots#aa02");
    CHECK(order[2] == "Bloom#aa04");
    CHECK(order[3] == "Collider#aa01");
    std::vector<std::string> types;
    for (const std::string& id : order)
        types.push_back(ComponentData{ id }.Type());
    CHECK(ObjectIcon(types, false, false) == Icon::Mesh);
}

TEST_CASE("Explorer search: by text, by kind from the menu, or t:kind typed")
{
    CHECK(AssetMatchesSearch("Props/Rock.prefab", AssetType::Prefab, "", Icon::None));
    CHECK(AssetMatchesSearch("Props/Rock.prefab", AssetType::Prefab, "ROCK", Icon::None));   // (case ignored)
    CHECK(!AssetMatchesSearch("Props/Rock.prefab", AssetType::Prefab, "tree", Icon::None));
    // The menu's kind.
    CHECK(AssetMatchesSearch("Props/Rock.prefab", AssetType::Prefab, "", Icon::Prefab));
    CHECK(!AssetMatchesSearch("Props/Rock.fbx", AssetType::Mesh, "", Icon::Prefab));
    CHECK(AssetMatchesSearch("Props/Rock.fbx", AssetType::Mesh, "rock", Icon::Mesh));
    // Typed: the kind, plurals, and words together.
    CHECK(AssetMatchesSearch("Props/Rock.prefab", AssetType::Prefab, "t:prefab", Icon::None));
    CHECK(AssetMatchesSearch("Props/Rock.prefab", AssetType::Prefab, "t:prefabs rock", Icon::None));
    CHECK(!AssetMatchesSearch("Props/Rock.prefab", AssetType::Prefab, "t:prefab tree", Icon::None));
    CHECK(!AssetMatchesSearch("Props/Rock.fbx", AssetType::Mesh, "rock t:prefab", Icon::None));
    CHECK(AssetMatchesSearch("Props/Rock.fbx", AssetType::Mesh, "T:MESH", Icon::None));
    CHECK(AssetMatchesSearch("Audio/Wind.wav", AssetType::Sound, "t:sound", Icon::None));
    CHECK(AssetMatchesSearch("Code/Move.cpp", AssetType::Other, "t:code", Icon::None));
    CHECK(AssetMatchesSearch("README.md", AssetType::Other, "t:text", Icon::None));
    CHECK(AssetMatchesSearch("Look.theme", AssetType::Theme, "t:themes", Icon::None));
    CHECK(!AssetMatchesSearch("Props/Rock.prefab", AssetType::Prefab, "t:nonsense", Icon::None));
    // Every kind the menu offers has a name and is found typed.
    for (const Icon kind : SearchKinds())
        CHECK(std::string(SearchKindName(kind)) != "All Types");
}

TEST_CASE("Inspector: which fields a copied value can be pasted into (Copy Value, Paste Value)")
{
    // The same kind of value, from any field to any other: a Transform's position into a component's three numbers.
    CHECK(FieldValuesInterchange(FieldKind::Vector, "position", FieldKind::Vector, "offset"));
    CHECK(FieldValuesInterchange(FieldKind::Number, "speed", FieldKind::Number, "intensity"));
    CHECK(FieldValuesInterchange(FieldKind::Colour, "colour", FieldKind::Colour, "tint"));
    CHECK(FieldValuesInterchange(FieldKind::MaterialAsset, "a", FieldKind::MaterialAsset, "b"));
    // Not across kinds (a number isn't a whole number's, three numbers aren't a colour's).
    CHECK_FALSE(FieldValuesInterchange(FieldKind::Number, "speed", FieldKind::Whole, "count"));
    CHECK_FALSE(FieldValuesInterchange(FieldKind::Vector, "position", FieldKind::Colour, "colour"));
    CHECK_FALSE(FieldValuesInterchange(FieldKind::MeshAsset, "mesh", FieldKind::MaterialAsset, "material"));
    // A choice, a shader, a list, a bone, an object: only the field of the same name (its own list of values).
    CHECK(FieldValuesInterchange(FieldKind::Choice, "mode", FieldKind::Choice, "mode"));
    CHECK_FALSE(FieldValuesInterchange(FieldKind::Choice, "mode", FieldKind::Choice, "falloff"));
    CHECK_FALSE(FieldValuesInterchange(FieldKind::ObjectRef, "target", FieldKind::ObjectRef, "owner"));
    CHECK_FALSE(FieldValuesInterchange(FieldKind::List, "layers", FieldKind::List, "points"));
}

