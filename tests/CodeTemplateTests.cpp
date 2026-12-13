// RayEngine - tests: Create > Recipes' ready-made objects with their code (editor/CodeTemplates, U4d):
// the code is the guide's, line for line; the objects are what the recipe says to set up, every field
// it names one the component has, and every object field it says to drag in filled with a part of the
// same prefab.

#include "assets/SurfaceShaders.h"
#include "project/GameGraphics.h"
#include <cctype>
#include "editor/CodeTemplates.h"
#include "scene/SceneFiles.h"
#include "scene/UiComponents.h"
#include "scene/ValueComponents.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <map>
#include <regex>
#include <set>
#include <sstream>

using namespace ray;

namespace
{
    std::string ReadGuide()
    {
        std::ifstream in(std::filesystem::path(RAY_SOURCE_DIR) / "docs" / "code.md", std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        return text.str();
    }

    std::vector<std::string> Split(const std::string& list)
    {
        std::vector<std::string> out;
        std::stringstream in(list);
        std::string item;
        while (std::getline(in, item, ','))
        {
            const size_t a = item.find_first_not_of(" \n");
            const size_t b = item.find_last_not_of(" \n");
            if (a != std::string::npos)
                out.push_back(item.substr(a, b - a + 1));
        }
        return out;
    }

    // A recipe's components as its code lists them: RAY_COMPONENT(Type, field, ...), and which of
    // those fields are `ray::Object`s (to be dragged in).
    struct Listed
    {
        std::set<std::string> fields;
        std::set<std::string> objects;
    };
    std::map<std::string, Listed> ListedComponents(const std::string& code)
    {
        std::map<std::string, Listed> out;
        const std::regex component(R"(RAY_COMPONENT\(([A-Za-z_0-9]+)((?:,[^)]*)?)\))");
        for (std::sregex_iterator it(code.begin(), code.end(), component), end; it != end; ++it)
        {
            Listed& listed = out[(*it)[1]];
            for (const std::string& field : Split((*it)[2]))
                listed.fields.insert(field);
            // Its struct's `ray::Object name;` lines.
            const size_t start = code.find("struct " + std::string((*it)[1]) + "\n");
            const size_t stop = code.find("};", start);
            const std::string body = code.substr(start, stop - start);
            const std::regex object(R"(ray::Object ([A-Za-z_0-9]+);)");
            for (std::sregex_iterator o(body.begin(), body.end(), object), oend; o != oend; ++o)
                if (listed.fields.count((*o)[1]))
                    listed.objects.insert((*o)[1]);
        }
        return out;
    }
}

TEST_CASE("Create > Recipes: each one's code is the guide's recipe, line for line")
{
    const std::string guide = ReadGuide();
    REQUIRE_FALSE(guide.empty());
    REQUIRE(CodeTemplates().size() == 5);
    for (const CodeTemplate& recipe : CodeTemplates())
    {
        const std::string recipeName = recipe.name;
        CAPTURE(recipeName);
        CHECK(guide.find(std::string("### ") + recipe.recipe + "\n") != std::string::npos);
        for (const CodeTemplateFile& file : recipe.files)
        {
            CAPTURE(file.name);
            CHECK(guide.find("```cpp\n" + std::string(file.code) + "```") != std::string::npos);
        }
        // Its components are its code's.
        std::string code;
        for (const CodeTemplateFile& file : recipe.files)
            code += file.code;
        const auto listed = ListedComponents(code);
        for (const std::string& type : recipe.needs)
            CHECK_MESSAGE(listed.count(type), type);
    }
}

TEST_CASE("Create > Recipes: the objects are as the recipe says, every field real, every object field filled from the recipe's own")
{
    for (const CodeTemplate& recipe : CodeTemplates())
    {
        const std::string recipeName = recipe.name;
        CAPTURE(recipeName);
        std::string code;
        for (const CodeTemplateFile& file : recipe.files)
            code += file.code;
        const auto listed = ListedComponents(code);
        const PrefabFileData data = recipe.build();
        REQUIRE_FALSE(data.entities.empty());
        CHECK(data.entities.front().parent.empty());

        // The root first; every other under one made before it, or at the top beside it (the
        // third-person player's camera); ids unique.
        std::set<std::string> ids;
        for (const PrefabEntityData& entity : data.entities)
        {
            CAPTURE(entity.name);
            CHECK(ids.insert(entity.id).second);
            if (!entity.parent.empty())
                CHECK(ids.count(entity.parent));
        }

        // Component IDs unique (a file refuses the same one twice); the file reads back as written.
        std::set<std::string> componentIds;
        for (const PrefabEntityData& entity : data.entities)
            for (const ComponentData& component : entity.components)
                CHECK(componentIds.insert(component.id).second);
        PrefabFileData back;
        std::string error;
        REQUIRE_MESSAGE(ParsePrefabFile(FormatPrefabFile(data), back, error), error);
        CHECK(back.entities.size() == data.entities.size());

        std::set<std::string> filled;
        for (const PrefabEntityData& entity : data.entities)
            for (const ComponentData& component : entity.components)
            {
                const std::string type = component.Type();
                CAPTURE(type);
                if (const auto it = listed.find(type); it != listed.end())
                {
                    // The recipe's own: only its listed fields; an object field "~/<a part of this prefab>".
                    for (const std::string& field : component.fields.getMemberNames())
                    {
                        CAPTURE(field);
                        CHECK(it->second.fields.count(field));
                        if (it->second.objects.count(field))
                        {
                            const std::string reference = component.fields[field].asString();
                            REQUIRE(reference.rfind("~/", 0) == 0);
                            CHECK(ids.count(reference.substr(2)));
                            filled.insert(type + "." + field);
                        }
                    }
                    continue;
                }
                // An engine component: each field one it has, a choice one of its names.
                const ValueType* engine = FindValueType(type);
                REQUIRE_MESSAGE(engine, type);
                for (const std::string& name : component.fields.getMemberNames())
                {
                    CAPTURE(name);
                    // (A setting of the component's own shader, the Weather's Rain and Snow: one the
                    // library's shader for that component has.)
                    if (name.rfind("shader.", 0) == 0 && HoldsShaderSettings(*engine))
                    {
                        static const SurfaceShaderLibrary library = [] {
                            SurfaceShaderLibrary loaded;
                            std::vector<std::string> warnings;
                            loaded.Load(std::string(RAY_SOURCE_DIR) + "/shaders/library", "library/", warnings);
                            return loaded;
                        }();
                        const SurfaceShader* shader = library.Find(ComponentOwnShader(type));
                        REQUIRE(shader);
                        CHECK(shader->header.Find(name.substr(7)));
                        continue;
                    }
                    const ValueField* field = FindValueField(*engine, name);
                    REQUIRE(field);
                    if (field->kind == ValueKind::Choice)
                    {
                        const std::string choices = "|" + std::string(field->choices) + "|";
                        const std::string chosen = "|" + component.fields[name].asString() + "|";
                        CHECK(choices.find(chosen) != std::string::npos);
                    }
                }
            }

        // Every object field the recipe says to drag in is filled, but the HUD's player (the game's,
        // dragged in by hand).
        for (const auto& [type, fields] : listed)
            for (const std::string& field : fields.objects)
                // (And the Weather's Atmosphere: the scene's object with the Clouds, filled in when placed.)
                if (!(type == "Hud" && field == "player") && !(type == "Weather" && field == "atmosphere"))
                {
                    const std::string name = type + "." + field;
                    CHECK_MESSAGE(filled.count(name) == 1, name);
                }
        for (const std::string& type : recipe.needs)
        {
            bool placed = false;
            for (const PrefabEntityData& entity : data.entities)
                for (const ComponentData& component : entity.components)
                    placed = placed || component.Type() == type;
            CHECK_MESSAGE((placed || type == "PlayerStats"), type);   // (Player Stats goes on the player)
        }
    }
}

TEST_CASE("Create > Recipes: the pause menu's Screens start switched off; the players have a Character, the third-person one its camera")
{
    for (const CodeTemplate& recipe : CodeTemplates())
    {
        const PrefabFileData data = recipe.build();
        const std::string name = recipe.name;
        if (name == "Pause Menu")
        {
            int screens = 0;
            for (const PrefabEntityData& entity : data.entities)
                for (const ComponentData& component : entity.components)
                    if (component.Type() == "Screen")
                    {
                        ++screens;
                        CHECK_FALSE(entity.active);
                    }
            CHECK(screens == 3);
            CHECK(data.entities.front().active);   // (its system opens them)
            // Its settings page tracks the graphics settings (2026-11-16: "the recipe for pause
            // menu settings should track any graphics settings we add"): every setting the game saves
            // is read and set by the recipe's code, and every field of its component is filled in. A
            // new setting in GameGraphics fails here until the recipe has it.
            std::string code;
            for (const auto& file : recipe.files)
                code += file.code;
            const Json::Value saved = GraphicsToJson(GameGraphics{});
            for (const std::string& setting : saved.getMemberNames())
            {
                CAPTURE(setting);
                CHECK(code.find("settings." + setting + " = ") != std::string::npos);    // set from its control
                CHECK(code.find("settings." + setting) != code.rfind("settings." + setting));   // and read to show it
            }
            const ComponentData* menu = nullptr;
            for (const PrefabEntityData& entity : data.entities)
                for (const ComponentData& component : entity.components)
                    if (component.Type() == "SettingsMenu")
                        menu = &component;
            REQUIRE(menu);
            size_t listed = 0;
            const size_t fields = code.find("RAY_COMPONENT(SettingsMenu,");
            REQUIRE(fields != std::string::npos);
            std::string list = code.substr(fields, code.find(");", fields) - fields);
            for (size_t at = list.find(','); at != std::string::npos; at = list.find(',', at + 1))
            {
                size_t from = at + 1;
                while (from < list.size() && (list[from] == ' ' || list[from] == '\n'))
                    ++from;
                size_t to = from;
                while (to < list.size() && (std::isalnum(static_cast<unsigned char>(list[to])) || list[to] == '_'))
                    ++to;
                const std::string field = list.substr(from, to - from);
                CAPTURE(field);
                CHECK(menu->fields.isMember(field));   // (a control made for it, and dragged in)
                ++listed;
            }
            CHECK(listed == menu->fields.size());
        }
        if (std::string(recipe.group) == "Player")
        {
            bool character = false;
            for (const ComponentData& component : data.entities.front().components)
                character = character || component.Type() == "Character";
            CHECK(character);
            CHECK(recipe.inFrontOfView);
        }
        if (name == "Third Person Player")
        {
            // Its camera at the top, beside it (not under the player, which turns as it runs).
            bool camera = false;
            for (const PrefabEntityData& entity : data.entities)
                camera = camera || (entity.name == recipe.cameraObject && entity.parent.empty());
            CHECK(camera);
        }
    }
}

TEST_CASE("Create > Recipes: Weather makes its Rain, Snow and Lightning, dragged in; its Atmosphere is the scene's")
{
    const CodeTemplate* weather = nullptr;
    for (const CodeTemplate& recipe : CodeTemplates())
        if (std::string(recipe.name) == "Weather")
            weather = &recipe;
    REQUIRE(weather);
    // Filled from the scene when placed: the object with the Clouds.
    CHECK(std::string(weather->sceneField.component) == "Weather");
    CHECK(std::string(weather->sceneField.field) == "atmosphere");
    CHECK(std::string(weather->sceneField.has) == "Clouds");
    REQUIRE(FindValueType("Clouds"));
    const PrefabFileData data = weather->build();
    REQUIRE(data.entities.size() == 4);
    const ComponentData* component = nullptr;
    for (const ComponentData& c : data.entities.front().components)
        if (c.Type() == "Weather")
            component = &c;
    REQUIRE(component);
    CHECK_FALSE(component->fields.isMember("atmosphere"));
    int emitters = 0, lights = 0;
    for (const PrefabEntityData& entity : data.entities)
        for (const ComponentData& c : entity.components)
        {
            if (c.Type() == "ParticleEmitter")
            {
                ++emitters;
                CAPTURE(entity.name);
                // Upside down (an emitter gives off along its up), over the camera, nothing falling
                // until the system says (clear weather when Play starts), and wide enough to see:
                // streaks thinner than about 3 cm vanish at a low rendering resolution.
                CHECK(entity.rotation.x == 180.f);
                CHECK(c.fields["rate"].asFloat() == 0.f);
                CHECK(c.fields["shader.StartSize"].asFloat() >= 0.03f);
                CHECK(c.fields["radius"].asFloat() == 18.f);
            }
            if (c.Type() == "PointLight")
            {
                ++lights;
                CHECK(c.fields["intensity"].asFloat() == 0.f);   // (dark until a storm flashes it)
                CHECK(entity.position.y >= 100.f);
            }
        }
    CHECK(emitters == 2);
    CHECK(lights == 1);
    // The recipe's code reaches the atmosphere through that field, not its own object.
    const std::string code = weather->files.front().code;
    CHECK(code.find("ray::Object atmosphere;") != std::string::npos);
    CHECK(code.find("const ray::Object sky = weather.atmosphere;") != std::string::npos);
    CHECK(code.find("self.") == std::string::npos);
}
