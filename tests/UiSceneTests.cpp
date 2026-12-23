// RayEngine - game UI from the scene (ui/UiScene): Screens' elements laid out and turned into the
// rectangles drawn, in pixels, back to front.
// Copyright (c) 2026 RayEngine contributors.

#include "scene/ComponentReflection.h"
#include "scene/SceneDocument.h"
#include "scene/SceneFiles.h"
#include "scene/SceneWorld.h"
#include "scene/Components.h"
#include "scene/UiComponents.h"
#include "scene/ValueComponents.h"
#include "ui/UiScene.h"
#include "ui/UiText.h"

#include <fstream>
#include <iterator>

#include <doctest/doctest.h>

using namespace ray;

namespace
{
    PrefabEntityData Entity(const std::string& id, const std::string& parent, std::vector<ComponentData> components)
    {
        PrefabEntityData e;
        e.id = id;
        e.name = id;
        e.parent = parent;
        e.components = std::move(components);
        return e;
    }

    ComponentData Rect(Json::Value fields)
    {
        ComponentData c{ "UiRect#r" + std::to_string(rand() % 100000) };
        for (const std::string& name : fields.getMemberNames())
            c.fields[name] = fields[name];
        return c;
    }
}

TEST_CASE("UI from the scene: a Screen's Panels laid out in pixels, back to front, switched off ones left out")
{
    SceneWorld world;
    SceneDocument document{ world };
    // A HUD: a bar pinned to the bottom right, with two boxes stacked in it.
    Json::Value bar(Json::objectValue);
    bar["width"] = 400.0;
    bar["height"] = 100.0;
    bar["pinX"] = "Right";
    bar["pinY"] = "Bottom";
    bar["x"] = 20.0;
    bar["y"] = 20.0;
    bar["stack"] = "Row";
    bar["gap"] = 10.0;
    Json::Value box(Json::objectValue);
    box["width"] = 100.0;
    box["height"] = 100.0;
    ComponentData panel{ "Panel#p1" };
    panel.fields["colour"] = Json::Value(Json::arrayValue);
    for (int i = 0; i < 3; ++i)
        panel.fields["colour"].append(1.0);
    panel.fields["cornerRadius"] = 8.0;
    PrefabFileData prefab;
    prefab.entities.push_back(Entity("a0b0c0d0", "", { ComponentData{ "Screen#s1" } }));
    prefab.entities.push_back(Entity("b0b0c0d0", "a0b0c0d0", { Rect(bar), panel }));
    prefab.entities.push_back(Entity("c0b0c0d0", "b0b0c0d0", { Rect(box), ComponentData{ "Panel#p2" } }));
    prefab.entities.push_back(Entity("d0b0c0d0", "b0b0c0d0", { Rect(box), ComponentData{ "Panel#p3" } }));
    PrefabEntityData off = Entity("e0b0c0d0", "b0b0c0d0", { Rect(box), ComponentData{ "Panel#p4" } });
    off.active = false;
    prefab.entities.push_back(off);
    const Guid hud = Guid::Generate();
    document.SetPrefab(hud, "Hud.prefab", prefab);
    document.AddInstance(hud, donut::math::float3(0.f));

    // At 4K the points double: 1080 points are 2160 pixels.
    UiDrawList list;
    CollectUi(document, world, 3840.f, 2160.f, nullptr, list);
    CHECK(list.elements == 3);   // (the switched-off box isn't laid out)
    REQUIRE(list.quads.size() == 3);   // the bar, then its two boxes over it (the third is switched off)
    const UiDrawQuad& b = list.quads[0];
    CHECK(b.x0 == doctest::Approx(3840.f - 840.f));
    CHECK(b.y0 == doctest::Approx(2160.f - 240.f));
    CHECK(b.x1 == doctest::Approx(3840.f - 40.f));
    CHECK(b.radius == doctest::Approx(16.f));
    CHECK(b.colour[0] == doctest::Approx(1.f));
    CHECK(list.quads[1].x0 == doctest::Approx(b.x0));
    CHECK(list.quads[2].x0 == doctest::Approx(b.x0 + 220.f));   // 100 points and a 10-point gap, doubled
    // The default panel colour, a dark grey, as the display shows it (lighter than its linear value).
    CHECK(list.quads[1].colour[0] > 0.09f);
    CHECK(list.quads[1].colour[3] == doctest::Approx(1.f));

    // The Screen switched off: nothing.
    document.AddInstance(hud, donut::math::float3(0.f));
    for (flecs::entity e : document.InstancesInOrder())
        e.add<Inactive>();
    CollectUi(document, world, 1920.f, 1080.f, nullptr, list);
    CHECK(list.quads.empty());
}

TEST_CASE("UI from the scene: Screens by Order, and an Image at its picture's size or shape")
{
    SceneWorld world;
    SceneDocument document{ world };
    Json::Value fit(Json::objectValue);
    fit["widthSize"] = "Fit";
    fit["heightSize"] = "Fit";
    ComponentData image{ "UiImage#i1" };
    image.fields["texture"] = "0123456789abcdef0123456789abcdef";
    ComponentData top{ "Screen#s2" };
    top.fields["order"] = 5;
    PrefabFileData menu;
    menu.entities.push_back(Entity("a0b0c0d0", "", { top }));
    Json::Value wide(Json::objectValue);
    wide["width"] = 400.0;
    wide["height"] = 100.0;
    menu.entities.push_back(Entity("b0b0c0d0", "a0b0c0d0", { Rect(wide), ComponentData{ "Panel#p1" } }));
    menu.entities.push_back(Entity("c0b0c0d0", "a0b0c0d0", { Rect(fit), ComponentData{ "Panel#p2" } }));   // empty and Fit: no size
    PrefabFileData hud;
    hud.entities.push_back(Entity("a0b0c0d0", "", { ComponentData{ "Screen#s1" } }));
    hud.entities.push_back(Entity("b0b0c0d0", "a0b0c0d0", { Rect(fit), image }));
    hud.entities.push_back(Entity("c0b0c0d0", "a0b0c0d0", { Rect(wide), image }));
    const Guid menuGuid = Guid::Generate(), hudGuid = Guid::Generate();
    document.SetPrefab(menuGuid, "Menu.prefab", menu);
    document.SetPrefab(hudGuid, "Hud.prefab", hud);
    document.AddInstance(menuGuid, donut::math::float3(0.f));   // first in the Hierarchy, but Order 5: drawn last
    document.AddInstance(hudGuid, donut::math::float3(0.f));

    const UiTextureSize sizes = [](const std::string&, uint32_t& w, uint32_t& h) {
        w = 64;
        h = 32;
        return true;
    };
    UiDrawList list;
    CollectUi(document, world, 1920.f, 1080.f, sizes, list);
    REQUIRE(list.quads.size() == 3);
    // The HUD's two pictures first: one at its own size (Fit), one fitted into 400 x 100 at its shape.
    CHECK(list.quads[0].texture == 0);
    CHECK(list.quads[0].x1 - list.quads[0].x0 == doctest::Approx(64.f));
    CHECK(list.quads[0].y1 - list.quads[0].y0 == doctest::Approx(32.f));
    CHECK(list.quads[1].y1 - list.quads[1].y0 == doctest::Approx(100.f));
    CHECK(list.quads[1].x1 - list.quads[1].x0 == doctest::Approx(200.f));
    CHECK(list.quads[1].x0 == doctest::Approx(100.f));   // centred in its 400
    REQUIRE(list.textures.size() == 1);
    // Then the menu's Panel (its empty Fit one has no size: nothing drawn).
    CHECK(list.quads[2].texture == -1);
    CHECK(list.quads[2].x1 - list.quads[2].x0 == doctest::Approx(400.f));
}

TEST_CASE("UI from the scene: an override on a placed UI prefab (a drag in the UI view) keeps its other components")
{
    // 2026-11-09: dragging an element made the whole UI vanish. The UI components weren't shared
    // with the prefab, so instances owned copies, and applying the first override dropped them.
    SceneWorld world;
    SceneDocument document{ world };
    Json::Value box(Json::objectValue);
    box["width"] = 300.0;
    box["height"] = 200.0;
    box["pinX"] = "Centre";
    box["pinY"] = "Middle";
    PrefabFileData prefab;
    prefab.entities.push_back(Entity("a0b0c0d0", "", { ComponentData{ "Screen#s1" } }));
    ComponentData rect = Rect(box);
    rect.id = "UiRect#r1";
    // (And a Text: 2026-11-12, "while dragging text, it disappears", the same bug for the
    // component added in U2.)
    ComponentData label{ "Label#t1" };
    label.fields["text"] = "Score";
    prefab.entities.push_back(Entity("b0b0c0d0", "a0b0c0d0", { rect, ComponentData{ "Panel#p1" } }));
    prefab.entities.push_back(Entity("c0b0c0d0", "a0b0c0d0", { Rect(box), label }));
    const Guid hud = Guid::Generate();
    document.SetPrefab(hud, "Hud.prefab", prefab);
    const flecs::entity root = document.AddInstance(hud, donut::math::float3(0.f));
    const std::vector<flecs::entity> parts = document.ChildParts(root);
    REQUIRE(parts.size() == 2);
    std::string error;
    REQUIRE(document.SetOverride(parts[0], "UiRect#r1", "x", Json::Value(40.0), error));
    for (const ComponentData& c : prefab.entities[2].components)
        if (c.id.rfind("UiRect#", 0) == 0)
            REQUIRE(document.SetOverride(parts[1], c.id, "x", Json::Value(25.0), error));
    CHECK(parts[0].has<Panel>());
    REQUIRE(parts[1].has<Label>());
    CHECK(parts[1].get<Label>().text == "Score");
    CHECK(root.has<Screen>());
    UiDrawList list;
    CollectUi(document, world, 1920.f, 1080.f, nullptr, list);
    REQUIRE(list.quads.size() == 1);   // (no fonts given: the Text draws nothing here)
    CHECK(list.quads[0].x0 == doctest::Approx(810.f + 40.f));   // (centred, then 40 to the right)
}

TEST_CASE("Overrides: a Particle Emitter on a placed prefab survives another component's override, and goes back to the prefab's on revert")
{
    // Found with the UI's: overriding a placed flame's light took away its emitter (each instance keeps
    // its own copy, for its own playing state, and an owned copy not overridden was dropped).
    SceneWorld world;
    SceneDocument document{ world };
    ComponentData emitter{ "ParticleEmitter#e1" };
    emitter.fields["rate"] = 25.0;   // (not its default, 40)
    PrefabFileData prefab;
    prefab.entities.push_back(Entity("a0b0c0d0", "", { emitter, ComponentData{ "PointLight#l1" } }));
    const Guid flame = Guid::Generate();
    document.SetPrefab(flame, "Flame.prefab", prefab);
    const flecs::entity root = document.AddInstance(flame, donut::math::float3(0.f));
    std::string error;
    REQUIRE(document.SetOverride(root, "PointLight#l1", "intensity", Json::Value(3.0), error));
    REQUIRE(root.has<ParticleEmitter>());
    CHECK(root.get<ParticleEmitter>().rate == doctest::Approx(25.f));
    REQUIRE(document.SetOverride(root, "ParticleEmitter#e1", "rate", Json::Value(90.0), error));
    CHECK(root.get<ParticleEmitter>().rate == doctest::Approx(90.f));
    document.RevertOverride(root, "ParticleEmitter#e1", "rate");
    REQUIRE(root.has<ParticleEmitter>());
    CHECK(root.get<ParticleEmitter>().rate == doctest::Approx(25.f));
}

TEST_CASE("UI from the scene: a Text as letters from the font sheet, its Rect at Fit as big as its text")
{
    UiFonts fonts([](const std::string& key, std::vector<uint8_t>& bytes) {
        if (!key.empty())
            return false;
        std::ifstream file(std::string(RAY_SOURCE_DIR) + "/assets/fonts/Inter-Regular.ttf", std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(file), {});
        return !bytes.empty();
    });
    UiTextContext context;
    context.fonts = &fonts;
    context.keyOf = [](const std::string&) { return std::string(); };

    auto collect = [&](Json::Value rect, const std::string& text, UiDrawList& list) {
        SceneWorld world;
        SceneDocument document{ world };
        ComponentData label{ "Label#t1" };
        label.fields["text"] = text;
        label.fields["size"] = 40.0;
        PrefabFileData prefab;
        prefab.entities.push_back(Entity("a0b0c0d0", "", { ComponentData{ "Screen#s1" } }));
        prefab.entities.push_back(Entity("b0b0c0d0", "a0b0c0d0", { Rect(rect), label }));
        const Guid hud = Guid::Generate();
        document.SetPrefab(hud, "Hud.prefab", prefab);
        document.AddInstance(hud, donut::math::float3(0.f));
        CollectUi(document, world, 1920.f, 1080.f, nullptr, list, context);
    };

    Json::Value fit(Json::objectValue);
    fit["widthSize"] = "Fit";
    fit["heightSize"] = "Fit";
    UiDrawList list;
    collect(fit, "Hello", list);
    REQUIRE(list.quads.size() == 5);   // a letter each
    REQUIRE(list.textures.size() == 1);
    CHECK(list.textures[0] == kUiFontAtlasTexture);
    for (const UiDrawQuad& q : list.quads)
    {
        CHECK(q.glyph);
        CHECK(q.texture == 0);
        CHECK(q.pixelsPerTexel == doctest::Approx(40.f / kUiGlyphPixels));
        CHECK(q.u1 > q.u0);
    }
    CHECK(list.quads[0].x0 < list.quads[4].x0);   // left to right
    CHECK(fonts.Atlas().GlyphCount() == 4);       // H, e, l, o: the second l is the first's

    // The box is the text's size, as the font lays it out.
    uint32_t id = 0;
    const UiFont* inter = fonts.Get("", id);
    REQUIRE(inter);
    const UiTextLayout layout = inter->Layout("Hello", 40.f, 1.f, 0.f);
    REQUIRE(list.boxes.size() == 1);
    const UiBox& box = list.boxes[0].second;
    CHECK(box.width == doctest::Approx(std::ceil(layout.width)));
    CHECK(box.height == doctest::Approx(std::ceil(layout.height)));

    // A fixed width too narrow for the line wraps it: two lines, so taller.
    Json::Value narrow(Json::objectValue);
    narrow["width"] = 150.0;
    narrow["heightSize"] = "Fit";
    UiDrawList wrapped;
    collect(narrow, "Hello there", wrapped);
    REQUIRE(wrapped.boxes.size() == 1);
    CHECK(wrapped.boxes[0].second.height > box.height * 1.5f);
}

TEST_CASE("Engine components: every one has its component id and is shared by a prefab's instances")
{
    // A component left off either list is dropped from an instance by its first override: a drag in
    // the UI view (UI, 2026-11-09; the Text, 2026-11-12). This catches the next one added.
    SceneWorld world;
    flecs::world& w = world.World();
    for (const char* name : { "HeightFog", "DirectionalLight", "PointLight", "SpotLight", "Sky", "Clouds", "Exposure", "ToneMapping",
             "Bloom", "PostShader", "SurfaceEffect", "WhiteBalance", "ColourAdjustments", "ChannelMixer", "LiftGammaGain", "ShadowsMidtonesHighlights",
             "SplitToning", "ColourLookup", "Vignette", "ChromaticAberration", "FilmGrain", "LensDistortion", "DepthOfField",
             "AspectRatio", "HeatHaze", "Wind", "Water", "ParticleEmitter", "Terrain", "Collider", "Rigidbody", "Character", "NavAgent",
             "Camera", "Animator", "Socket", "Screen", "UiRect", "Panel", "UiImage", "Label", "Button", "Toggle", "Slider",
             "ProgressBar", "ScrollView", "UiList", "ListRow", "UiFollow", "TextField", "SoundSource", "SoundListener", "LensFlare" })
    {
        const std::string component = name;
        CAPTURE(component);
        const ValueType* type = FindValueType(name);
        REQUIRE(type);
        const flecs::entity_t id = EngineComponentId(w, *type);
        REQUIRE(id != 0);
        // (A Particle Emitter is each instance's own, for its own playing state, and kept through
        // overrides another way: the test above.)
        if (component != "ParticleEmitter")
            CHECK(flecs::entity(w, id).has(flecs::OnInstantiate, flecs::Inherit));
    }
    // (And the list above is every engine one: the built-in types as the scene registers them.)
    size_t builtIn = 0;
    for (const ValueType& type : ValueTypes())
        if (EngineComponentId(w, type) != 0)
            ++builtIn;
    CHECK(builtIn == 56);
}

TEST_CASE("UI from the scene: a Text's marks, outline, shadow and Shrink to Fit as its letters' quads")
{
    UiFonts fonts([](const std::string& key, std::vector<uint8_t>& bytes) {
        if (!key.empty())
            return false;
        std::ifstream file(std::string(RAY_SOURCE_DIR) + "/assets/fonts/Inter-Regular.ttf", std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(file), {});
        return !bytes.empty();
    });
    UiTextContext context;
    context.fonts = &fonts;
    context.keyOf = [](const std::string&) { return std::string(); };
    auto collect = [&](Json::Value rect, Json::Value fields, UiDrawList& list) {
        SceneWorld world;
        SceneDocument document{ world };
        ComponentData label{ "Label#t1" };
        label.fields = fields;
        PrefabFileData prefab;
        prefab.entities.push_back(Entity("a0b0c0d0", "", { ComponentData{ "Screen#s1" } }));
        prefab.entities.push_back(Entity("b0b0c0d0", "a0b0c0d0", { Rect(rect), label }));
        const Guid hud = Guid::Generate();
        document.SetPrefab(hud, "Hud.prefab", prefab);
        document.AddInstance(hud, donut::math::float3(0.f));
        CollectUi(document, world, 1920.f, 1080.f, nullptr, list, context);
    };
    Json::Value fit(Json::objectValue);
    fit["widthSize"] = "Fit";
    fit["heightSize"] = "Fit";

    // Marks: a coloured word, italic letters slanted, bold pushed out.
    Json::Value marked(Json::objectValue);
    marked["text"] = "a<color=#ff0000>b</color><i>c</i><b>d</b>";
    marked["opacity"] = 0.5;
    UiDrawList list;
    collect(fit, marked, list);
    REQUIRE(list.quads.size() == 4);
    CHECK(list.quads[0].colour[0] == doctest::Approx(1.f));   // (white, as the Text)
    CHECK(list.quads[1].colour[0] == doctest::Approx(1.f));
    CHECK(list.quads[1].colour[1] == doctest::Approx(0.f));    // (red)
    CHECK(list.quads[1].colour[3] == doctest::Approx(0.5f));   // (the Text's opacity still)
    CHECK(list.quads[0].slant == 0.f);
    CHECK(list.quads[2].slant == doctest::Approx(kUiItalicSlant));
    CHECK(list.quads[2].baseline > list.quads[2].y0);
    CHECK(list.quads[2].baseline < list.quads[2].y1);
    CHECK(list.quads[0].radius == 0.f);
    CHECK(list.quads[3].radius == doctest::Approx(kUiBoldEm * 32.f));

    // An outline on every letter; a shadow: a soft copy of each, moved, drawn first.
    Json::Value styled(Json::objectValue);
    styled["text"] = "Hi";
    styled["outline"] = 2.0;
    styled["outlineColour"] = Json::Value(Json::arrayValue);
    styled["outlineColour"].append(1.0), styled["outlineColour"].append(0.0), styled["outlineColour"].append(0.0);
    styled["shadow"] = true;
    styled["shadowAcross"] = 3.0;
    styled["shadowDown"] = 4.0;
    styled["shadowSoftness"] = 2.0;
    collect(fit, styled, list);
    REQUIRE(list.quads.size() == 4);
    for (int i = 0; i < 2; ++i)
    {
        const UiDrawQuad& shadow = list.quads[size_t(i)];
        const UiDrawQuad& letter = list.quads[size_t(i) + 2];
        CHECK(shadow.x0 == doctest::Approx(letter.x0 + 3.f));
        CHECK(shadow.y0 == doctest::Approx(letter.y0 + 4.f));
        CHECK(shadow.shadowSize == doctest::Approx(2.f));
        CHECK(shadow.colour[3] == doctest::Approx(0.6f));   // (Shadow Opacity's default)
        CHECK(shadow.border == doctest::Approx(2.f));       // (its outline's shape too)
        CHECK(letter.shadowSize == 0.f);
        CHECK(letter.border == doctest::Approx(2.f));
        CHECK(letter.borderColour[0] == doctest::Approx(1.f));
    }
    // The outline no wider than 8% of the size (the sheet keeps only so much round each letter).
    styled["outline"] = 50.0;
    styled["shadow"] = false;
    collect(fit, styled, list);
    REQUIRE(list.quads.size() == 2);
    CHECK(list.quads[0].border == doctest::Approx(kUiOutlineMost * 32.f));

    // Shrink to Fit: a long line in a Rect too narrow for it comes out smaller, all on one line.
    Json::Value box(Json::objectValue);
    box["width"] = 200.0;
    box["height"] = 40.0;
    Json::Value shrinking(Json::objectValue);
    shrinking["text"] = "A long line that doesn't fit";
    shrinking["wrap"] = false;
    shrinking["size"] = 32.0;
    collect(box, shrinking, list);
    const float full = list.quads.back().x1 - list.quads.front().x0;
    CHECK(full > 200.f);
    shrinking["shrinkToFit"] = true;
    shrinking["minSize"] = 4.0;
    collect(box, shrinking, list);
    const float shrunk = list.quads.back().x1 - list.quads.front().x0;
    CHECK(shrunk <= 201.f);
    CHECK(shrunk > 150.f);   // (as big as fits, not much smaller)
    CHECK(list.quads.front().pixelsPerTexel < 32.f / kUiGlyphPixels);
    // ...but never below its Smallest Size.
    shrinking["minSize"] = 30.0;
    collect(box, shrinking, list);
    CHECK(list.quads.front().pixelsPerTexel == doctest::Approx(30.f / kUiGlyphPixels));
}

TEST_CASE("The Inspector shows a field while a toggle is on (Shrink to Fit's Smallest Size, the Shadow's settings)")
{
    const ValueType& t = LabelType();
    const ValueField* minSize = FindValueField(t, "minSize");
    const ValueField* shadowDown = FindValueField(t, "shadowDown");
    REQUIRE(minSize);
    REQUIRE(shadowDown);
    Json::Value fields(Json::objectValue);
    CHECK_FALSE(FieldShown(t, *minSize, fields));
    CHECK_FALSE(FieldShown(t, *shadowDown, fields));
    fields["shrinkToFit"] = true;
    fields["shadow"] = true;
    CHECK(FieldShown(t, *minSize, fields));
    CHECK(FieldShown(t, *shadowDown, fields));
}
