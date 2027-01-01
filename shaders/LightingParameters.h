// RayEngine - the direct light pass constants and data shared between C++ and HLSL.
// Copyright (c) 2026 RayEngine contributors.

#ifndef RAY_LIGHTING_PARAMETERS_H
#define RAY_LIGHTING_PARAMETERS_H

#include "FogParameters.h"
#include "SunParameters.h"

#ifdef __cplusplus
#include <donut/core/math/math.h>
namespace ray::shader
{
using namespace donut::math;
#endif

// "No light": in the table from emissive geometries to their first light, and wherever a light's
// number is asked for and there is none.
#define RAY_NO_LIGHT_INDEX 0xFFFFFFFFu

// A triangle-shaped emitter: every emissive triangle in the scene becomes one of these.
// This is the engine's PathLightInfo.
struct TriangleLight
{
    float3 base;        // first vertex, world space
    uint   pad0;
    float3 edge1;       // v1 - v0
    uint   pad1;
    float3 edge2;       // v2 - v0
    uint   pad2;
    float3 radiance;    // emitted radiance (both sides)
    uint   pad3;
};

// One unit of work for the light preparation pass: all triangles of one emissive
// geometry within one mesh instance.
struct PrepareLightsTask
{
    uint instanceIndex;
    uint geometryIndex;      // within the instance's mesh
    uint triangleCount;
    uint lightBufferOffset;  // index of this geometry's first light
};

struct PrepareLightsConstants
{
    uint numTasks;
    uint pad0;
    uint pad1;
    uint pad2;
};

struct CameraConstants
{
    float3 position;
    float  tanHalfFovY;
    float3 right;        // unit vector
    float  aspect;
    float3 up;           // unit vector
    float  pad0;
    float3 forward;      // unit vector
    float  pad1;
};

// What the engine's own light picking and bounce light read (OwnLights.hlsli, BounceLight.hlsli),
// filled by LightingPass.cpp every frame.
struct OwnLightSettings
{
    uint  firstLocalLight;    // the light list's first light (its triangles, Point and Spot lights)
    uint  localLightCount;    // how many
    uint  sunPresent;         // 1: the sun is a light (SUN_LIGHT_INDEX)
    uint  skyPresent;         // 1: the sky lights the scene (ENVIRONMENT_LIGHT_INDEX)
    uint  localCandidates;    // direct light's candidates for each pixel: from the list,
    uint  sunCandidates;      //   points of the sun,
    uint  skyCandidates;      //   points of the sky,
    uint  rayCandidates;      //   rays along the reflection
    float rayMinT;            // where those rays start
    uint  checkChoice;        // 1: a shadow ray checks the light chosen before it is handed on
    uint  pathMaxDepth;       // bounce light: a path's most vertices, counting the primary surface's
    uint  pathCount;          // bounce light: new paths for each pixel
};

struct LightingConstants
{
    OwnLightSettings own;     // (first: 48 bytes, so nothing after it moves out of its 16-byte alignment)
    CameraConstants camera;
    CameraConstants prevCamera;

    float2 viewportSize;
    uint   frameIndex;
    float  exposure;

    uint   enableIndirect;     // 0: direct light only
    uint   enableDenoiser;     // (unused, 0: the composite reads the noisy light; RayDenoiser and DLSS-RR run after it)
    uint   debugView;          // DebugView in src/Options.h; 0 = the final image
    uint   enablePsr;          // primary surface replacement for mirror-like surfaces (GBufferInitial.hlsl)

    // The light list was rebuilt this frame (instances added, removed or switched off): last
    // frame's light numbers are translated through t_LightRemap (src/render/LightRemap.h).
    uint   lightsRemapped;
    uint   previousLightCount;
    uint   fogGrid;            // 1: the froxel fog ran this frame (t_FogIntegrated holds it); 0: the fog only dims
    uint   denoiserRR;         // 1: DLSS Ray Reconstruction denoised this frame (t_DlssOutput holds it)

    // Height fog (FogParameters.h): composited over the image after the denoiser.
    FogConstants fog;

    // The sun (SunParameters.h; lights and sky L1): the direct light pass's infinite light, SUN_LIGHT_INDEX.
    SunConstants sun;

    // DLSS Ray Reconstruction's camera jitter (docs/plans/dlss-rr.md, R3): where in its pixel each
    // primary ray goes this frame, in pixels from the centre (x right, y down).
    float2 pixelJitter;
    // Point and Spot lights (lights and sky L2): how many; they are the light list's last ones (the
    // fog seen in reflections lights its fog with each of them, FogOverPixel.hlsli).
    uint   localLightCount;
    // The most a lamp may show of itself in one frame in glass seen past the first glass or in a mirror (GlassLimits.h), as light
    // before exposure; 0: no limit.
    float  laterGlassLimit;

    // Test switches (--test-no-mirror-paths, Options.h): LIGHTING_TEST_* bits. 0 normally.
    uint   testFlags;
    // the direct light pass's decorrelation (with DLSS-RR; 2026-10-15: a still image swims, from DI's
    // temporal reuse): this share of pixels, at random each frame, is shaded from its fresh
    // candidates instead of the reused reservoir (both count the same light on average), so DLSS-RR
    // sees noise that isn't shared between frames. 0: off. (At 1, the author's choice and the default,
    // LightingPass turns DI's reuse off instead and leaves this 0.) The fresh reservoir is kept, before
    // temporal resampling writes over its buffer, in array diPreservedReservoir (+1: the layer's).
    float  diDecorrelation;
    uint   diPreservedReservoir;
    // Paths the path tracer makes from a surface seen through water (or solid glass) bounce at most this
    // many times (the Water's Underwater Bounces, water R7); 0: as many as everywhere else.
    uint   underwaterBounces;

    // The output size (R4, Edit > Graphics Settings > Resolution): the composite and frosted glass run over it,
    // DLSS-RR having enlarged the image to it from viewportSize (the render size). The same as
    // viewportSize at Native. Texture detail is chosen for it (RayConePixelSpread), as DLSS asks.
    float2 outputSize;
    // Smoke (particles P3): 1, the smoke's volume holds smoke this frame (t_SmokeVolume): the composite
    // marches each pixel's ray through it (FogOverPixel.hlsli), lit from the fog's grid of the light
    // arriving (its copy `smokeLight`, 0 or 1: t_FogArriving0/1).
    uint   smokeOn;
    uint   smokeLight;
    float3 smokeOrigin;     // the volume's corner,
    uint   smokeCells;      // its cells a side (FOG_SMOKE_CELLS),
    float3 smokeCell;       // and its cells' size in metres along x, y and z
    // Sharp particles in mirrors and through glass and water (particles P6): 1, their shapes
    // (t_ParticleShapes: particles/ParticleShapes.hlsli) hold this frame's reflected sharp particles.
    uint   particleShapes;
    // Smoke's shadows on surfaces (particles P3b): 1, the light's rays to a surface (TraceLightTransmittance)
    // are dimmed by the smoke's volume, filled this frame before them.
    uint   smokeShadows;
    // The fog's grid holds the sky's light only as the share of the sky each cell sees (fog/FogSky.hlsli,
    // 2026-11-13): 1, the smoke's light adds the sky's to it (FogOverPixel's SmokeArriving).
    uint   fogSkyShare;
    // More test switches (LIGHTING_TEST2_*): LIGHTING_TEST's 32 are all taken. 0 normally.
    uint   testFlags2;
    // How direct light's candidates are picked
    // (LightTree.h's LIGHT_PICKING_*, lighting/OwnLights.hlsli): from the power table or from the light
    // tree. Bits 8 to 15: how many from the list (0: the default count).
    uint   lightPicking;
    // Volumes (decision 0025, step 2; fog/VolumeBoxes.hlsli): how many the composite looks through, and how many shadow
    // the light's rays to surfaces. 0: none.
    uint   volumeCount;
    uint   volumeShadows;
    uint2  volumePad;
};

// the path tracer's paths through the primary surface's mirror left out (biased: the light on what
// mirrors show past its direct light goes missing), to see whether their noise is what makes the
// denoisers blur smooth paint's reflection (2026-10-15).
#define LIGHTING_TEST_NO_MIRROR_PATHS 1u
// the path tracer's (and the reflection layer's) bounce hits get a plain grey material instead of their
// surface shaders, to measure how much of the bounce light's time is shading and how much tracing
// (docs/plans/performance.md, 2026-10-18). Looks wrong on purpose; the surface shaders' code
// is still compiled in, so what it saves is their work, not their registers.
#define LIGHTING_TEST_PLAIN_BOUNCES 2u
// the path tracer's paths never stopped early (Russian roulette off, PathTracer.hlsli): to compare the
// cost and the noise against stopping them (performance P3).
#define LIGHTING_TEST_NO_PATH_STOPPING 4u
// the path tracer's bounce rays see Cutout surfaces as solid, holes and all (no Opacity asked: leaf cards
// become solid cards). Shadow rays and the camera's stay exact. A measurement only, wrong on
// purpose: how much of the bounce light's time goes on cutout alpha (2026-10-19: trees cost
// the path tracer about 7 ms at spacing 5), to decide on opacity micromaps (performance P4).
#define LIGHTING_TEST_SOLID_CUTOUT_BOUNCES 8u
// the path tracer's bounces ask Cutout materials at their leaves' unsure edges, as before 2026-10-19,
// instead of settling them from the opacity micromaps (TraceBounceRay's `fromMicromaps`): to compare
// the cost and the look (performance P4). Exact, so nothing looks wrong with it on.
#define LIGHTING_TEST_EXACT_CUTOUT_BOUNCES 16u
// the path tracer's reuse passes (over time, from neighbours) check the reused paths' visibility asking
// Cutout materials at their leaves' unsure edges, as before 2026-10-20, instead of settling them from
// the opacity micromaps (PathGetConservativeVisibility's `s_VisibilityFromMicromaps`): to compare the
// cost and the look (performance P4; the author's forest: the reuse passes 7.9 of the path tracer's 10.6 ms).
#define LIGHTING_TEST_EXACT_CUTOUT_REUSE 32u
// The camera's pass (Primary rays, G-buffer) looking at water, in parts (water R7, 2026-10-22:
// "primary rays/gbuffer looking at shallow water. its 6ms"): each switch leaves out or simplifies one
// part, to see which costs (View > Debug > Measurements). Wrong on purpose, each in its own way.
// Water and glass seen into: no reflection ray (what they mirror isn't traced or shaded).
#define LIGHTING_TEST_NO_GLASS_REFLECTION 64u
// Inside water: no light scattered along the ray (WaterLightAlong: its sun ray and the sky's share).
#define LIGHTING_TEST_NO_WATER_LIGHT 128u
// What's seen through water and glass gets a plain grey surface (its shader not run: the seabed).
#define LIGHTING_TEST_PLAIN_UNDER_GLASS 256u
// The camera's hits worked out as light rays' are (SurfaceInput.cameraRay false): water without its
// waves' normal, shore features and foam; other shaders' camera-only detail skipped too.
#define LIGHTING_TEST_CAMERA_AS_LIGHT 512u
// The water's own shading on the camera's hits, a part at a time (surface/Ocean.hlsli's s_OceanSkip):
// no shore features (shore waves, swash, curl), no foam, and the waves' normal flat.
#define LIGHTING_TEST_WATER_NO_SHORE 1024u
#define LIGHTING_TEST_WATER_NO_FOAM 2048u
#define LIGHTING_TEST_WATER_FLAT 4096u
// A view, not a measurement: the water's foam cover shown in green and its whitewater roll in red
// (View > Debug > Show Foam and Whitewater), to see where they are and how thick.
#define LIGHTING_TEST_WATER_SHOW_FOAM 8192u
// The sun's glitter on water without its shadow ray (the sun taken as unblocked): to see whether that
// ray is what tints it (2026-10-28, the laptop's cyan and purple glitter on DirectX 12).
#define LIGHTING_TEST_GLITTER_NO_SHADOW 16384u
// Bounce rays crossing glass or water trace a second ray up to the surface they hit to find what the
// glass in front of it lets through, as before 2026-10-28, instead of keeping the crossings from the
// first (TraceBounceRay, GlassKept): to compare the cost. Exact either way, so nothing looks different.
#define LIGHTING_TEST_GLASS_TRACED_TWICE 32768u
// The ray tracing pipelines' surface rays (bounce light's paths, the camera's pass) regrouped by what
// they hit before their hit shaders run (Shader Execution Reordering: lighting/Reorder.hlsli), 2026-10-30:
// to measure. Exact either way.
#define LIGHTING_TEST_REORDER 65536u
// Bounce light's paths take leaves (Translucent surfaces) as letting no light through: a path meeting
// one bounces off it and can't pass through to the other side (its diffuse transmission 0 at bounce
// hits). The camera's view of them (sunlight glowing through a leaf) is unchanged. A measurement
// (performance, 2026-10-30: about 1.4 ms of bounce light in the author's tree test), to judge by eye.
#define LIGHTING_TEST_LEAVES_STOP_BOUNCES 131072u
// Point and Spot lights' spheres (and particles' lights, P2b) seen in mirrors and glossy reflections
// (LocalLightsInMirror). Off by default (2026-10-31: "the white radius circle from a point
// light should not show in the mirror": a fire's particle lights showed as a bunch of circles); the
// lights still light what the mirror shows. View > Debug > Lights Seen in Mirrors.
#define LIGHTING_TEST_LIGHTS_IN_MIRRORS 262144u
// Smoke not seen in mirrors, glossy reflections or glass and water (the measurement View > Debug >
// Measurements > Particles Not in Mirrors, with sharp particles' shapes; 2026-11-02).
#define LIGHTING_TEST_NO_SMOKE_IN_MIRRORS 524288u
// The reflection layer's mirror rays meet the water too (TLAS mask 0xFF), as before 2026-11-10. Normally
// they pass through every Water's tiles (RAY_MASK_NOT_WATER), water never reflecting other water: the author,
// 2026-11-10, looking out over the sea, the layer 7.0 to 5.5 ms, "reflections skip water doesn't look
// much diff". A measurement to compare (View > Debug > Measurements > Reflections See the Water).
#define LIGHTING_TEST_REFLECTION_SEES_WATER 2097152u
// The reflection layer's mirror rays not traced: every one taken as reaching the sky (what it then does
// there kept). A measurement, wrong on purpose (2026-11-10: "Layer: mirror rays" 6.1 ms looking
// out over the open sea): with Plain Sky in Reflections, it splits that row into the rays, the sky's
// work and what's left (the shader's size, its writes). View > Debug > Measurements > Reflections Not Traced.
#define LIGHTING_TEST_LAYER_NO_TRACE 4194304u
// The reflection layer's reflections of the sky: the sky's colour alone, without the clouds, the fog's
// light along the mirror, particles, smoke and the lights' spheres. A measurement, wrong on purpose.
// View > Debug > Measurements > Plain Sky in Reflections.
#define LIGHTING_TEST_LAYER_PLAIN_SKY 8388608u
// The reflection layer's first light candidates with their rays, as before 2026-11-10 (the direct light pass's
// BRDF-direction sample and the visibility ray for the candidate kept). Normally neither is traced: for
// each reflection that hits something, two rays fewer, both grazing the same foliage the reflection
// did; its shade pass still checks the light it uses (2026-11-10, shallow water by a wooded
// shore: Layer: mirror rays 7.3 to 4.9 ms, "I cant really see a difference"). A measurement to compare:
// View > Debug > Measurements > Reflected Light With Extra Rays.
#define LIGHTING_TEST_LAYER_CANDIDATE_RAYS 16777216u
// The water's reflection in the reflection layer taken from its shading normal alone, as before
// 2026-11-11: where the fine waves tip it under the mesh's surface (the backs of waves) it goes into
// the water or is dropped, a black dash, a different set each frame (2026-11-11: noise on the
// water when walking, "it has the look of aliasing"). Normally it's lifted above the surface, as the
// G-buffer's own reflection of the sky is (KeptAboveSurface). A measurement to compare: View > Debug >
// Measurements > Water's Reflection Unlifted.
#define LIGHTING_TEST_WATER_RAW_MIRROR 33554432u
// DLSS-RR told, for glass or water seen first over a floor, the floor's motion, depth, normal,
// roughness and reflectance throughout, as before 2026-11-11 (DlssInputs.hlsl). Normally the water's,
// by its share of the light: its reflection, mirror-sharp on its surface, was smoothed and moved as
// a rough floor's light, broken up in motion (2026-11-11). View > Debug > Measurements >
// DLSS Sees the Floor Under Water.
#define LIGHTING_TEST_WATER_DLSS_AS_FLOOR 67108864u
// Water (or glass) seen through a window never takes the reflection layer over from the window, as
// before 2026-11-11: its reflection picked at random, speckled (GBufferCommon's takeOver). View >
// Debug > Measurements > Window Keeps Its Reflection.
#define LIGHTING_TEST_WINDOW_KEEPS_MIRROR 134217728u
// Sky seen through any glass told to DLSS-RR as on the glass (its depth and motion), as before
// 2026-11-11 (DlssInputs.hlsl). Normally only where the surface reflects half the pixel or more, or is
// the simulated sea: through a window the sky stuck to the pane broke up the edges of what was seen
// through it as the camera moved (2026-11-11). View > Debug > Measurements > Sky Through Glass
// Moves With It.
#define LIGHTING_TEST_GLASS_SKY_ON_GLASS 268435456u
// The fog in front of a surface seen through glass or in a mirror worked out as before 2026-11-11,
// along the way out of the first glass and lit by the sun alone: the trees through a window clear
// beside the hazy ones seen directly (2026-11-11). Now through a flat pane the camera's grid,
// as beside it, and in a mirror the sky's light too (FogOverPixel). View > Debug > Measurements > Fog Behind Glass Without the Sky.
#define LIGHTING_TEST_FOG_BEHIND_GLASS_SUN_ONLY 536870912u
// Water or glass seen in a mirror never given the reflection layer, its reflection picked at random
// each frame (speckled), as before 2026-11-11 (GBufferCommon's firstMirror, u_MirrorWater). View >
// Debug > Measurements > Water in Mirrors Picked at Random.
#define LIGHTING_TEST_MIRROR_WATER_AT_RANDOM 1073741824u
// The sky seen through frosted glass blurred as wide as the blur goes, as before 2026-11-12, not as
// far scenery is (GBufferCommon's u_Frost): through slightly rough glass, vertical streaks where it
// met the far trees (2026-11-11). View > Debug > Measurements > Frosted Sky Blurred Widest.
#define LIGHTING_TEST_FROSTED_SKY_WIDEST 2147483648u
// The camera's view of the sea's waves read evenly, smoothed by one width either way, as before
// 2026-11-13 (OCEAN_SKIP_ANISO). Normally smoothed along the view by the rendered pixel's whole length
// and across it by its width (surface/Ocean.hlsli's OceanFootprintAxes).
// View > Debug > Measurements > Water Waves Read Evenly.
#define LIGHTING_TEST2_WATER_EVEN 1u
// Diagnostics (2026-11-13, the sea's aliasing band while rising or falling): the camera's view reads
// the sea's ripples smoothed over 2 or 4 times the footprint (both: 8), either way of reading them
// (OCEAN_SMOOTH_2, OCEAN_SMOOTH_4). the author, with the even read: the band gone only at 8.
#define LIGHTING_TEST2_WATER_SMOOTH_2 2u
#define LIGHTING_TEST2_WATER_SMOOTH_4 4u
// The fog seen in a mirror (FogOverPixel.hlsli's FogAlongRay) lit at the same six points along the
// reflection every frame, as before 2026-11-13, with DLSS-RR too: light shafts in the mirror blotchy.
// Normally, with DLSS-RR, the points shift a little each frame and its smoothing over frames makes
// shafts of them. View > Debug > Measurements > Mirror Fog at Fixed Points.
#define LIGHTING_TEST2_MIRROR_FOG_FIXED 8u
// Measurement only (2026-11-13, the performance pass): the fog past its Max Distance (the sky, far
// water and hills) and its Sun Glow give no light where they're worked out per pixel (FogDistantLight,
// FogSunGlow: 24 steps of the fog's sums each, FogDistantSunWeight): the far haze dark, wrong on
// purpose. What the rows lose with it is what those steps cost ("DLSS: its images (ours)", the
// reflection layer, Fog in reflections). View > Debug > Measurements > Far Fog Without Its Light.
#define LIGHTING_TEST2_NO_FAR_FOG 16u
// Measurement (2026-11-13): the camera's own rays settle leaf edges from the opacity micromaps, as
// bounce light's do (RAY_FLAG_FORCE_OMM_2_STATE: a micro-triangle on a leaf's edge counts as solid or
// empty by its middle, no material asked). Normally exact (the material's Opacity at every unsure
// one). What Primary rays loses with it is what the leaves' exact edges cost the camera.
// View > Debug > Measurements > Camera Rays Settle Leaf Edges from Micromaps.
#define LIGHTING_TEST2_CAMERA_OMM_2_STATE 32u
// The far fog's sun light and Sun Glow over the plain sky summed for every pixel, as before
// 2026-11-13. Normally the sums are worked out at every FOG_FAR_WEIGHT_STEPth pixel each way
// (lighting/FogFarWeights.hlsl) and read between. View > Debug > Measurements > Far Fog Summed for
// Every Pixel: the same picture expected; the "DLSS: its images (ours)" row with it on and off.
#define LIGHTING_TEST2_FAR_FOG_EVERY_PIXEL 64u
// The camera's pass picks each pixel's direct light too, and traced two rays for it from every pixel
// that sees a surface, beside the camera's own: a BRDF ray (the one that finds the sky or a glowing
// surface in a sharp reflection) and the shadow ray of the light picked. Measured 2026-11-13 on the
// RTX 5050 at 768 x 399 : Primary rays 0.32 ms over a screen of sky, 1.75 of bare rock, 3.06 of
// cut-out leaves; 3.00 in his test frame.
//
// Since then the BRDF ray is traced only from surfaces smooth enough to need it (roughness under
// DI_BRDF_RAY_MAX_ROUGHNESS, or with a clear coat); rougher ones pick among the lights alone, which
// finds them all (the count goes into the samples' weights: the light stays right on average).
// 3.00 to 2.09 ms, "no visible change of rock in the dark with an emissive cube near it".
// LIGHTING_TEST2_DI_BRDF_EVERYWHERE: from every surface, as before. View > Debug > Measurements >
// Direct Light's BRDF Ray from Every Surface.
#define LIGHTING_TEST2_DI_BRDF_EVERYWHERE 128u
#define DI_BRDF_RAY_MAX_ROUGHNESS 0.3
// And both rays settle leaf edges from the opacity micromaps, as bounce light's rays and its reuse's
// shadow rays do, instead of asking the material at every unsure point of every leaf they pass
// (3.00 to 2.85 ms, "no visible change of leaf edges or shadows cast by leaf alpha cards": the
// light is checked again, exactly, when the pixel is lit). LIGHTING_TEST2_DI_FIRST_RAYS_EXACT: the
// material asked, as before. View > Debug > Measurements > Direct Light's First Rays Ask the Leaves.
#define LIGHTING_TEST2_DI_FIRST_RAYS_EXACT 256u
// Two measurements, wrong on purpose (2026-11-13: after the BRDF ray's change a screen of bare rock
// costs the camera's pass 0.70 ms on the RTX 5050, of open water 1.95, of thin glass 2.35, and none
// of the water's own switches moves it: so what a pixel behind water or glass costs is in the path
// every such pixel takes).
// CAMERA_ALL_SOLID: the camera's rays take every triangle as solid without asking (no any-hit
// shader runs for them: RAY_FLAG_FORCE_OPAQUE). Cut-out leaves show as whole cards. What the row
// loses on a screen of water or glass is what asking "is this solid?" of water and glass costs
// (their geometry is marked as needing the question, for shadow rays' sake; a camera ray's answer
// there is always yes). View > Debug > Measurements > Camera Rays Take Everything as Solid.
#define LIGHTING_TEST2_CAMERA_ALL_SOLID 512u
// NOTHING_PAST_GLASS: past water or glass the camera's ray isn't followed (no ray on through it, no
// look for ground touching it): nothing shows under the water or behind the glass but the sky.
// What the row loses is what following the view through costs. View > Debug > Measurements >
// Nothing Seen Past Water and Glass.
#define LIGHTING_TEST2_NOTHING_PAST_GLASS 1024u
// Two more measurements, wrong on purpose (2026-11-14: a screen of open sea with nothing under it
// costs the camera's pass 1.96 ms, 1.53 with nothing followed past it, where a sheet of glass with
// nothing followed is 0.55 and the sky 0.30; the sea's shader isn't it, Camera Sees Surfaces as
// Light Rays Do skips its waves and changes nothing).
// FIRST_GLASS_ENDS: the first water or glass the camera's ray meets ends the pixel there, as sky,
// with none of the work that follows a hit on water (its glitter, its unseen waves, the way on
// through, the light inside). What's left over a screen of sky is the camera's ray finding the
// water and its hit alone. View > Debug > Measurements > First Water or Glass Ends the Pixel.
#define LIGHTING_TEST2_FIRST_GLASS_ENDS 2048u
// NO_CONTACT_LOOK: going into water or solid glass, no look for ground touching the surface there
// (OpaqueInContact: a short ray of its own); the dark line along a shore it was added for comes
// back. View > Debug > Measurements > Water Without Its Look for Ground in Contact.
#define LIGHTING_TEST2_NO_CONTACT_LOOK 4096u
// WATER_HARD_EDGE: the thin water on a beach keeps water's look right to its edge (no OceanThinEdge),
// as before 2026-11-24. View > Debug > Measurements > Water's Edge As Before.
#define LIGHTING_TEST2_WATER_HARD_EDGE 8192u
// FROST_EACH_FRAME: frosted glass's blur width and whether a pixel is frosted taken from each frame alone, as before
// 2026-12-13, not steadied over the frames a still camera holds (GBufferCommon's FrostSteadied): the panes' edges
// shimmered. View > Debug > Measurements > Frosted Glass's Width Each Frame.
#define LIGHTING_TEST2_FROST_EACH_FRAME 1048576u
// FROST_READS_EDGES: frosted glass's blur reads every frosted pixel, as before 2026-12-20, those at the glass's edge
// too (FrostBlur.hlsl, BlurMask): something bright in front of the glass, its light in its silhouette's pixels, spread
// into the glass as a shimmering halo. View > Debug > Measurements > Frosted Glass Blurs Its Edges In.
#define LIGHTING_TEST2_FROST_READS_EDGES 16384u
// FROST_REFLECTION_WITH_GLASS: what frosted glass seen first reflects is added to the picture before the blur and
// blurred with what's seen through the glass, as before 2026-12-20 (as wide as that is far behind the glass: a lamp's
// reflection cut out where something stood just behind the pane), not blurred on its own (ReflectionLayer.hlsl's
// Combine, FrostBlur.hlsl's ReflectAcross). View > Debug > Measurements > Frosted Glass's Reflection Blurred With the
// Glass. Set with Frosted Glass Not Blurred too, the blur not there to add it.
#define LIGHTING_TEST2_FROST_REFLECTION_WITH_GLASS 32768u
// SKY_STILL: the motion vectors of pixels with no surface (the sky, and water or glass over nothing) zero, as before
// 2026-12-13: RayDenoiser and FSR held the deep sea's waves and glint still on screen while the camera moved, a smear
// (GBufferCommon, NoSurfaceMotion). DLSS-RR's guide isn't changed by it. View > Debug > Measurements > Sky and Deep
// Water Held Still.
#define LIGHTING_TEST2_SKY_STILL 2097152u
// The camera's rays not reordered while bounce light's are: the default (2026-12-16, the author, RTX 4070 Super at Native:
// the camera's pass 2.40 to 2.08 ms on the terrain benchmark, 1.42 to 1.03 on Zero-Day; Don't Reorder Rays took
// bounce light 3.27 to 11.00: its scattered rays need the regrouping, the camera's are coherent already).
#define LIGHTING_TEST2_CAMERA_NO_REORDER 4194304u
// Hair (decision 0029): its light stops after 4 strands instead of 20 (HairLight.hlsl). Dark hair looks the same; fair hair
// loses light. What the later strands cost.
#define LIGHTING_TEST2_HAIR_FEW 65536u
// Where the bright specks in curved glass come from (2026-12-31): a lamp smaller than a pixel in a reflection, hit by the frame's one
// ray or missed. Each leaves lamps (surfaces that glow, Point and Spot lights' spheres) out of one kind of reflection, wrong on
// purpose: the first glass or water's (ReflectionLayer.hlsl); that of glass seen in a mirror or behind other glass
// (GBufferCommon.hlsli, a ray to the side); and what the camera's own ray meets once glass has turned it back (the same).
#define LIGHTING_TEST2_NO_LAMPS_FIRST_GLASS 131072u
#define LIGHTING_TEST2_NO_LAMPS_LATER_GLASS 262144u
#define LIGHTING_TEST2_NO_LAMPS_TURNED_BACK 524288u
// Lamps mirrored in glass past the first go in the denoiser plugin's transparency layer with the rest of glass's reflections, as
// before 2026-12-31: that layer isn't denoised, and these are noisy (GBufferCommon.hlsli).
#define LIGHTING_TEST2_LATER_LAMPS_IN_LAYER 16777216u
// How far apart, in rendered pixels each way, the far fog's sun weights are worked out.
#define FOG_FAR_WEIGHT_STEP 4
// Bounce light's new paths take their first bounce's direction from numbers spread evenly over
// neighbouring pixels and frames instead of independent random ones (PtEvenNumbers): calmer in dim,
// bounce-lit areas, at no measurable cost (the author's laptop, 2026-11-06: under 0.1 ms). Set only with
// bounce reuse off: a path reused in another pixel is replayed there from its random numbers, which
// these would break. Off for comparison: View > Debug > Measurements > Random First Bounces.
#define LIGHTING_PT_EVEN_FIRST 1048576u
// The least chance a path has of going on at a bounce (Russian roulette): below it the few that go
// on would carry too much each (fireflies).
#define PT_ROULETTE_MIN_KEEP 0.1

#define LIGHTING_GROUP_SIZE 8
#define PREPARE_LIGHTS_GROUP_SIZE 256

#ifdef __cplusplus
} // namespace ray::shader
#endif

#endif // RAY_LIGHTING_PARAMETERS_H
