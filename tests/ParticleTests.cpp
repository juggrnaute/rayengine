// RayEngine - particles P1 (docs/plans/particles.md): the Particle Emitter component, the Particles
// shader model and its library shader, and the pool's bookkeeping (render/SceneParticles.h): how
// many are born each frame, into which slots, and which emitters run.
// Copyright (c) 2026 RayEngine contributors.

#include <doctest/doctest.h>
#include "assets/ShaderHeader.h"
#include "assets/SurfaceShaders.h"
#include "render/SceneFog.h"
#include "render/SceneParticles.h"
#include "render/Zeroed.h"
#include "scene/ComponentReflection.h"
#include "scene/SceneDocument.h"
#include "scene/ValueComponents.h"

#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>

using namespace ray;
using namespace donut::math;

namespace
{
    const std::string kSource = RAY_SOURCE_DIR;
    const Guid kEmitterPrefab = Guid::Parse("7a7a7a7aa1b24c3d8e9f0a1b2c3d4e5f").value();

    PrefabFileData EmitterPrefab()
    {
        PrefabFileData prefab;
        PrefabEntityData root;
        root.id = "e1e2e3e4";
        root.name = "Sparks";
        ComponentData emitter{ "ParticleEmitter#7a7a" };
        emitter.fields["rate"] = 100.0;
        root.components = { emitter };
        prefab.entities.push_back(root);
        return prefab;
    }

    EmitterSeen Emitter(uint64_t entity, float rate = 100.f, float lifetime = 1.f, float3 position = float3(0.f))
    {
        EmitterSeen seen;
        seen.entity = entity;
        seen.position = position;
        seen.settings.rate = rate;
        seen.settings.lifetime = lifetime;
        seen.settings.maxDistance = 50.f;
        return seen;
    }

    SurfaceShaderLibrary LibraryShaders()
    {
        SurfaceShaderLibrary library;
        std::vector<std::string> warnings;
        library.Load(kSource + "/shaders/library", "library/", warnings);
        CHECK(warnings.empty());
        return library;
    }
}

TEST_CASE("Particle Emitter: a value component with a Shader field for Particles shaders, on by default")
{
    const ValueType* type = FindValueType("ParticleEmitter");
    REQUIRE(type);
    CHECK(ComponentLabel("ParticleEmitter") == "Particle Emitter");
    CHECK(HoldsShaderSettings(*type));
    const Json::Value fields = WithDefaults(*type, Json::Value(Json::objectValue));
    CHECK(fields["enabled"].asBool());
    // The struct's defaults and the Inspector's agree.
    const ParticleEmitter plain;
    CHECK(fields["rate"].asFloat() == doctest::Approx(plain.rate));
    CHECK(fields["lifetime"].asFloat() == doctest::Approx(plain.lifetime));
    CHECK(fields["lifetimeVariety"].asFloat() == doctest::Approx(plain.lifetimeVariety));
    CHECK(fields["radius"].asFloat() == doctest::Approx(plain.radius));
    CHECK(fields["speed"].asFloat() == doctest::Approx(plain.speed));
    CHECK(fields["speedVariety"].asFloat() == doctest::Approx(plain.speedVariety));
    CHECK(fields["spread"].asFloat() == doctest::Approx(plain.spread));
    CHECK(fields["gravity"].asFloat() == doctest::Approx(plain.gravity));
    CHECK(fields["drag"].asFloat() == doctest::Approx(plain.drag));
    CHECK(fields["wind"].asFloat() == doctest::Approx(plain.wind));
    CHECK(fields["turbulence"].asFloat() == doctest::Approx(plain.turbulence));
    CHECK(fields["maxDistance"].asFloat() == doctest::Approx(plain.maxDistance));
    bool shaderField = false;
    for (const ValueField& field : type->fields)
        if (field.kind == ValueKind::Shader)
        {
            shaderField = true;
            CHECK(std::string(field.choices) == "Particles");
        }
    CHECK(shaderField);
    CHECK(ComponentOwnShader("ParticleEmitter") == kParticlesSharpShader);
    bool addable = false;
    for (const auto& [id, label] : AddableComponents())
        addable = addable || id == "ParticleEmitter";
    CHECK(addable);
}

TEST_CASE("Particles shaders: `model Particles`, no surface, and a preset may set the emitter's numbers")
{
    ShaderHeader header;
    std::vector<std::string> errors;
    CHECK(ParseShaderHeader("// [Shader] name \"Glow\" model Particles\n"
                            "// [Property] float Brightness = 5 range(0, 100) \"Brightness\"\n"
                            "// [Preset] \"Bright\" Brightness=50 Emitter.rate=200 Emitter.gravity=-0.5\n",
        header, errors));
    CHECK(errors.empty());
    CHECK(header.model == ShadingModel::Particles);
    CHECK_FALSE(IsSurfaceModel(header.model));
    CHECK(std::string(ShadingModelName(header.model)) == "Particles");
    REQUIRE(header.presets.size() == 1);
    CHECK(header.presets[0].values.size() == 3);

    // A surface shader's preset can't name the emitter; a Particles shader can't lean, nor take its
    // function's name for a property.
    ShaderHeader standard;
    CHECK_FALSE(ParseShaderHeader("// [Shader] name \"S\" model Standard\n// [Property] float A = 1 \"A\"\n// [Preset] \"P\" Emitter.rate=2\n",
        standard, errors));
    errors.clear();
    ShaderHeader leaning;
    CHECK_FALSE(ParseShaderHeader("// [Shader] name \"L\" model Particles lean\n", leaning, errors));
    errors.clear();
    ShaderHeader named;
    CHECK_FALSE(ParseShaderHeader("// [Shader] name \"N\" model Particles\n// [Property] float Particle = 1 \"P\"\n", named, errors));
}

TEST_CASE("Particles Sharp: in the library, in the particles' switch, with campfire presets")
{
    const SurfaceShaderLibrary library = LibraryShaders();
    const SurfaceShader* sharp = library.Find(kParticlesSharpShader);
    REQUIRE(sharp);
    CHECK(sharp->header.name == "Particles Sharp");
    CHECK(sharp->header.model == ShadingModel::Particles);
    for (const char* name : { "StartColor", "EndColor", "Brightness", "StartSize", "EndSize", "FadeIn", "FadeOut", "Stretch", "Softness",
             "Flipbook", "Columns", "Rows", "FrameRate", "RandomStart", "RotationVariety" })
        CHECK_MESSAGE(sharp->header.Find(name), name);
    CHECK(sharp->header.Find("Flipbook")->type == ShaderPropertyType::Texture);   // (P5: the first texture on particles)
    // P6: Reflected, a toggle, on by default (seen in mirrors and through glass and water).
    const ShaderProperty* reflected = sharp->header.Find("Reflected");
    REQUIRE(reflected);
    CHECK(reflected->type == ShaderPropertyType::Toggle);
    CHECK(reflected->defaults.x == 1.f);
    {
        std::ifstream file(kSource + "/shaders/" + sharp->include, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(file)), {});
        CHECK(text.find("o.reflected = Reflected") != std::string::npos);
        CHECK(text.find("o.flipbook = Flipbook") != std::string::npos);
    }
    std::set<std::string> presets;
    for (const ShaderPreset& preset : sharp->header.presets)
    {
        presets.insert(preset.label);
        bool movesToo = false;
        for (const auto& [name, value] : preset.values)
            movesToo = movesToo || name.rfind(kEmitterPresetPrefix, 0) == 0;
        CHECK_MESSAGE(movesToo, preset.label);
        // Every emitter name is a field the Particle Emitter has.
        for (const auto& [name, value] : preset.values)
            if (name.rfind(kEmitterPresetPrefix, 0) == 0)
            {
                const std::string field = name.substr(std::string(kEmitterPresetPrefix).size());
                bool found = false;
                for (const ValueField& candidate : FindValueType("ParticleEmitter")->fields)
                    found = found || field == candidate.name;
                CHECK_MESSAGE(found, name);
            }
    }
    CHECK(presets == std::set<std::string>{ "Default", "Sparks", "Flames", "Torch Flame", "Embers", "Dust Motes", "Ash", "Rain", "Snow" });
    const std::string generated = GenerateSurfaceShaders(library.Shaders());
    const std::string number = std::to_string(library.IndexOf(kParticlesSharpShader));
    CHECK(generated.find("void RunParticleShader(uint shader, ParticleInput input, inout ParticleOutput o)") != std::string::npos);
    CHECK(generated.find("Particle_" + number + "(input, o);") != std::string::npos);
    CHECK(generated.find("Surface_" + number + "(input, o);") == std::string::npos);
    // A mesh's material set to it is drawn with Standard, as with a sky shader.
    CHECK(MeshShaderIndex(library, kParticlesSharpShader) == library.StandardIndex());
}

TEST_CASE("Particles: an emitter keeps Rate x Lifetime slots, in whole chunks")
{
    CHECK(ParticleCapacity(40.f, 1.f) == PARTICLE_CHUNK);           // 41 alive at once
    CHECK(ParticleCapacity(100.f, 1.f) == 2 * PARTICLE_CHUNK);      // 101
    CHECK(ParticleCapacity(0.f, 5.f) == PARTICLE_CHUNK);            // (at least one chunk)
    CHECK(ParticleCapacity(1e9f, 100.f) == PARTICLE_MAX_PER_EMITTER);
    CHECK(ParticleCapacity(10.f, -1.f) == PARTICLE_CHUNK);
    // A solid emitter keeps fewer (P4: each an instance in the scene).
    CHECK(ParticleCapacity(1e9f, 100.f, PARTICLE_MAX_SOLID) == PARTICLE_MAX_SOLID);
    CHECK(ParticleCapacity(100.f, 1.f, PARTICLE_MAX_SOLID) == 2 * PARTICLE_CHUNK);
}

TEST_CASE("Particles: the distance fade, over the last fifth of Max Distance")
{
    CHECK(ParticleDistanceFade(0.f, 100.f) == doctest::Approx(1.f));
    CHECK(ParticleDistanceFade(80.f, 100.f) == doctest::Approx(1.f));
    CHECK(ParticleDistanceFade(90.f, 100.f) == doctest::Approx(0.5f));
    CHECK(ParticleDistanceFade(100.f, 100.f) == 0.f);
    CHECK(ParticleDistanceFade(150.f, 100.f) == 0.f);
}

TEST_CASE("Particles: Rate a second are born, the slots taken in turn, none while time stands still")
{
    ParticleBook book;
    const std::vector<EmitterSeen> seen = { Emitter(7, 100.f, 1.f) };
    uint64_t born = 0;
    uint32_t nextSlot = ~0u;
    for (int frame = 0; frame < 120; ++frame)
    {
        const ParticlePlan plan = book.Update(seen, float3(0.f), 1.f / 60.f);
        REQUIRE(plan.emitters.size() == 1);
        const shader::ParticleEmitterData& e = plan.emitters[0];
        CHECK(e.capacity == 2 * PARTICLE_CHUNK);
        CHECK(e.fresh == (frame == 0 ? 1u : 0u));
        if (e.spawnCount > 0)
        {
            // (Each frame's first newborn takes the slot after the last frame's last.)
            if (nextSlot != ~0u)
                CHECK(e.spawnSlot == nextSlot);
            nextSlot = (e.spawnSlot + e.spawnCount) % e.capacity;
            CHECK(e.newestAge >= 0.f);
            CHECK(e.newestAge < 0.01f + 1e-5f);
            CHECK(e.spawnInterval == doctest::Approx(0.01f));
        }
        born += e.spawnCount;
        CHECK(e.block == 0u);
        CHECK(plan.chunks.size() == 2);
    }
    CHECK(born >= 199);   // two seconds at 100 a second
    CHECK(born <= 200);
    // Time standing still: nothing born, the particles kept.
    const ParticlePlan still = book.Update(seen, float3(0.f), 0.f);
    REQUIRE(still.emitters.size() == 1);
    CHECK(still.emitters[0].spawnCount == 0);
    CHECK(still.emitters[0].fresh == 0u);
}

TEST_CASE("Particles: a long frame gives each slot one newborn at most, and seeds never repeat")
{
    ParticleBook book;
    const std::vector<EmitterSeen> seen = { Emitter(3, 1000.f, 0.05f) };   // capacity 64
    const ParticlePlan a = book.Update(seen, float3(0.f), 0.1f);   // 100 due
    REQUIRE(a.emitters.size() == 1);
    CHECK(a.emitters[0].spawnCount == a.emitters[0].capacity);
    const ParticlePlan b = book.Update(seen, float3(0.f), 0.1f);
    REQUIRE(b.emitters.size() == 1);
    // (The seeds go on counting: the second frame's start where the first's ended.)
    CHECK(b.emitters[0].seed == a.emitters[0].seed + a.emitters[0].spawnCount);
}

TEST_CASE("Particles: beyond Max Distance, or gone from the scene, an emitter lets its chunks go")
{
    ParticleBook book;
    std::vector<EmitterSeen> seen = { Emitter(1, 100.f, 1.f), Emitter(2, 100.f, 1.f, float3(45.f, 0.f, 0.f)) };
    ParticlePlan plan = book.Update(seen, float3(0.f), 0.016f);
    CHECK(plan.emitters.size() == 2);
    CHECK(book.ChunksUsed() == 4);
    // The second one's chunks follow the first's; each chunk is listed with its emitter.
    CHECK(plan.chunks[0] == ((0u << 16) | 0u));
    CHECK(plan.chunks[2] == ((1u << 16) | 2u));
    CHECK(plan.emitters[1].first == 2 * PARTICLE_CHUNK);
    CHECK(plan.emitters[1].block == 1u);
    CHECK(plan.entities == std::vector<uint64_t>{ 1, 2 });
    // At 45 m of 50: half faded (over the last fifth).
    CHECK(plan.emitters[1].fade == doctest::Approx(0.5f));

    // The camera moved away from the second: it's dropped, its chunks free.
    plan = book.Update(seen, float3(-20.f, 0.f, 0.f), 0.016f);
    REQUIRE(plan.emitters.size() == 1);
    CHECK(plan.entities[0] == 1);
    CHECK(book.ChunksUsed() == 2);
    // Back in range: fresh again, its particles started over.
    plan = book.Update(seen, float3(0.f), 0.016f);
    REQUIRE(plan.emitters.size() == 2);
    CHECK(plan.emitters[0].fresh == 0u);
    CHECK(plan.emitters[1].fresh == 1u);
    // Gone from the scene: everything let go.
    plan = book.Update({}, float3(0.f), 0.016f);
    CHECK(plan.emitters.empty());
    CHECK(book.ChunksUsed() == 0);
}

TEST_CASE("Particles: a Rate or Lifetime that changes how many it keeps starts it over in new chunks")
{
    ParticleBook book;
    std::vector<EmitterSeen> seen = { Emitter(5, 10.f, 1.f) };
    book.Update(seen, float3(0.f), 0.016f);
    seen[0].settings.rate = 20.f;   // still one chunk: kept
    CHECK(book.Update(seen, float3(0.f), 0.016f).emitters[0].fresh == 0u);
    seen[0].settings.rate = 500.f;  // eight chunks
    const ParticlePlan plan = book.Update(seen, float3(0.f), 0.016f);
    CHECK(plan.emitters[0].fresh == 1u);
    CHECK(plan.emitters[0].capacity == 8 * PARTICLE_CHUNK);
    CHECK(book.ChunksUsed() == 8);
}

TEST_CASE("Particles: emitters that don't fit in the pool are left out, not drawn")
{
    ParticleBook book;
    std::vector<EmitterSeen> seen;
    // Each keeps the most one may (1,024 chunks); the pool has 4,096.
    for (uint64_t i = 0; i < 5; ++i)
        seen.push_back(Emitter(i + 1, 1e6f, 10.f));
    const ParticlePlan plan = book.Update(seen, float3(0.f), 0.016f);
    CHECK(plan.emitters.size() == 4);
    CHECK(plan.leftOut == 1);
    book.Clear();
    CHECK(book.ChunksUsed() == 0);
}

TEST_CASE("Particles: the scene's emitters, on and drawn, with their object's place and axes")
{
    SceneWorld world;
    SceneDocument document(world);
    document.SetPrefab(kEmitterPrefab, "Sparks.prefab", EmitterPrefab());
    const flecs::entity a = document.AddInstance(kEmitterPrefab, float3(1.f, 2.f, 3.f));
    world.UpdateTransforms();
    std::vector<EmitterSeen> seen = SceneEmitters(world);
    REQUIRE(seen.size() == 1);
    CHECK(seen[0].entity == a.id());
    CHECK(seen[0].settings.rate == doctest::Approx(100.f));
    CHECK(seen[0].position.x == doctest::Approx(1.f));
    CHECK(seen[0].position.y == doctest::Approx(2.f));
    CHECK(seen[0].position.z == doctest::Approx(3.f));
    CHECK(seen[0].up.y == doctest::Approx(1.f));

    std::string error;
    REQUIRE(document.SetOverride(a, "ParticleEmitter#7a7a", "enabled", false, error));
    CHECK(SceneEmitters(world).empty());
}

TEST_CASE("Particles shaders' Default preset comes first and is a new emitter as it starts (2026-10-30)")
{
    const SurfaceShaderLibrary library = LibraryShaders();
    for (const Guid& id : { kParticlesSharpShader, kParticlesSoftShader, kParticlesSolidShader })
    {
    const SurfaceShader* sharp = library.Find(id);
    REQUIRE(sharp);
    INFO(sharp->header.name);
    REQUIRE_FALSE(sharp->header.presets.empty());
    const ShaderPreset& preset = sharp->header.presets.front();
    CHECK(preset.label == "Default");
    // Every setting named, each at its default.
    std::set<std::string> named;
    for (const auto& [name, value] : preset.values)
        named.insert(name);
    const ValueType* emitter = FindValueType("ParticleEmitter");
    REQUIRE(emitter);
    const Json::Value defaults = WithDefaults(*emitter, Json::Value(Json::objectValue));
    for (const ShaderProperty& property : sharp->header.properties)
    {
        INFO(property.name);
        // (A texture isn't a preset's: a look's numbers, colours and switches are, P5's Flipbook kept.)
        if (property.type != ShaderPropertyType::Texture)
            CHECK(named.count(property.name) == 1);
    }
    for (const ValueField& field : emitter->fields)
        if (field.kind == ValueKind::Number || field.kind == ValueKind::Whole || field.kind == ValueKind::Choice)
        {
            INFO(field.name);
            CHECK(named.count(std::string(kEmitterPresetPrefix) + field.name) == 1);
        }
    for (const auto& [name, value] : preset.values)
    {
        INFO(name);
        if (name.rfind(kEmitterPresetPrefix, 0) == 0)
        {
            const std::string field = name.substr(std::string(kEmitterPresetPrefix).size());
            const ValueField* spec = FindValueField(*emitter, field.c_str());
            REQUIRE(spec);
            if (spec->kind == ValueKind::Choice)
                CHECK(int(value.x) == ChoiceField(*emitter, defaults, field.c_str()));   // (a choice by its number)
            else
                CHECK(value.x == doctest::Approx(defaults[field].asFloat()));
        }
        else
        {
            const ShaderProperty* property = sharp->header.Find(name);
            REQUIRE(property);
            CHECK(value.x == doctest::Approx(property->defaults.x));
            CHECK(value.y == doctest::Approx(property->defaults.y));
            CHECK(value.z == doctest::Approx(property->defaults.z));
        }
    }
    }
}

TEST_CASE("Lit particles (P2a): `lit` properties above zero make an emitter take the scene's light")
{
    const SurfaceShaderLibrary library = LibraryShaders();
    const SurfaceShader* sharp = library.Find(kParticlesSharpShader);
    REQUIRE(sharp);
    REQUIRE(sharp->header.Find("LitColor"));
    CHECK(sharp->header.Find("LitColor")->lit);
    MaterialValues values;
    CHECK_FALSE(ParticlesLit(sharp->header, values));   // (black by default: glowing only, no fog grid)
    values["LitColor"] = MaterialValue::MakeColor(float3(0.5f, 0.5f, 0.5f));
    CHECK(ParticlesLit(sharp->header, values));
    // Every preset that glows only leaves Lit Color black; Dust Motes, Ash, Rain and Snow take the light.
    for (const ShaderPreset& preset : sharp->header.presets)
    {
        MaterialValues set;
        for (const auto& [name, value] : preset.values)
            if (name == "LitColor")
                set[name] = MaterialValue::MakeColor(value);
        const bool lit = preset.label == "Dust Motes" || preset.label == "Ash" || preset.label == "Rain" || preset.label == "Snow";
        CHECK_MESSAGE(ParticlesLit(sharp->header, set) == lit, preset.label);
    }
    // Not on a surface shader, and a shader with nothing marked never is.
    ShaderHeader plain;
    std::vector<std::string> errors;
    REQUIRE(ParseShaderHeader("// [Shader] name \"P\" model Particles\n// [Property] color Tint = (1, 1, 1) \"Tint\"\n", plain, errors));
    CHECK_FALSE(ParticlesLit(plain, {}));
    ShaderHeader surface;
    REQUIRE(ParseShaderHeader("// [Shader] name \"S\" model Standard\n// [Property] color Tint = (1, 1, 1) \"Tint\" lit\n", surface, errors));
    CHECK_FALSE(ParticlesLit(surface, {}));
}

TEST_CASE("Lit particles (P2a): the fog's grid runs for them with no fog, the scene's own fog kept")
{
    shader::FogConstants none;
    std::memset(static_cast<void*>(&none), 0, sizeof(none));
    const shader::FogConstants made = FogForParticles(none, 40.f);
    CHECK(made.enabled == 1u);
    CHECK(made.density == 0.f);   // (nothing but the particles' light shows)
    CHECK(made.maxDistance == doctest::Approx(40.f));
    // The spray's no-thickness fog already: the further reach.
    CHECK(FogForParticles(FogForSpray(none, 100.f), 40.f).maxDistance == doctest::Approx(100.f));
    CHECK(FogForParticles(FogForSpray(none, 20.f), 40.f).maxDistance == doctest::Approx(40.f));
    // A real fog: unchanged.
    shader::FogConstants fog = made;
    fog.density = 0.01f;
    fog.maxDistance = 128.f;
    CHECK(FogForParticles(fog, 300.f).maxDistance == doctest::Approx(128.f));
    CHECK(FogForParticles(fog, 300.f).density == doctest::Approx(0.01f));
}

TEST_CASE("Particle lights (P2b): the emitter's Lights, None by default; Flames light the scene")
{
    const ValueType* type = FindValueType("ParticleEmitter");
    REQUIRE(type);
    const Json::Value fields = WithDefaults(*type, Json::Value(Json::objectValue));
    CHECK(ChoiceField(*type, fields, "lights") == 0);
    const ParticleEmitter plain;
    CHECK(plain.lights == ParticleEmitter::Lights::None);
    CHECK(fields["lightStrength"].asFloat() == doctest::Approx(plain.lightStrength));
    CHECK(fields["maxLights"].asInt() == int(plain.maxLights));
    const ValueField* lights = FindValueField(*type, "lights");
    REQUIRE(lights);
    CHECK(ChoiceNames(*lights) == std::vector<std::string>{ "None", "One for the Emitter", "One per Particle" });

    const SurfaceShaderLibrary library = LibraryShaders();
    const SurfaceShader* sharp = library.Find(kParticlesSharpShader);
    REQUIRE(sharp);
    for (const ShaderPreset& preset : sharp->header.presets)
    {
        int chosen = -1;
        for (const auto& [name, value] : preset.values)
            if (name == std::string(kEmitterPresetPrefix) + "lights")
                chosen = int(value.x);
        CHECK_MESSAGE(chosen == (preset.label == "Flames" || preset.label == "Torch Flame" ? 1 : 0), preset.label);
    }
}

TEST_CASE("Smoke (P3): Particles Soft is a `soft` Particles shader, its particles into the fog's grid")
{
    const SurfaceShaderLibrary library = LibraryShaders();
    const SurfaceShader* soft = library.Find(kParticlesSoftShader);
    REQUIRE(soft);
    CHECK(soft->header.name == "Particles Soft");
    CHECK(soft->header.model == ShadingModel::Particles);
    CHECK(soft->header.soft);
    CHECK_FALSE(library.Find(kParticlesSharpShader)->header.soft);
    for (const char* name : { "Color", "Density", "StartSize", "EndSize", "FadeIn", "FadeOut" })
        CHECK_MESSAGE(soft->header.Find(name), name);
    std::set<std::string> presets;
    for (const ShaderPreset& preset : soft->header.presets)
        presets.insert(preset.label);
    CHECK(presets == std::set<std::string>{ "Default", "Campfire Smoke", "Steam", "Dust Cloud" });
    // Both in the switch the simulation runs.
    const std::string generated = GenerateSurfaceShaders(library.Shaders());
    CHECK(generated.find("Particle_" + std::to_string(library.IndexOf(kParticlesSoftShader)) + "(input, o);") != std::string::npos);
    // `soft` only on a Particles shader.
    ShaderHeader header;
    std::vector<std::string> errors;
    CHECK(ParseShaderHeader("// [Shader] name \"S\" model Particles soft\n", header, errors));
    CHECK(header.soft);
    ShaderHeader wrong;
    CHECK_FALSE(ParseShaderHeader("// [Shader] name \"W\" model Standard soft\n", wrong, errors));
}

TEST_CASE("Smoke (P3): its volume covers the soft emitters' boxes, each axis in its own small whole cells that hold still")
{
    const uint32_t high = FOG_SMOKE_CELLS;
    // None: no volume.
    CHECK(SmokeVolumeFor({}, float3(0.f), 150.f, high).cells == 0);
    // A tall plume, 12 m wide and 24 m high: cells twice as tall as they're wide (12.5 cm, 25 cm).
    const ParticleBox plume{ float3(4.f, 0.f, -6.f), float3(16.f, 24.f, 6.f) };
    const SmokeVolume one = SmokeVolumeFor({ plume }, float3(0.f), 150.f, high);
    CHECK(one.cells == high);
    CHECK(one.cell.x == doctest::Approx(0.15f));   // (12 / 96 = 0.125, up to whole 5 cm steps)
    CHECK(one.cell.y == doctest::Approx(0.25f));
    CHECK(one.cell.z == doctest::Approx(0.15f));
    for (int axis = 0; axis < 3; ++axis)
    {
        const float span = one.cell[axis] * float(one.cells);
        CHECK(one.origin[axis] <= plume.low[axis] + 1e-4f);
        CHECK(one.origin[axis] + span >= plume.high[axis] - 1e-4f);
        CHECK(std::abs(one.origin[axis] / one.cell[axis] - std::round(one.origin[axis] / one.cell[axis])) < 1e-3f);   // (on whole cells)
    }
    // The same again: the same volume (a still emitter's smoke doesn't shift).
    const SmokeVolume again = SmokeVolumeFor({ plume }, float3(0.f), 150.f, high);
    CHECK(all(again.cell == one.cell));
    CHECK(all(again.origin == one.origin));
    // A tiny box: never under 10 cm cells.
    const ParticleBox tiny{ float3(-0.5f), float3(0.5f) };
    CHECK(SmokeVolumeFor({ tiny }, float3(0.f), 150.f, high).cell.x == doctest::Approx(kSmokeSmallestCell));
    // Two far apart: one volume over both, coarser along the line between them only.
    const SmokeVolume two = SmokeVolumeFor({ { float3(-45.f, -5.f, -5.f), float3(-35.f, 5.f, 5.f) }, { float3(35.f, -5.f, -5.f), float3(45.f, 5.f, 5.f) } },
        float3(0.f), 150.f, high);
    CHECK(two.cell.x >= 90.f / float(high));
    CHECK(two.cell.y == doctest::Approx(0.15f));
    CHECK(two.origin.x <= -45.f);
    CHECK(two.origin.x + two.cell.x * float(high) >= 45.f);
    // Kept near the camera: a box past `most` is cut.
    const SmokeVolume near = SmokeVolumeFor({ { float3(-1000.f), float3(1000.f) } }, float3(0.f), 100.f, high);
    CHECK(near.cell.x * float(high) <= 200.f + 2.f * kSmokeCellStep * float(high));
    // Its cells and memory: always 96 a side, about 20 MB, once for all smoke (no Smoke Detail since 2026-11-02).
    CHECK(high == 96);
    CHECK(SmokeVolumeBytes() == 96ull * 96 * 96 * 24);
    CHECK(SmokeVolumeBytes() < 22ull * 1024 * 1024);
}

TEST_CASE("Particle bounds (P3): where an emitter's particles can get, up the plume and down the wind")
{
    shader::ParticleEmitterData e = Zeroed<shader::ParticleEmitterData>();
    e.position = float3(10.f, 0.f, 0.f);
    e.axisX = float3(1.f, 0.f, 0.f);
    e.axisY = float3(0.f, 1.f, 0.f);
    e.axisZ = float3(0.f, 0.f, 1.f);
    e.lifetime = 4.f;
    e.speed = 1.f;
    e.cosSpread = 1.f;   // (straight up)
    // Rising 4 m: the box reaches up 4 m (and the margin), not down or out as far.
    const ParticleBox still = ParticleBounds(e, float3(0.f));
    CHECK(still.high.y == doctest::Approx(4.f + kParticleBoundsMargin));
    CHECK(still.low.y == doctest::Approx(-kParticleBoundsMargin));
    CHECK(still.high.x == doctest::Approx(10.f + kParticleBoundsMargin));
    // Hot air (negative Gravity) carries them higher.
    e.gravity = -0.1f;
    CHECK(ParticleBounds(e, float3(0.f)).high.y > still.high.y + 5.f);
    e.gravity = 0.f;
    // The Wind carries them downwind (as far as it would in their lifetime, at most), the box
    // stretching that way only; with Wind 0 on the emitter, not at all.
    const float3 wind(2.f, 0.f, 0.f);
    CHECK(ParticleBounds(e, wind).high.x == doctest::Approx(still.high.x));
    e.wind = 1.f;
    const ParticleBox blown = ParticleBounds(e, wind);
    CHECK(blown.high.x > still.high.x + 4.f);
    CHECK(blown.high.x < still.high.x + 8.f + 1e-3f);
    CHECK(blown.low.x == doctest::Approx(still.low.x));
    // A wide cone: out to the sides as well.
    e.wind = 0.f;
    e.cosSpread = 0.f;   // (90 degrees)
    const ParticleBox wide = ParticleBounds(e, float3(0.f));
    CHECK(wide.high.z == doctest::Approx(4.f + kParticleBoundsMargin).epsilon(0.01));
    CHECK(wide.low.z == doctest::Approx(-4.f - kParticleBoundsMargin).epsilon(0.01));
    // The strongest wind: the Wind's Strength and gusts, a half more at full turbulence.
    CHECK(StrongestWind(float3(1.f, 0.f, 0.f), 2.f, 1.f, 1.f).x == doctest::Approx(4.5f));
    CHECK(StrongestWind(float3(0.f), 2.f, 1.f, 1.f).x == 0.f);
}

TEST_CASE("Particle Emitter: no Smoke Detail (an old saved one is left), Max Distance 100 by default")
{
    const ValueType* type = FindValueType("ParticleEmitter");
    REQUIRE(type);
    CHECK_FALSE(FindValueField(*type, "smokeDetail"));   // (2026-11-02: the smoke always at its finest)
    CHECK(ParticleEmitter().maxDistance == 100.f);   // (2026-11-02: was 60)
}

TEST_CASE("Solid particles (P4): Particles Solid is a `solid` Particles shader, its pieces a Prefab's mesh")
{
    const SurfaceShaderLibrary library = LibraryShaders();
    const SurfaceShader* solid = library.Find(kParticlesSolidShader);
    REQUIRE(solid);
    CHECK(solid->header.name == "Particles Solid");
    CHECK(solid->header.model == ShadingModel::Particles);
    CHECK(solid->header.solid);
    CHECK_FALSE(solid->header.soft);
    CHECK_FALSE(library.Find(kParticlesSharpShader)->header.solid);
    CHECK_FALSE(library.Find(kParticlesSoftShader)->header.solid);
    for (const char* name : { "Size", "SizeVariety", "Spin", "ShrinkOut", "Bounce", "Friction" })
        CHECK_MESSAGE(solid->header.Find(name), name);
    std::set<std::string> presets;
    for (const ShaderPreset& preset : solid->header.presets)
        presets.insert(preset.label);
    CHECK(presets == std::set<std::string>{ "Default", "Debris", "Debris Burst", "Falling Leaves" });
    // In the switch the simulation runs; its spin read into the particle.
    const std::string generated = GenerateSurfaceShaders(library.Shaders());
    CHECK(generated.find("Particle_" + std::to_string(library.IndexOf(kParticlesSolidShader)) + "(input, o);") != std::string::npos);
    std::ifstream file(kSource + "/shaders/" + solid->include, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(file)), {});
    CHECK(text.find("o.spin =") != std::string::npos);
    CHECK(text.find("o.bounce =") != std::string::npos);   // (P4b: what they do when they hit)
    CHECK(text.find("o.friction =") != std::string::npos);
    // `solid` only on a Particles shader, and not with `soft`.
    ShaderHeader header;
    std::vector<std::string> errors;
    CHECK(ParseShaderHeader("// [Shader] name \"S\" model Particles solid\n", header, errors));
    CHECK(header.solid);
    ShaderHeader wrong;
    CHECK_FALSE(ParseShaderHeader("// [Shader] name \"W\" model Standard solid\n", wrong, errors));
    ShaderHeader both;
    CHECK_FALSE(ParseShaderHeader("// [Shader] name \"B\" model Particles soft solid\n", both, errors));
}

TEST_CASE("Solid particles (P4): the emitter's Prefab, none by default, read from its fields")
{
    const ValueType* type = FindValueType("ParticleEmitter");
    REQUIRE(type);
    const ValueField* prefab = FindValueField(*type, "prefab");
    REQUIRE(prefab);
    CHECK(prefab->kind == ValueKind::Prefab);
    CHECK(ParticleEmitter().prefab.IsNull());
    SceneWorld world;
    flecs::entity entity = world.World().entity();
    Json::Value fields(Json::objectValue);
    fields["prefab"] = "5b0d7c2e91a34f6e8c41d2f07a9e3b16";
    type->set(entity, WithDefaults(*type, fields), true);
    const ParticleEmitter* emitter = entity.try_get<ParticleEmitter>();
    REQUIRE(emitter);
    CHECK(emitter->prefab.ToString() == "5b0d7c2e91a34f6e8c41d2f07a9e3b16");
}

TEST_CASE("Bursts (P5): Burst at once when it starts, again every Burst Every, in turn with Rate's newborns")
{
    ParticleBook book;
    EmitterSeen emitter = Emitter(9, 10.f, 2.f);
    emitter.settings.burst = 30;
    emitter.settings.burstEvery = 1.f;
    // Room for Rate's and the bursts alive at once (three bursts over a 2 s life, and one's share more).
    const uint32_t capacity = EmitterCapacity(emitter.settings);
    CHECK(capacity >= 20u + 90u);
    const std::vector<EmitterSeen> seen = { emitter };
    uint32_t nextSlot = ~0u;
    int bursts = 0;
    uint64_t born = 0;
    for (int frame = 0; frame < 150; ++frame)   // 2.5 seconds
    {
        const ParticlePlan plan = book.Update(seen, float3(0.f), 1.f / 60.f);
        REQUIRE(plan.emitters.size() == 1);
        const shader::ParticleEmitterData& e = plan.emitters[0];
        CHECK(e.capacity == capacity);
        if (frame == 0)
        {
            CHECK(e.burstCount == 30u);   // (when it starts)
            CHECK(e.burstAge == 0.f);
        }
        if (e.burstCount > 0)
        {
            ++bursts;
            CHECK(e.burstCount == 30u);
            CHECK(e.burstAge >= 0.f);
            CHECK(e.burstAge < 1.f / 60.f + 1e-4f);
        }
        if (e.spawnCount > 0)
        {
            // (Still in turn: the burst takes the slots after the last frame's last, Rate's after it.)
            if (nextSlot != ~0u)
                CHECK(e.spawnSlot == nextSlot);
            nextSlot = (e.spawnSlot + e.spawnCount) % e.capacity;
        }
        CHECK(e.burstCount <= e.spawnCount);
        born += e.spawnCount;
    }
    CHECK(bursts == 3);                 // at the start, at 1 s and at 2 s
    CHECK(born >= 90u + 24u);           // and 2.5 s at 10 a second
    CHECK(born <= 90u + 26u);
    // Burst Every 0: one burst only, when it starts.
    ParticleBook once;
    EmitterSeen single = Emitter(10, 0.f, 1.f);
    single.settings.burst = 12;
    const std::vector<EmitterSeen> alone = { single };
    uint64_t total = 0;
    for (int frame = 0; frame < 200; ++frame)
        total += once.Update(alone, float3(0.f), 1.f / 60.f).emitters[0].spawnCount;
    CHECK(total == 12u);
    CHECK(EmitterCapacity(single.settings) == PARTICLE_CHUNK);
}

TEST_CASE("Game code's particles (P5): stopped, none at Rate or in its own bursts; a burst asked for still comes")
{
    ParticleBook book;
    EmitterSeen emitter = Emitter(11, 60.f, 1.f);
    emitter.settings.burst = 10;
    emitter.settings.burstEvery = 0.5f;
    emitter.settings.emitting = false;
    std::vector<EmitterSeen> seen = { emitter };
    uint64_t born = 0;
    for (int frame = 0; frame < 60; ++frame)
        born += book.Update(seen, float3(0.f), 1.f / 60.f).emitters[0].spawnCount;
    CHECK(born == 0u);
    // A burst asked for (its count, given off together).
    seen[0].settings.pendingBurst = 6;
    const ParticlePlan plan = book.Update(seen, float3(0.f), 1.f / 60.f);
    CHECK(plan.emitters[0].spawnCount == 6u);
    CHECK(plan.emitters[0].burstCount == 6u);
    // Playing again: Rate's come.
    seen[0].settings.pendingBurst = 0;
    seen[0].settings.emitting = true;
    born = 0;
    for (int frame = 0; frame < 60; ++frame)
        born += book.Update(seen, float3(0.f), 1.f / 60.f).emitters[0].spawnCount;
    CHECK(born >= 60u);
}

TEST_CASE("Burst At Start (P5): off, no burst when it starts; Burst Every's still come, and game code's")
{
    ParticleBook book;
    EmitterSeen emitter = Emitter(12, 0.f, 2.f);
    emitter.settings.burst = 40;
    emitter.settings.burstAtStart = false;
    CHECK(EmitterCapacity(emitter.settings) >= 40u);   // (its room kept all the same)
    std::vector<EmitterSeen> seen = { emitter };
    CHECK(book.Update(seen, float3(0.f), 1.f / 60.f).emitters[0].spawnCount == 0u);
    seen[0].settings.pendingBurst = 40;
    CHECK(book.Update(seen, float3(0.f), 1.f / 60.f).emitters[0].burstCount == 40u);
    // With Burst Every, the later ones come.
    ParticleBook every;
    seen[0].settings.pendingBurst = 0;
    seen[0].settings.burstEvery = 0.5f;
    uint64_t born = 0;
    for (int frame = 0; frame < 45; ++frame)   // 0.75 s: one, at 0.5 s
        born += every.Update(seen, float3(0.f), 1.f / 60.f).emitters[0].spawnCount;
    CHECK(born == 40u);
    CHECK(ParticleEmitter().burstAtStart);
}

TEST_CASE("Bursts (P5): the burst at start comes once while the emitter stays on, not again back within Max Distance")
{
    ParticleBook book;
    EmitterSeen emitter = Emitter(13, 0.f, 1.f);
    emitter.settings.burst = 20;
    const std::vector<EmitterSeen> seen = { emitter };
    CHECK(book.Update(seen, float3(0.f), 1.f / 60.f).emitters[0].burstCount == 20u);
    // Out of range (beyond 50 m), then back: no second burst.
    CHECK(book.Update(seen, float3(500.f, 0.f, 0.f), 1.f / 60.f).emitters.empty());
    CHECK(book.Update(seen, float3(0.f), 1.f / 60.f).emitters[0].burstCount == 0u);
    // Switched off (gone from what the scene shows) and on again: it bursts again.
    book.Update({}, float3(0.f), 1.f / 60.f);
    CHECK(book.Update(seen, float3(0.f), 1.f / 60.f).emitters[0].burstCount == 20u);
}

TEST_CASE("Particles' fog grid reach (no Fog): steady as the camera moves, grown or shrunk only past its room")
{
    const float first = SteadyParticleReach(23.f, 0.f);
    CHECK(first == doctest::Approx(30.f));    // (23 m with a quarter more, up to whole 10 m)
    // Moving about: kept.
    CHECK(SteadyParticleReach(24.f, first) == first);
    CHECK(SteadyParticleReach(19.f, first) == first);
    CHECK(SteadyParticleReach(30.f, first) == first);
    // Further than it holds: grown; much nearer: shrunk.
    CHECK(SteadyParticleReach(31.f, first) == doctest::Approx(40.f));
    CHECK(SteadyParticleReach(12.f, first) == doctest::Approx(20.f));
    CHECK(SteadyParticleReach(0.f, first) == first);
}

TEST_CASE("Flipbooks in mirrors (P5): the mirror rays' picture kept in step with the one on screen")
{
    // (Shaders: no GPU here, so their text. Both read the sheet the same way, drop the same faint
    // alpha, and grow the shape to hold a turned picture's corners.)
    auto read = [](const std::string& path) {
        std::ifstream file(kSource + "/shaders/" + path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(file), {});
    };
    const std::string screen = read("particles/Draw.hlsl");
    const std::string mirror = read("particles/ParticleShape.hlsli");   // (shared with the reference, P5d)
    const std::string boxes = read("particles/Shapes.hlsl");
    REQUIRE(!mirror.empty());
    for (const char* shared : { "saturate((picture.a - 0.02) / 0.98)", "float2(xy.x, -xy.y) * 0.5 + 0.5", "cos(p.rotation)" })
    {
        INFO(shared);
        CHECK(screen.find(shared) != std::string::npos);
        CHECK(mirror.find(shared) != std::string::npos);
    }
    CHECK(mirror.find("ParticleFlipbookOnRay(p.texture") != std::string::npos);
    CHECK(boxes.find("p.texture >= 0 ? 1.4143") != std::string::npos);
}

TEST_CASE("Reference renderer's particles (P5d): the same shapes as real time's, every sharp one's boxes")
{
    // (Shaders: no GPU here, so their text.)
    auto read = [](const std::string& path) {
        std::ifstream file(kSource + "/shaders/" + path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(file), {});
    };
    const std::string reference = read("pathtrace/ReferenceParticles.hlsli");
    const std::string mirrors = read("particles/ParticleShapes.hlsli");
    REQUIRE(!reference.empty());
    // One shape for both: the real-time mirror rays' and the reference's.
    CHECK(reference.find("#include \"particles/ParticleShape.hlsli\"") != std::string::npos);
    CHECK(mirrors.find("#include \"particles/ParticleShape.hlsli\"") != std::string::npos);
    CHECK(reference.find("ParticleShapeOnRay(p, origin, dir, t)") != std::string::npos);
    // The reference sees the particles that aren't reflected too, from the camera.
    CHECK(read("particles/Shapes.hlsl").find("g_Shapes.all != 0u") != std::string::npos);
    CHECK(reference.find("!direct && p.reflected < 0.5") != std::string::npos);
    CHECK(read("pathtrace/PathTracePath.hlsli").find("ReferenceParticlesAlong(origin, dir, reach, bounce == 0") != std::string::npos);
}

TEST_CASE("Reference renderer's smoke (P5d): tracked through the real-time smoke's volume, bounded by its thickest cell")
{
    auto read = [](const std::string& path) {
        std::ifstream file(kSource + "/shaders/" + path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(file), {});
    };
    const std::string smoke = read("pathtrace/ReferenceSmoke.hlsli");
    REQUIRE(!smoke.empty());
    // The resolve keeps the bound (an atomic max over the cells' extinction).
    CHECK(read("fog/FogSmoke.hlsl").find("u_SmokeMost.InterlockedMax") != std::string::npos);
    // Paths stop in it, and the shadow rays are dimmed by it: the sun's, the lights' at the fog and
    // particles, and at surfaces.
    const std::string common = read("pathtrace/PathTraceCommon.hlsli");
    CHECK(read("pathtrace/PathTracePath.hlsli").find("MediumCollision(origin, dir") != std::string::npos);
    size_t shadows = 0;
    for (size_t at = common.find("MediumTransmittanceTraced("); at != std::string::npos; at = common.find("MediumTransmittanceTraced(", at + 1))
        ++shadows;
    CHECK(shadows == 3);
    // Scattering as the real-time smoke does.
    CHECK(read("pathtrace/PathTracePath.hlsli").find("atParticle.forward = FOG_SMOKE_ANISOTROPY") != std::string::npos);
}

TEST_CASE("Move With Emitter (2026-11-17): 0 by default; the share the simulation carries the living ones along, with the emitter's move")
{
    const ValueType* type = FindValueType("ParticleEmitter");
    REQUIRE(type);
    bool found = false;
    for (const ValueField& field : type->fields)
        if (std::string(field.name) == "moveWithEmitter")
        {
            found = true;
            CHECK(field.defaults[0] == 0.f);   // (as before: particles stay where they're born)
            CHECK(field.max == 1.f);
        }
    CHECK(found);
    ParticleBook book;
    EmitterSeen torch = Emitter(7, 100.f, 1.f);
    torch.settings.moveWithEmitter = 0.8f;
    book.Update({ torch }, float3(0.f), 1.f / 60.f);
    torch.position = float3(0.1f, 0.f, 0.f);   // (carried at 6 m/s)
    const ParticlePlan plan = book.Update({ torch }, float3(0.f), 1.f / 60.f);
    REQUIRE(plan.emitters.size() == 1);
    CHECK(plan.emitters[0].follow == doctest::Approx(0.8f));
    CHECK(plan.emitters[0].position.x == doctest::Approx(0.1f));
    CHECK(plan.emitters[0].previousPosition.x == doctest::Approx(0.f));   // (the move the shader carries them by)
    torch.settings.moveWithEmitter = 7.f;
    CHECK(book.Update({ torch }, float3(0.f), 1.f / 60.f).emitters[0].follow == 1.f);
}

TEST_CASE("Particles: an emitter scaled with its object, its start radius, speed, gravity, turbulence and particles' size alike")
{
    // (2026-11-18: "Particle effects affected by transform scale.")
    SceneWorld world;
    SceneDocument document(world);
    document.SetPrefab(kEmitterPrefab, "Sparks.prefab", EmitterPrefab());
    const flecs::entity a = document.AddInstance(kEmitterPrefab, float3(0.f));
    SceneDocument::Placement placement = document.GetPlacement(a);
    placement.scale = float3(2.f, 2.f, 2.f);
    document.SetPlacement(a, placement);
    world.UpdateTransforms();
    const ParticleEmitter defaults;
    std::vector<EmitterSeen> seen = SceneEmitters(world);
    REQUIRE(seen.size() == 1);
    CHECK(seen[0].sizeScale == doctest::Approx(2.f));
    CHECK(seen[0].settings.radius == doctest::Approx(defaults.radius * 2.f));
    CHECK(seen[0].settings.speed == doctest::Approx(defaults.speed * 2.f));
    CHECK(seen[0].settings.rate == doctest::Approx(100.f));   // (how many: the same)
    CHECK(seen[0].settings.lifetime == doctest::Approx(defaults.lifetime));   // (timing: the same)
    CHECK(seen[0].up.y == doctest::Approx(1.f));   // (its axes still unit length)

    // On the GPU: the size scale in the emitter's data, the bounds grown with it.
    ParticleBook book;
    const ParticlePlan plan = book.Update(seen, float3(0.f), 0.016f);
    REQUIRE(plan.emitters.size() == 1);
    CHECK(ParticleSizeScale(plan.emitters[0]) == doctest::Approx(2.f));
    CHECK(plan.emitters[0].radius == doctest::Approx(defaults.radius * 2.f));

    // A non-uniform scale: its average (the cube root of its volume).
    placement.scale = float3(1.f, 8.f, 1.f);
    document.SetPlacement(a, placement);
    world.UpdateTransforms();
    seen = SceneEmitters(world);
    CHECK(seen[0].sizeScale == doctest::Approx(2.f));
    // Unscaled: as before, the data's spare slot read as 1.
    shader::ParticleEmitterData blank;
    std::memset(static_cast<void*>(&blank), 0, sizeof(blank));
    CHECK(ParticleSizeScale(blank) == doctest::Approx(1.f));
}
