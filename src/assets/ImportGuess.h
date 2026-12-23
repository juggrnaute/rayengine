// RayEngine - the Import Assistant's guesses (docs/plans/asset-import.md, "How the guesses work"):
// from a pack's texture names and pictures and its meshes, what each texture is, which textures make
// a material and with which surface shader, which material each mesh slot gets, and each prefab's
// collider. Each guess says how sure it is: Sure when the name and the picture (or the shape) agree,
// Guess when only one speaks, None when they disagree or nothing does (left for the user). Nothing
// here writes a file: the Assistant shows these for the user to check first. Plain data, tested.
// Copyright (c) 2026 RayEngine contributors.

#pragma once

#include "assets/MaterialAsset.h"
#include "assets/MeshData.h"
#include "assets/PackFiles.h"
#include "assets/TextureCompress.h"
#include "project/Guid.h"

#include <donut/core/math/math.h>

#include <cstdint>
#include <string>
#include <vector>

namespace ray
{
    enum class ImportConfidence { None, Guess, Sure };
    const char* ImportConfidenceName(ImportConfidence confidence);   // "none", "guess", "sure"

    // What a texture is.
    enum class TextureMap
    {
        Unknown,
        BaseColor,
        Normal,
        Roughness,
        Smoothness,     // roughness, inverted (gloss)
        Metallic,
        Occlusion,      // not needed: the path tracer works occlusion out itself
        Height,
        Emission,
        Opacity,
        Packed,         // several maps in its channels (ORM, ARM, a Mask Map, Metallic Smoothness)
        Specular,       // the older specular workflow: not read
        Translucency,
    };
    const char* TextureMapName(TextureMap map);   // "Base colour", "Normal", ...

    // What a picture looks like, from a sample of its pixels.
    struct ImageLook
    {
        bool known = false;          // false: the picture couldn't be read (the name alone decides)
        bool normalLike = false;     // averages light blue, about (0.5, 0.5, 1): a normal map
        bool grey = false;           // its red, green and blue alike: a single value per pixel
        bool channelsDiffer = false; // its channels carry different pictures: a packed map
        bool flat = false;           // one colour all over (a 16 x 16 swatch: Bistro's metal-rough maps)
        float mean[3] = {};          // its red, green and blue on average (0 to 1)
        float most = 0.f;            // its most varied channel's spread (standard deviation, 0 to 1)
        bool usesAlpha = false;      // some of it see-through
        uint8_t lowestAlpha = 255;   // its clearest pixel's alpha (every pixel looked at, not a sample)
    };
    ImageLook LookAtImage(const TextureImage& image);
    // A map named Specular that is really occlusion, roughness and metalness in red, green and blue:
    // its channels hold unrelated pictures, or it is nearly one colour with occlusion high and metalness
    // all or nothing (Zero-Day's floor: 1, 0.04, 0, its roughness varying a little), which an old
    // specular colour (grey, or a metal's tint, its blue in between) isn't.
    bool SpecularLooksPacked(const ImageLook& look);

    // A texture's map from its name alone (Unknown: nothing in its name says).
    TextureMap MapFromName(const std::string& fileName);
    // The material a texture belongs to: its name without prefix, map and size words
    // ("T_Column_01_BaseColor_4K.png" is "Column_01"). Empty if nothing is left.
    std::string MaterialKey(const std::string& fileName);

    struct TextureInput
    {
        std::string path;            // as given (folder and file)
        int width = 0;
        int height = 0;
        ImageLook look;
    };

    struct TextureGuess
    {
        std::string path;
        TextureMap map = TextureMap::Unknown;
        ImportConfidence confidence = ImportConfidence::None;
        std::string why;             // "by name, bluish"
        std::string material;        // its MaterialKey
        int width = 0;
        int height = 0;
        bool duplicate = false;      // the same map of the same material at another, smaller size
    };
    TextureGuess GuessTexture(const TextureInput& texture);

    // One slot of a material filled from a texture.
    struct SlotGuess
    {
        std::string property;        // the shader's: "BaseColorMap", "RoughnessMap"
        std::string texture;         // its path
        uint8_t channel = 0;         // a `channel` property's: 0 red .. 3 alpha
        bool invert = false;
        ImportConfidence confidence = ImportConfidence::None;
        std::string why;
    };

    // A texture no material uses, and why ("occlusion: worked out by the path tracer").
    struct UnusedTexture
    {
        std::string path;
        std::string why;
        bool needed = false;         // false: Tidy may offer it; true: kept (a kind not read yet)
    };

    struct MaterialGuess
    {
        std::string key;             // "Column_01"
        std::string name;            // "M_Column_01"
        Guid shader;
        ImportConfidence shaderConfidence = ImportConfidence::Guess;
        std::string shaderWhy;
        std::vector<SlotGuess> slots;
        bool emission = false;       // an emission map: its Emission colour set to white
        MaterialValues values;       // numbers and colours read from the pack's material (a tint, Metallic)
        bool cutout = false;         // holes where its Opacity Map, or the base colour's alpha, is below alphaClip
        float alphaClip = 0.5f;
        bool make = true;            // ticked: made (off for one no prefab uses)
        std::string source;          // the pack's material file it came from ("" a guess from names)
    };

    // A mesh, as the guesses need it.
    struct MeshFacts
    {
        std::string path;
        std::vector<std::string> slots;     // its material slots' names, in file order
        donut::math::box3 bounds = donut::math::box3::empty();
        uint32_t triangles = 0;
        uint32_t vertices = 0;
        double volume = 0.0;                // enclosed, cubic metres (only meaningful for a closed mesh)
        // Per material slot (as `slots`): its triangles' area in the world (square metres, as imported)
        // and in UV space (1 is the whole texture once; tiling counts each repeat). Their ratio is how
        // many times a texture covers each square metre: its texel density (TextureSizing.h).
        struct Surface { double worldArea = 0.0, uvArea = 0.0; };
        std::vector<Surface> surfaces;
        // A file of separate objects (LooksLikeSeparateObjects): measured one by one too (MeasureObjects,
        // their paths "<file>><name>"), each its own prefab; the file itself gets none.
        bool split = false;
        std::vector<std::string> objects;   // its objects' names, when it holds two or more
        // An object's (MeasureObjects): where its pivot is in its file. Its own mesh is centred there, so a
        // part made of it goes there to stand where the file put it.
        donut::math::float3 origin = { 0.f, 0.f, 0.f };
    };
    MeshFacts MeasureMesh(const std::string& path, const MeshData& mesh);
    // A file of several objects laid out apart (a sheet of props), not one thing in parts (a car and its
    // wheels): most of its objects' boxes don't overlap.
    bool LooksLikeSeparateObjects(const MeshData& mesh);
    // Each object's facts, at its own origin, with only the slots it uses.
    std::vector<MeshFacts> MeasureObjects(const std::string& path, const MeshData& mesh);
    // Whether a pack's own prefabs draw two or more of a file's objects one by one: it treats them as
    // separate props, so the file is split whatever its layout.
    bool PackSplitsMesh(const PackFiles& pack, const std::string& mesh);
    // About how much graphics memory a mesh takes: its vertices and triangles and its ray tracing
    // structure (a rough figure for the review, not a measurement).
    uint64_t MeshMemoryEstimate(const MeshFacts& mesh);
    // Heavy: a still-render model, warned about in the review (over a million triangles or 100 MB).
    bool MeshIsHeavy(const MeshFacts& mesh);

    enum class ColliderGuess { None, Box, Convex, Mesh };
    const char* ColliderGuessName(ColliderGuess collider);

    struct SlotMaterialGuess
    {
        std::string slot;            // the mesh's slot name
        std::string material;        // a MaterialGuess's key; empty: none found
        ImportConfidence confidence = ImportConfidence::None;
        std::string why;
    };

    struct PrefabGuess
    {
        std::string name;            // "Prop_Column_01" (the mesh's name without SM_)
        std::string mesh;            // its path
        std::vector<SlotMaterialGuess> materials;   // one per mesh slot
        ColliderGuess collider = ColliderGuess::Convex;
        ImportConfidence colliderConfidence = ImportConfidence::Guess;
        std::string colliderWhy;
        uint64_t memory = 0;
        bool heavy = false;
        // Parts (chosen on the Prefabs page, never guessed): one prefab for a file of several objects, these its
        // parts (each an object's own guess); `mesh` the file, `materials` none of its own.
        std::vector<PrefabGuess> parts;
    };
    ColliderGuess GuessCollider(const MeshFacts& mesh, ImportConfidence& confidence, std::string& why);

    struct ImportGuesses
    {
        std::vector<TextureGuess> textures;
        std::vector<MaterialGuess> materials;
        std::vector<UnusedTexture> unused;
        std::vector<PrefabGuess> prefabs;
    };
    // With a pack's own material files (PackFiles), its materials and slots come from them, marked sure;
    // names fill in only what they don't say.
    ImportGuesses GuessImport(const std::vector<TextureInput>& textures, const std::vector<MeshFacts>& meshes,
        const PackFiles& pack = {});
}
