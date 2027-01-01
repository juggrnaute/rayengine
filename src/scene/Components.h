// RayEngine - the core scene components. Plain data only; behaviour lives in systems.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "project/Guid.h"
#include "scene/Flecs.h"

#include <donut/core/math/math.h>
#include <json/json.h>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace ray
{
    // Display name (not unique; flecs entity names stay unused so duplicates are fine).
    struct Name
    {
        std::string value;
    };

    // Position, rotation and scale relative to the parent (or the world, with no parent).
    // Change it through SceneWorld::SetTransform so the world transform gets recomputed.
    struct Transform
    {
        donut::math::float3 position = { 0.f, 0.f, 0.f };
        donut::math::quat rotation = donut::math::quat::identity();
        donut::math::float3 scale = { 1.f, 1.f, 1.f };
    };

    // Object-to-world transform, derived from Transform and the parent chain. Never set by hand.
    // (Last frame's transform, for motion vectors, is kept by the GPU scene for the instances that
    // just moved, not here: static objects would pay 48 bytes each for a copy of this.)
    // A tag: the entity's last move was a jump, not motion (an Ocean's tiles stepping with the
    // camera, water W3), so the GPU scene gives it no motion: last frame's transform is the new one.
    struct Teleported {};

    struct WorldTransform
    {
        donut::math::affine3 value = donut::math::affine3::identity();
    };

    // The render mesh drawn at this entity: an index into the MeshTable. Derived: for prefabs and
    // their instances it is worked out from MeshAsset and MaterialSlots (scene/RenderVariants).
    struct StaticMesh
    {
        uint32_t mesh = UINT32_MAX;
    };

    // ---- Prefab components (saved in prefab files; instances inherit them, see SceneDocument) ----

    // Which mesh asset to draw. In files: "StaticMesh#<tag>" : { "mesh" : "<guid>" }, and for a
    // skinned mesh optionally "animated" : false (animation A3).
    struct MeshAsset
    {
        Guid mesh;
        // A skinned mesh only (ignored for others): on (the default), an Animator moves it, each
        // placement with its own copy; off, it's a plain shared mesh, in the pose an Animator above it
        // holds (Hold Pose), else its rest pose. 2026-10-28: "Animated" (not "Skinned").
        bool animated = true;
    };

    // Materials for some of the mesh's slots, on top of what the mesh's sidecar assigns. In files:
    // "MaterialSlots#<tag>" : { "<slot name>" : "<material guid>" }. The Inspector calls it
    // Materials. A Static Mesh is drawn only with a Materials component (2026-10-12): a
    // Static Mesh alone is an invisible mesh, for an invisible wall once colliders use it (as
    // Unity's Mesh Filter without a Mesh Renderer).
    struct MaterialSlots
    {
        std::map<std::string, Guid> slots;
        bool present = true;   // false: an instance removed its prefab's Materials (so it isn't drawn)
    };

    // Global height fog (the fog spike, docs/plans/fog-spike.md), after Unity HDRP's Fog: dense
    // below Base Height, thinning exponentially up to Maximum Height. Settings only; the renderer
    // reads the first one that is on (and drawn: switched on, in the current stage).
    struct HeightFog
    {
        bool enabled = true;
        float attenuationDistance = 200.f;  // metres you can see through it below Base Height (mean free path)
        float baseHeight = 0.f;             // metres
        float maximumHeight = 50.f;         // metres: almost none above (about 2% of the base density); 50 from 2026-10-18 
        donut::math::float3 albedo = { 1.f, 1.f, 1.f };   // linear
        float anisotropy = 0.6f;            // -1 back, 0 even, 1 forward scattering
        float glow = 0.5f;                  // Sun Glow: a tight forward lobe added for the sun only
        float maxDistance = 128.f;          // metres: the shadowed lit fog's reach; beyond, lit by the sun and sky without shadows
        // How finely the lit fog is computed (HDRP's Volumetric Fog Quality): Global, the game's
        // graphics settings' Fog Quality (the default: 2026-10-31, so a game's settings page
        // decides it); or this fog's own preset, or Custom's own three values below, whatever the
        // game's setting (SceneFog.h resolves them: FogGridOf).
        enum class Quality { Global, Low, Medium, High, Ultra, Custom };
        Quality quality = Quality::Global;
        int cellSize = 8;                   // Custom: screen pixels per grid cell, across
        int sliceCount = 64;                // Custom: grid slices from the camera to Max Distance
        int raysPerCell = 4;                // Custom: light samples per cell per frame
        // The Fog's Shader (decision 0025): a Volume shader (null: none, the even fog) and its settings by
        // property name, as a material's.
        Guid shader;
        Json::Value settings;
        bool present = true;                // false: an instance removed its prefab's
    };

    // The sun (lights and sky L1, docs/plans/lights-and-sky.md): a light from far away, shining
    // along its entity's forward (+Z: decision 0017), rotated to aim it (a positive X tilt aims it down). Settings like the fog: the renderer takes
    // the first one that is on (and drawn). Relative units (decision 0005): Intensity is what a
    // surface facing it receives, on the emissive materials' scale.
    struct DirectionalLight
    {
        bool enabled = true;
        donut::math::float3 colour = { 1.f, 0.96f, 0.9f };   // linear
        float temperature = 6500.f;  // Kelvin: TemperatureColour's (render/ColourTemperature.h); 6500 white
        float intensity = 10.f;
        float angularDiameter = 0.53f;      // degrees: the disc drawn in the sky (the real sun's)
        // Degrees: the cone its light and shadows come from (softer shadows with a small disc: sunlight
        // scattered by haze; 2026-11-03); 0: the disc's (Angular Diameter).
        float shadowAngle = 0.f;
        bool present = true;                // false: an instance removed its prefab's
    };

    // A lamp, torch or bulb (lights and sky L2): light from a small sphere at its entity, all
    // round. Every one that is on and drawn counts. Intensity is what a surface facing it, 1 m
    // away, receives (falling off with distance squared), on the sun's scale (decision 0005).
    struct PointLight
    {
        bool enabled = true;
        donut::math::float3 colour = { 1.f, 0.92f, 0.8f };   // linear (a warm bulb)
        float temperature = 6500.f;  // Kelvin: TemperatureColour's (render/ColourTemperature.h); 6500 white
        float intensity = 10.f;
        float radius = 0.05f;               // metres: bigger, softer shadows and broader highlights
        bool present = true;
    };

    // A Point Light whose light stays within a cone along its entity's forward (+Z), fading from
    // Inner Angle to Spot Angle (full cone angles, degrees, as Unity's).
    struct SpotLight
    {
        bool enabled = true;
        donut::math::float3 colour = { 1.f, 0.92f, 0.8f };
        float temperature = 6500.f;  // Kelvin: TemperatureColour's (render/ColourTemperature.h); 6500 white
        float intensity = 10.f;
        float radius = 0.05f;
        float spotAngle = 45.f;
        float innerAngle = 30.f;
        bool present = true;
    };

    // The sky (lights and sky K2, docs/plans/lights-and-sky.md): a procedural atmosphere lit by the
    // sun (the scene's Directional Light), lighting everything and seen where nothing else is. A
    // setting like the fog: the renderer takes the first one that is on (and drawn). Relative units
    // (decision 0005): the sky's brightness follows the sun's Intensity; Intensity here scales it.
    struct Sky
    {
        bool enabled = true;
        Guid shader;                        // a Sky shader (lights and sky K3); null: Sky Atmosphere
        Json::Value settings;               // its settings by property name (decision 0006); missing: the shader's defaults
        float intensity = 1.f;              // times the physical sky's brightness for this sun
        // (Haze and Ground Colour moved to the Sky Atmosphere shader's material: 2026-10-15,
        // so everything on the component applies whatever the sky's shader.)
        bool sunThroughAir = true;          // the Directional Light dims and reddens low in the sky, as the sky does
        bool present = true;                // false: an instance removed its prefab's
    };

    // The clouds (lights and sky K4a; 2026-10-21: a component of their own, below the Sky on
    // the Settings prefab): a layer at Altitude, shaped by its Clouds shader (decision 0006: it holds
    // the shader's settings, as the Sky does), lit by the sun and the sky, its shadows on the ground.
    // The renderer takes the first that is on (and drawn).
    struct Clouds
    {
        bool enabled = true;
        Guid shader;                        // a Clouds shader; null: Clouds Simple
        Json::Value settings;               // its settings by property name (decision 0006); missing: the shader's defaults
        float altitude = 2000.f;            // metres above y = 0
        float thickness = 2500.f;           // metres: a volumetric shader's slab above Altitude (decision 0016)
        float shadows = 0.f;                // 0 to 1: how much of the sun their shadows take (0 by default: 2026-11-10)
        bool present = true;                // false: an instance removed its prefab's
    };

    // Post effects (2026-10-15; spec 01, "Post effects are components too"): settings like the
    // fog, as HDRP's Volume overrides, each its own component; the renderer takes the first of each
    // that is on (and drawn). None: exposure 0, AgX, no bloom (render/ScenePost.h).

    // A full-screen effect of the project's own (post shaders, 2026-11-16; "a component that
    // might be added to the Settings prefab... with a dropdown to select a shader, as well as
    // shader-defined selectable parameters that appear in the inspector, similar to how we currently
    // do water/clouds"): a shader with `model Post`, run on every pixel of the finished picture after
    // the effects below and before the game's UI. The engine ships none (docs/shaders.md has samples).
    // A step after every surface's own shader (surface effects, 2026-11-26; weather without
    // copies of the library's shaders, and without a shader of the project's to compile): a shader
    // with `model SurfaceEffect`, run on what each surface's own shader worked out, on everything but
    // water, glass and materials that ignore it. The renderer takes the first that is on. The
    // library's is Weather (rain and snow); a project can write its own.
    struct SurfaceEffect
    {
        bool enabled = true;
        Guid shader;                        // a SurfaceEffect shader; null: the library's Weather
        Json::Value settings;               // its settings by property name (decision 0006)
        bool present = true;
    };

    struct PostShader
    {
        bool enabled = true;
        Guid shader;                        // a Post shader of the project's; null: none (the picture as it is)
        Json::Value settings;               // its settings by property name (decision 0006)
        bool present = true;
    };

    // GPU work of the project's own (decision 0024; 2026-12-21: "Go ahead with compute shaders"):
    // a shader with `model Compute`, its kernels run every frame before anything is drawn, on textures
    // and buffers the engine keeps for this component. Every one that is on runs, in the scene's order.
    struct ComputePass
    {
        bool enabled = true;
        // Where in the frame it runs (decision 0024): before anything is drawn (what it makes, every
        // shader reads), before the post effects (the denoised light: it can change it), or after them
        // (the finished picture, before the Post shader and the UI).
        enum class When { BeforeRendering, BeforePost, AfterPost };
        When when = When::BeforeRendering;
        Guid shader;                        // a Compute shader of the project's; null: none (nothing runs)
        Json::Value settings;               // its settings by property name (decision 0006)
        bool present = true;
    };

    // How bright the image is made (decision 0005: fixed, 0 by default; automatic exposure later).
    struct Exposure
    {
        bool enabled = true;
        // Fixed: `exposure` as set. Automatic (2026-10-27; 2026-10-14: an option, never forced):
        // measured each frame, `exposure` added to what's measured (shaders/post/AutoExposure.h).
        enum class Mode { Fixed, Automatic };
        Mode mode = Mode::Fixed;
        float exposure = 0.f;               // stops (EV): +1 twice as bright, -1 half
        float minimum = -6.f;               // Automatic's limits, in stops
        float maximum = 6.f;
        float adaptToLight = 3.f;           // how fast it darkens for a brighter scene
        float adaptToDark = 1.f;            // how fast it brightens for a darker one
        bool present = true;                // false: an instance removed its prefab's
    };

    // How the scene's light is turned into what a screen shows (shaders/post/ToneCurves.h).
    struct ToneMapping
    {
        bool enabled = true;
        enum class Mode { AgX, Neutral, ACES, None, Reinhard };
        Mode mode = Mode::AgX;
        bool present = true;
    };

    // Bright light glowing into its surroundings, as a camera lens does (physically based, as
    // HDRP's: every pixel a little, no threshold by default).
    struct Bloom
    {
        bool enabled = true;
        float intensity = 0.1f;             // (2026-10-15; 0.2 before) how much of the image is the glow (0: none)
        float scatter = 0.7f;               // how far it spreads: low tight, high wide
        donut::math::float3 tint = { 1.f, 1.f, 1.f };   // linear
        float threshold = 0.f;              // only light brighter than this glows (0: all, the physical way)
        std::string dirt;                   // a texture's GUID ("": none): smudges on the lens the glow lights up
        float dirtIntensity = 0.f;
        // Halation (2026-10-27, the film look): a tight reddish glow around the brightest edges, as film
        // gives when light bounces off its back and exposes its red layer again. 0: none.
        float halation = 0.f;
        donut::math::float3 halationColour = { 1.f, 0.25f, 0.08f };   // linear
        bool present = true;
    };

    // Colour grading (2026-10-27; spec 03 "Post effects to come"; shaders/post/Grading.h): each a
    // component in the Settings prefab, as Bloom; all baked into one small table, so using more of
    // them costs nothing more per pixel. Their defaults change nothing.
    struct WhiteBalance
    {
        bool enabled = true;
        float temperature = 0.f;            // -100 (cooler, bluer) to 100 (warmer, yellower)
        float tint = 0.f;                   // -100 (greener) to 100 (more magenta)
        bool present = true;
    };

    struct ColourAdjustments
    {
        bool enabled = true;
        float contrast = 0.f;               // -100 to 100
        donut::math::float3 colourFilter = { 1.f, 1.f, 1.f };   // linear: multiplies the light
        float hueShift = 0.f;               // degrees, -180 to 180
        float saturation = 0.f;             // -100 (grey) to 100
        bool present = true;
    };

    struct ChannelMixer
    {
        bool enabled = true;
        donut::math::float3 red = { 1.f, 0.f, 0.f };     // how much of red, green and blue makes the red
        donut::math::float3 green = { 0.f, 1.f, 0.f };
        donut::math::float3 blue = { 0.f, 0.f, 1.f };
        bool present = true;
    };

    struct LiftGammaGain
    {
        bool enabled = true;
        donut::math::float3 lift = { 1.f, 1.f, 1.f };    // a colour's tint (white: none), and how much brighter
        float liftOffset = 0.f;
        donut::math::float3 gamma = { 1.f, 1.f, 1.f };
        float gammaOffset = 0.f;
        donut::math::float3 gain = { 1.f, 1.f, 1.f };
        float gainOffset = 0.f;
        bool present = true;
    };

    struct ShadowsMidtonesHighlights
    {
        bool enabled = true;
        donut::math::float3 shadows = { 1.f, 1.f, 1.f };   // each a tint (white: none) and a brightening in stops
        float shadowsOffset = 0.f;
        donut::math::float3 midtones = { 1.f, 1.f, 1.f };
        float midtonesOffset = 0.f;
        donut::math::float3 highlights = { 1.f, 1.f, 1.f };
        float highlightsOffset = 0.f;
        bool present = true;
    };

    struct SplitToning
    {
        bool enabled = true;
        donut::math::float3 shadows = { 0.2140f, 0.2140f, 0.2140f };      // linear; grey (0.5 on screen): none
        donut::math::float3 highlights = { 0.2140f, 0.2140f, 0.2140f };
        float balance = 0.f;                // -100 to 100: where the shadows' colour gives way to the highlights'
        bool present = true;
    };

    // A colour table made in another program (a .cube file: an image editor's or a colourist's grade).
    struct ColourLookup
    {
        bool enabled = true;
        std::string lookup;                 // the .cube asset's GUID ("": none)
        float contribution = 1.f;           // 0 to 1
        // What the table takes: the finished picture's colours, or the light in film log (Cineon: a
        // print film emulation, which then stands in for the tone curve).
        enum class Input { Screen, FilmLog };
        Input input = Input::Screen;
        bool present = true;
    };

    // Lens effects (2026-10-27): each a few instructions in the post pass's last step (shaders/post/Lens.h).
    struct Vignette
    {
        bool enabled = true;
        float intensity = 0.3f;
        float smoothness = 0.2f;
        donut::math::float3 colour = { 0.f, 0.f, 0.f };
        bool present = true;
    };

    struct ChromaticAberration
    {
        bool enabled = true;
        float intensity = 0.2f;             // 0 to 1
        bool present = true;
    };

    struct FilmGrain
    {
        bool enabled = true;
        float intensity = 0.2f;             // 0 to 1
        float size = 1.5f;                  // pixels
        float response = 0.8f;             // 0: as much grain in the brights as the darks; 1: none in white
        bool present = true;
    };

    // Depth of field (2026-10-27; shaders/post/DepthOfField.h): what's nearer or further than the
    // focus distance blurred, as a real lens would (focal length, f-number), on the finished image.
    struct DepthOfField
    {
        bool enabled = true;
        enum class Focus { Manual, Centre };
        Focus focus = Focus::Manual;
        float focusDistance = 5.f;          // metres (Manual)
        float focusSpeed = 4.f;             // Centre: how quickly the focus follows
        float aperture = 1.8f;              // f-number: lower blurs more
        float focalLength = 50.f;           // millimetres: longer blurs more
        float maxBlur = 1.5f;               // the largest blur, in percent of the screen's height
        enum class Quality { Low, Medium, High };
        Quality quality = Quality::Medium;
        bool present = true;
    };

    // The picture's shape (2026-10-27, the film look; "get some lawrence of arabia action
    // going"): wider than the screen leaves black bars above and below, narrower bars at the sides. A
    // game renders only the picture (fewer pixels: a little faster); the editor's Scene view shows the
    // bars over its full picture, so the framing is the same.
    struct AspectRatio
    {
        bool enabled = true;
        enum class Shape { Wide70mm, Scope, Flat, Hd, Academy, Custom };   // 2.20, 2.39, 1.85, 16:9, 4:3
        Shape shape = Shape::Wide70mm;
        float custom = 2.2f;                // width / height (Custom)
        bool present = true;
    };

    // Heat haze (2026-10-27, the film look): the air shimmering over hot ground, more with distance.
    struct HeatHaze
    {
        bool enabled = true;
        float intensity = 0.3f;             // 0 to 1
        float startDistance = 20.f;         // metres: none nearer
        float fullDistance = 400.f;         // metres: at its strongest from here on
        float size = 1.f;                   // the ripples' size (1: about a hundredth of the screen)
        float speed = 1.f;                  // how fast they move (rising air)
        bool present = true;
    };

    // The sun's lens flare (2026-11-17; "lets ... try sun only"): ghosts drawn as the shape of a
    // lens's iris along the line from the sun through the screen's middle, a glow and a starburst round
    // the sun, faded as things cover it (render/SunFlare.h, shaders/post/Post.hlsl).
    struct LensFlare
    {
        bool enabled = true;
        float intensity = 0.1f;             // 0 to 2 (defaults: 2026-11-18)
        int ghosts = 6;                     // 0 to 8
        float ghostSize = 1.f;              // times their own sizes
        int blades = 9;                     // the iris's: 0 round, 3 to 9 a polygon with that many sides
        float coating = 0.6f;               // 0 to 1: how coloured the ghosts are (lens coatings: green, purple, amber)
        float colourFringe = 0.5f;          // 0 to 1: each ghost's red and blue edges apart
        float glow = 0.3f;                  // the haze round the sun
        float starburst = 0.5f;             // rays from the sun, from the iris's blades
        donut::math::float3 tint = { 1.f, 1.f, 1.f };
        bool present = true;
    };

    struct LensDistortion
    {
        bool enabled = true;
        float intensity = 0.25f;            // -1 (pincushion) to 1 (barrel)
        float scale = 1.f;                  // zoom, to hide the edges barrel distortion pulls in
        bool present = true;
    };

    // The scene's wind (Deform D1, docs/plans/deform.md; 2026-10-16: global values every
    // shader's Lean and Deform reads, as other engines' global shader parameters). It moves nothing
    // itself. Like Unity's Wind Zone in Directional mode.
    struct Wind
    {
        bool enabled = true;
        float direction = 45.f;     // degrees around the up axis, the way it blows (0: towards +Z, 90: towards +X)
        float strength = 3.f;       // its steady part (a gentle breeze 2 to 4; a strong wind 10)
        float gustStrength = 3.f;   // how much stronger the gusts make it
        float gustSize = 12.f;      // metres: how big a gust is (the patches seen travelling across grass)
        float gustSpeed = 6.f;      // metres a second: how fast gusts travel along the wind
        float turbulence = 0.3f;    // 0 to 1: quick small changes of strength and direction
        // Metres from the camera things lean in the wind to (shaders' Lean; 0: everywhere). Past it
        // they stand as placed, faded over its last fifth: a far clump's sway is under a pixel, and
        // leaning every instance cost 0.21 ms in the author's grass-and-trees scene (2026-11-19).
        float swayDistance = 60.f;
        bool present = true;
    };

    // A body of water (water plan W3, docs/plans/water.md; 2026-10-16: "put down a water
    // prefab similar to unity's water component"). The engine makes its tiles itself, never saved:
    // a Plane covers Width by Length metres (times the entity's X and Z scale) around the entity,
    // turned with it; an Ocean reaches the horizon around the camera, level at the entity's height.
    // The look is its Shader's, with the settings it holds (decision 0006), as the Sky's is.
    struct Water
    {
        enum class Mode { Plane, Ocean };
        bool enabled = true;
        Mode mode = Mode::Plane;
        Guid shader;                // the Water shader, or a copy of it; null: Water
        Json::Value settings;       // its settings by property name (decision 0006); missing: the shader's defaults
        float width = 20.f;         // Plane: metres along the entity's X (times its scale)
        float length = 20.f;        // Plane: metres along its Z
        // Bounces light takes on paths starting from what's seen through the water (the seabed): 0 the
        // global Bounces (Edit > Graphics Settings), 1 to 4 fewer (never more than the global). Water R7.
        uint32_t underwaterBounces = 0;
        bool present = true;
    };

    // Particles (docs/plans/particles.md, P1): sparks, flames, embers given off by the object,
    // simulated on the GPU (render/ParticlePass). The component says how many there are and how they
    // move; its Shader (a `model Particles` shader: Particles Sharp) how each one looks, with the
    // settings it holds (decision 0006), as the Water's does. They leave from round the object's
    // position along its up axis (+Y), and once given off they move in the world (the object moving
    // doesn't carry them). Beyond Max Distance from the camera an emitter is neither simulated nor
    // drawn; it fades out over the last fifth of it.
    struct ParticleEmitter
    {
        bool enabled = true;
        Guid shader;                // a Particles shader; null: Particles Sharp
        Json::Value settings;       // its settings by property name (decision 0006); missing: the shader's defaults
        float rate = 40.f;          // particles a second
        // Bursts (P5): this many at once when the emitter starts, and again every `burstEvery` seconds
        // (0: only when it starts). 0: none (Rate alone).
        uint32_t burst = 0;
        float burstEvery = 0.f;
        // Off: no burst of its own when it starts (Burst then a game code burst's size and room,
        // `Burst()`; 2026-11-02).
        bool burstAtStart = true;
        float lifetime = 1.f;       // seconds each lives
        float lifetimeVariety = 0.3f;   // 0 to 1: how much lifetimes differ (up to this share shorter)
        float radius = 0.1f;        // metres: they start anywhere within this of the object (0: at its centre)
        float speed = 1.f;          // metres a second at the start, along the object's up axis
        float speedVariety = 0.3f;  // 0 to 1: how much starting speeds differ
        float spread = 20.f;        // degrees: the cone they leave in round the up axis (180: every way)
        float gravity = 0.f;        // 1: they fall as a stone does; negative: they rise (hot air)
        float drag = 0.f;           // how quickly they slow down: the share of their speed lost a second, roughly
        float wind = 0.f;           // how quickly the scene's Wind carries them along (1: its speed within about a second)
        float turbulence = 0.f;     // metres a second squared of wandering
        // How much the living particles move with the emitter as it moves (2026-11-17; a torch carried
        // at a run left a trail of flames): 0 they stay where they were born (sparks, smoke); 1 they keep their
        // place beside it (a torch's flame); between, they lag a little (a flame bent back by the run).
        float moveWithEmitter = 0.f;
        float maxDistance = 100.f;  // metres from the camera
        // Glowing particles lighting the scene (P2b): none; one light at the middle of them, as bright
        // as all of them (steady for the denoiser); or one per particle (up to `maxLights`, the rest's
        // light shared among them). Lights are small spheres in the light list, as Point Lights are.
        enum class Lights { None, One, Each };
        Lights lights = Lights::None;
        float lightStrength = 1.f;  // times the light their glow gives (1: as bright as they look)
        uint32_t maxLights = 32;    // Each: the most lights it adds
        // A `solid` shader's particles (P4: Particles Solid): each a copy of this prefab's first mesh,
        // with its materials, in the scene for real. Null: none given off.
        Guid prefab;
        bool present = true;        // false: an instance removed its prefab's
        // Game code's, while playing (P5; ray::ParticleEmitter), not saved: false, it gives off no more
        // (Stop: the living ones live on); a burst asked for this frame (its count; below 0 its Burst),
        // given off at the next simulation and then cleared.
        bool emitting = true;
        int32_t pendingBurst = 0;
    };

    // The engine's own terrain (terrain T1, docs/plans/terrain.md, decision 0007): a heightmap in
    // tiles, from the entity's position along +X and +Z (its rotation and scale are ignored, as
    // Unity's), with its ground from Layers through a Terrain shader. Plain data as the file holds
    // it; ProjectContent and TerrainContent make the tiles.
    // Physics (docs/plans/physics.md, PH1; decision 0013). The shape an object collides with: alone,
    // fixed in place (a wall, the ground); with a Rigidbody, it moves. Used while playing only.
    // A decal (docs/plans/decals.md, D1; decision 0019): a box, centred on the object and turned and
    // scaled with it, that projects its material along the object's +Z onto the surfaces inside it.
    // What a save keeps of an object beyond its components' RAY_SAVED fields (saving, 2026-11-22): its place,
    // and whether a scene left and come back to finds it as it was left. Plain data; GameRuntime reads it.
    struct Saved
    {
        bool position = true;             // where it stands, its turn and size (the player, a pushed crate)
        bool rememberWhenLeft = true;     // off: back as the scene has it on every visit (respawning enemies)
        bool present = true;
    };

    // Marks an object that is there to show its material (2026-11-22: the import preview's spheres, "a
    // component called Material Preview"; a material library scene). No fields: the object's own Materials
    // hold the material; selected, the Inspector shows that material itself, to change. Nothing else.
    struct MaterialPreview
    {
        bool present = true;
    };

    // Plain data; ProjectContent gathers a scene's decals for the renderer (scene/DecalGrid).
    // How much of a decal's Opacity is left as it fades away (decals D5: one a game placed, in the
    // last seconds of its life): beside the Decal, the engine's own, not shown or saved.
    struct DecalFade
    {
        float share = 1.f;
    };

    // A box of mist, smoke or glow (decision 0025, step 2): a cube of a metre round the object, moved, turned and scaled with it, filled
    // by a Volume shader and lit, shadowed and drawn as smoke is (render/SceneVolumes.h).
    struct Volume
    {
        bool enabled = true;
        Guid shader;                                     // a Volume shader; null: an even box
        Json::Value settings;                            // its settings by property name, as a material's
        donut::math::float3 color = { 0.8f, 0.8f, 0.8f };  // linear: the share of light it scatters
        float density = 0.5f;                            // per metre: 0.5, you see about 2 m into it
        float edgeFade = 0.5f;                           // metres in from each side over which it thins to nothing
        uint32_t detail = 96;                            // cells along its longest side: 48, 96 or 128
        float maxDistance = 100.f;                       // metres from the camera past which it isn't there
        bool lightsScene = true;                         // its glow is lights in real time (its shader sets `emission`)
        bool present = true;                             // false: an instance removed its prefab's
    };

    // A camera's path for filming (docs/plans/video.md): its children with a Camera Key are the places it goes through (scene/CameraPaths).
    // The editor's: nothing in a game reads it.
    struct CameraPath
    {
        uint32_t width = 1920, height = 1080;            // the film's size
        uint32_t frameRate = 30;
        bool movie = true;                               // an MP4; false: numbered pictures
        uint32_t finalSamples = 0;                       // Final quality: the Reference's samples a pixel; 0: as played
        bool easeEnds = true;                            // it starts and stops gently
        bool present = true;
    };
    struct CameraKey
    {
        float seconds = 0.f;                             // when the camera is here
        float fieldOfView = 50.f;                        // vertical, degrees
        bool present = true;
    };

    struct Decal
    {
        Guid material;                              // a material on a Decal shader (none: not drawn)
        donut::math::float3 size = { 1.f, 1.f, 0.5f };   // metres: width (X), height (Y), depth (Z, how far it reaches)
        float opacity = 1.f;                        // 0 to 1, over the material's own
        float angleFade = 75.f;                     // degrees: surfaces turned further than this from facing it take none (90: no fade)
        int priority = 0;                           // where decals overlap, the higher is on top
        bool present = true;
    };

    struct Collider
    {
        // Mesh: `mesh`, or else the object's Static Mesh (PH3), exactly when fixed; Convex: its outer
        // hull always (rocks, barrels: cheaper than exact, no hollows; the Import Assistant's guess
        // for rounded props, 2026-11-19).
        enum class Shape { Box, Sphere, Capsule, Mesh, Convex };
        Shape shape = Shape::Box;
        Guid mesh;                                      // Mesh: a simpler mesh of its own to collide with (PH3b); null: the Static Mesh
        donut::math::float3 size = { 1.f, 1.f, 1.f };     // Box: metres along its own X, Y, Z
        float radius = 0.5f;                            // Sphere, Capsule: metres
        float height = 2.f;                             // Capsule: end to end, metres, along its own Y
        donut::math::float3 offset = { 0.f, 0.f, 0.f };   // from the object's pivot, in its own directions
        bool trigger = false;                           // things pass through it (the code is told, PH4)
        bool present = true;                            // false: an instance removed its prefab's
    };

    // Makes an object with a Collider move under physics (PH1).
    struct Rigidbody
    {
        enum class Motion { Moving, MovedByCode };
        Motion motion = Motion::Moving;   // Moving: gravity, pushes, collisions; Moved By Code: follows its Transform
        float mass = 1.f;                 // kg
        float friction = 0.5f;
        float bounciness = 0.f;           // 0 stops dead, 1 bounces back as high
        float damping = 0.05f;            // how quickly it slows down by itself (air), per second
        bool present = true;
    };

    // A capsule that walks (physics PH5): moved by the project's code (ray::Character::Move), keeping
    // to the ground, up steps and slopes, sliding along walls. Its pivot is at its feet. Not a
    // Rigidbody: physics doesn't throw it about; it pushes Rigidbodies it walks into.
    struct Character
    {
        float height = 1.8f;              // metres, feet to the top of the head
        float radius = 0.3f;              // metres
        float stepHeight = 0.3f;          // the highest step it walks up without jumping, metres
        float maxSlope = 45.f;            // the steepest ground it walks up, degrees
        float pushStrength = 100.f;       // newtons at most it pushes Rigidbodies with
        bool present = true;
    };

    // Navigation N3 (docs/plans/navigation.md): walks its object to a destination game code gives it
    // (ray::NavAgent::SetDestination), along the navigation mesh of its agent type, steering round the
    // other agents. Beside a Character it moves that (Drive Character), else the object itself. Only
    // while playing, and only in a project with navigation on.
    struct NavAgent
    {
        std::string agentType;            // an agent type's name (View > Navigation); "": the project's first
        float speed = 3.5f;               // metres a second at most
        float acceleration = 8.f;         // metres a second, each second
        float stoppingDistance = 0.5f;    // metres from its destination: close enough
        float turnSharpness = 10.f;       // how quickly it turns to face the way it walks (0: it doesn't turn)
        bool avoidOthers = true;          // steers round other agents
        bool driveCharacter = true;       // it moves the object; off: code reads DesiredVelocity and moves it
        bool present = true;
    };

    // Plays an animation clip on the skinned meshes of its object and of everything under it
    // (animation A2, docs/plans/animation.md): each mesh's bones matched to the clip's by name.
    // Mode (A3, 2026-10-28), in the editor and in Play alike: Play Clip plays it (in the editor
    // only with `animateInEditor`, else the rest pose shows), Hold Pose holds it at `moment`, and a
    // skinned mesh whose Static Mesh isn't Animated is bent into that pose once and shared. While
    // playing, game code changes what it plays (ray::Animator: AnimatorPlayback).
    struct Animator
    {
        bool enabled = true;
        std::string clip;                 // the clip's GUID (a mesh file's sidecar lists its clips' GUIDs); "": none
        float speed = 1.f;                // 1: as made; 0.5 half speed; negative plays backwards
        bool loop = true;                 // off: it stops on the last frame
        enum class Mode { PlayClip, HoldPose };
        Mode mode = Mode::PlayClip;
        bool animateInEditor = false;     // Play Clip: it plays while editing too
        float moment = 0.f;               // Hold Pose: seconds into the clip
        // Animation A6c: the clip's own travel (a vault, a roll, a lunge). Off: it plays in place as
        // made. Move the Object: taken out of the pose and moving the object instead (through its
        // Character when it or an object above it has one). Report Only: taken out of the pose, and
        // game code reads it (ray::Animator::RootMotion) and moves the object as it likes.
        enum class RootMotion { Off, MoveObject, ReportOnly };
        RootMotion rootMotion = RootMotion::Off;
        bool present = true;
    };

    // What an Animator plays while playing (animation A3): made from its component when Play starts,
    // then changed by game code (ray::Animator's Play, CrossFade, Blend). The engine's own, never saved.
    // What one part of an Animator plays: its base, or a layer (A6).
    struct AnimatorTrack
    {
        // One clip, or several blended by `value`: each a clip's GUID and its place on the blend's line.
        struct Entry
        {
            std::string clip;
            float at = 0.f;
            float atY = 0.f;              // a 2D blend's second value (A6d)
            friend bool operator==(const Entry&, const Entry&) = default;
        };
        std::vector<Entry> clips;
        float value = 0.f;
        // Animation A6d: a 2D blend (clips placed by two values: walking forward, sideways, back), its
        // second value; and the values eased towards where game code last set them over
        // `valueSeconds` (0: at once; else 95% of the way in that time).
        bool twoD = false;
        float valueY = 0.f;
        float targetValue = 0.f, targetValueY = 0.f;
        float valueSeconds = 0.f;
        float time = 0.f;                 // one clip: seconds into it; a blend: how far through its cycle, 0 to 1
        float speed = 1.f;                // game code's, times the component's Speed
        bool loop = true;
        bool hold = false;                // Hold Pose: the time stays
        float fade = 0.f;                 // seconds the last change fades in over
        uint64_t change = 0;              // counts the changes of what plays (each mesh fades from its pose then)
        // Animation A6b: the events its clip passed in the Animator's last step (ray::Animator::Fired),
        // and the change they were fired for (a new clip fires those at its very start too).
        std::vector<std::string> fired;
        uint64_t firedChange = ~0ull;
        // Animation A6c: the last step, from `stepFrom` to `stepRaw` (its time before wrapping round).
        float stepFrom = 0.f, stepRaw = 0.f;
    };

    // Animation A6 (layers): a track played over the base on some bones (its mask), by its weight:
    // waving or aiming with the upper body while the legs run.
    struct AnimatorLayer : AnimatorTrack
    {
        float weight = 0.f;               // how much it counts now, 0 to 1
        float targetWeight = 1.f;         // where weight is going (SetWeight)
        float weightRate = 0.f;           // per second (0: at once)
        uint32_t maskParts = 0;           // body parts (ray::BodyMask's bits); with maskBone 0: the whole body
        std::string maskBone;             // a bone and everything below it ("": none)
    };
    inline constexpr size_t kAnimatorLayers = 8;   // layers 1 to 8 (0 is the base)

    struct AnimatorPlayback : AnimatorTrack
    {
        std::vector<AnimatorLayer> layers;   // layer 1 first; made when game code first asks for one
        // Animation A6c: how far the clip travelled in the last step, in the world (metres; along the
        // ground) and how far it turned (degrees about up, positive from +Z towards +X).
        donut::math::float3 rootMove = { 0.f, 0.f, 0.f };
        float rootTurn = 0.f;
    };

    // Holds its object on a bone of a character (animation A4, docs/plans/animation.md): the object
    // follows the bone, its own Transform the offset from it (the grip), and anything under it
    // follows too. The skeleton is the skinned mesh on the object it hangs under, else the first
    // below that object.
    struct Socket
    {
        bool enabled = true;
        std::string bone;                 // the bone's name, as the file has it ("mixamorig:RightHand")
        bool present = true;
    };

    // Where a socket's bone is, from the space of the object the socket hangs under (animation A4):
    // its world transform is its Transform, then this, then its parent's. Written by the Animator's
    // sockets pass; the engine's own, never saved.
    struct BoneAttachment
    {
        donut::math::affine3 value = donut::math::affine3::identity();
    };

    // A skinned mesh's pose this frame (animation A2): each of its bones' place in the mesh's
    // space, written by the Animator (scene/Animation) and read by the skinning pass (and, from
    // A4, sockets). The engine's own, never saved. `version` changes whenever the pose does, so a
    // character holding still costs the GPU nothing.
    struct SkinPose
    {
        std::vector<donut::math::affine3> boneToMesh;
        uint64_t version = 0;
    };

    // A face's blend shapes set by hand or by game code (docs/plans/blend-shapes.md): each named shape's
    // weight, on the skinned meshes of this object and of everything under it, added to what the
    // Animator's clip gives it.
    struct BlendShapes
    {
        bool enabled = true;
        std::map<std::string, float> weights;   // by the shape's name, as the mesh's file has it; missing: 0
        bool present = true;
    };

    // A skinned mesh's blend shapes this frame, one weight for each of its mesh's shapes: the clip's and
    // the BlendShapes component's together (scene/Animation), read by the skinning pass. The engine's
    // own, never saved; `version` as SkinPose's.
    struct ShapeWeights
    {
        std::vector<float> weights;
        uint64_t version = 0;
    };

    // What the game looks through while playing (physics PH5): the switched-on one, from this
    // object's position along its +Z (its forward: decision 0017). Without one, play keeps the editor's view.
    struct GameCamera                     // "Camera" in files and the Inspector
    {
        float fieldOfView = 60.f;         // degrees, top to bottom of the view
        bool present = true;
    };

    // A Noise height step's Strength 1, as a share of the terrain's Height (2026-11-03: 0.05
    // made the new 1).
    inline constexpr float kNoiseStrengthUnit = 0.05f;

    struct Terrain
    {
        bool enabled = true;
        float width = 1000.f;           // metres along X
        float length = 1000.f;          // metres along Z
        float height = 600.f;           // metres from the lowest possible point to the highest
        int heightResolution = 1025;    // samples along each side (a power of two plus one); 1025 since 2026-10-18 (513 "a little lofi")
        int splatResolution = 512;      // texels along each side of the layer weights (used from T4)
        int detailResolution = 1024;    // texels along each side of each grass type's density (T7)
        Json::Value heightSteps;        // the height stack, bottom first (ValueComponents: entries with "id", "type", ...)
        Json::Value layers;             // the material layers, in order (entries with "id", "name", textures, numbers)
        float detailDistance = 300.f;   // metres from the camera grass grows to (T7, decision 0009; 300 since 2026-10-18)
        float grassThinFrom = 100.f;    // metres: past it grass thins and widens (T7; 50 until 2026-10-19)
        float grassMaxWiden = 3.f;      // how much wider far clumps get at most (1: no thinning but the edge's)
        Json::Value trees;              // the tree types (T6b, decision 0010): a prefab, a Spacing, rules...
        Json::Value grass;              // the grass types (entries with "id", "name", "prefab", "density", rules...)
        Guid shader;                    // the Terrain shader, or a copy of it; null: Terrain
        Json::Value settings;           // its settings by property name (decision 0006)
        std::string data;               // its data file's name (decision 0007; "": no hand edits yet)
        bool present = true;
    };

    // On a prefab entity (every entity of an expanded prefab: its root, its children, and what
    // nested prefabs bring in): which asset it belongs to, where in it, and the stable IDs of its
    // components (one per component type), which overrides point at. Not inherited by instances.
    struct PrefabInfo
    {
        Guid guid;                                          // the prefab this entity belongs to
        std::string path;                                   // its Assets-relative path ("builtin:Group" for built-ins)
        std::string entityId;                               // this entity's ID in the file it comes from
        std::map<std::string, std::string> componentIds;    // type -> "Type#tag"
        std::vector<std::string> componentOrder;            // their IDs as the Inspector lists them (the file's order)
        Json::Value unknownComponents = Json::Value(Json::objectValue);   // kept, not understood
        std::map<std::string, Json::Value> values;          // value components (Height Fog): type -> fields, defaults filled in

        // Step 7: where this entity sits in the expanded prefab (decision 0003, "an address").
        std::string key;                                    // its entity address ("" = the root)
        std::string boundary;                               // the nested instances its components sit in
        std::string sourcePath;                             // the file its own content comes from
        Guid nestedPrefab;                                  // a nested prefab's root: that prefab (else null)
        // Placement relative to its parent (not the root's: that's each instance's), and active.
        donut::math::float3 position = { 0.f, 0.f, 0.f };
        donut::math::float3 rotationDegrees = { 0.f, 0.f, 0.f };
        donut::math::float3 scale = { 1.f, 1.f, 1.f };
        bool active = true;
        // Which level set each overridden field ("MaterialSlots#88c0/Wood" -> "Wall"); fields not
        // listed come from `sourcePath`. For the Inspector's "set in Wall".
        std::map<std::string, std::string> origins;
        // On the root: its IDs in the files (a variant's root, and its base's), any of which can
        // name the root in a scene line's "added".
        std::vector<std::string> rootAliases;
        // Set on the entities of a copy of the prefab with nested prefabs swapped by an instance
        // (SceneDocument's swap trees): which copy. "" for the prefab itself.
        std::string swapKey;
    };

    // On an entity an instance gets from its prefab (the torch of a placed wall): the placed
    // instance (scene line) it belongs to, and what it hangs under (the line, or another part: the
    // torch's flame hangs under the torch). Its IsA target is the prefab entity it copies.
    // Parts are linked this way, not with flecs's Parent: flecs keeps a record of about 700 bytes for
    // every entity that has children, which made a wall with a torch and a flame cost 2.2 KB
    // (measured, tests/ScaleTests.cpp). Scene-level parenting (Groups) still uses flecs's Parent.
    struct PartOf
    {
        flecs::entity_t owner = 0;
        flecs::entity_t parent = 0;
    };

    // On a placed instance that has parts: all of them, parents before children (the prefab's
    // order). Only instances of prefabs with children carry it.
    struct Parts
    {
        std::vector<flecs::entity_t> list;
    };

    // On a placed instance: what every instance needs besides its transform. Kept small: a scene
    // can hold 100,000 instances (docs/spec/01, "What a hand-placed static mesh costs").
    struct InstanceInfo
    {
        std::string id;                                     // stable within the scene file
        Guid prefab;
        uint32_t order = 0;                                 // position in the file, kept on save
        donut::math::float3 rotationDegrees = { 0.f, 0.f, 0.f };   // as authored (Unity's Euler order)
    };

    // On an instance only when it has any of these, so the rest don't pay for them. The instance's
    // own name, if it has one, is its own Name component.
    struct InstanceDetails
    {
        std::map<std::string, Json::Value> overrides;      // address -> { field : value }
        std::map<std::string, Json::Value> added;          // entity address -> { "Type#tag" : { fields } }
        std::vector<std::string> removed;                   // component addresses (sorted)
        std::string prefabPath;                             // only while the prefab is missing
        Json::Value extra;                                  // fields this engine doesn't know, kept (null: none)

        [[nodiscard]] bool Empty() const
        {
            return overrides.empty() && added.empty() && removed.empty() && prefabPath.empty() && (extra.isNull() || extra.empty());
        }
    };

    // Tag: the instance's prefab isn't in the project (yet). Kept and saved, not drawn.
    struct PrefabMissing {};

    // Tag: something has been hung under this entity with flecs's Parent (scene-level parenting) at
    // some point. Visiting an entity's children asks flecs only for those that have it: asking every
    // moved instance cost a third of updating 100,000 transforms. Never taken off (asking for
    // children that have since left is merely slower).
    struct SceneParent {};

    // Tag: an entity of prefab edit mode's stage (the prefab being edited, the floor and light around
    // it). While prefab mode is open only these are drawn; otherwise they don't exist.
    struct Stage {};
    // Tags an object the engine makes to draw something, not one of the scene's: a Terrain's and an
    // Ocean's tiles, a terrain's grass. A project's code never sees them (its systems' queries leave them
    // out): a system asking only for the Transform visited every grass clump (the author's terrain scene,
    // 27 ms a frame, 2026-11-09).
    struct EngineMade {};
    // Tag: one of a Water's tiles (a Plane's or an Ocean's; with EngineMade). Its GPU instance is
    // marked water (GPU_INSTANCE_WATER), so rays can be traced past it (the reflection layer's mirror
    // rays, which pass the water, 2026-11-10).
    struct WaterTile {};

    // Tag: the instance is switched off (Unity's SetActive(false), Alt+Shift+A in the editor).
    // Kept, saved and listed in the Hierarchy, but not drawn, so rays (and clicks) pass through it.
    struct Inactive {};

    donut::math::affine3 ToAffine(const Transform& transform);

    // Euler angles in degrees, applied in Unity's order (Z, then X, then Y), as a rotation.
    donut::math::quat RotationFromEulerDegrees(const donut::math::float3& degrees);

    // Euler angles in degrees (Unity's order, as RotationFromEulerDegrees) for a pure rotation
    // given in row-vector form, picking among the equivalent answers the one nearest `hint`.
    donut::math::float3 EulerDegreesFromRotation(const donut::math::float3x3& rotation, const donut::math::float3& hint);

    // A transform taken apart into position, rotation (Euler degrees near `hintDegrees`) and scale.
    // Shear (from a non-uniformly scaled parent under a rotated child) can't be expressed and is
    // dropped, as in Unity.
    void DecomposeTransform(const donut::math::affine3& transform, const donut::math::float3& hintDegrees,
        donut::math::float3& position, donut::math::float3& rotationDegrees, donut::math::float3& scale);
}
