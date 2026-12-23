// RayEngine - a surface shader's header (decision 0004, docs/shaders.md): the comment lines at
// the top of a `.surface.hlsl` file that name the shader, its shading model and its properties.
//
//   // [Shader] name "Rock" model Standard
//   (the engine's library shaders also give a fixed id "<32 hex digits>"; a project's shaders get
//   theirs from their sidecar, as every asset)
//   // [Property] texture BaseColorMap "Base Color" srgb white
//   // [Property] float RoughnessScale = 1.0 range(0, 2) "Roughness Scale"
//   // [Property] color Tint = (1, 1, 1) "Tint"
//   // [Property] toggle UseMoss = false "Moss"
//   (a Terrain shader adds `terrain` to its [Shader] line: the engine then gives it each layer's
//   textures and numbers as properties of its own; see kTerrainLayers)
//
// The engine reads them without compiling the shader: the material Inspector is generated from
// the properties, and the code that binds a material's values to the shader's names is generated
// from them too (S2). No GPU, so it is covered by tests.
// Copyright (c) 2026 RayEngine contributors.
#pragma once

#include "project/Guid.h"

#include <donut/core/math/math.h>

#include <string>
#include <string_view>
#include <vector>

namespace ray
{
    enum class ShadingModel
    {
        Standard,       // metal/rough PBR
        Translucent,    // thin surfaces light comes through: leaves, paper, cloth (S4b)
        Transparent,    // see-through: glass, water, ice, clear plastic, gems (refraction; S5)
        Sky,            // not a surface: the sky's colour in each direction (lights and sky K3); a
                        // `float3 Sky(SkyInput input)` function, used by a Sky component's material
        Clouds,         // not a surface: how much cloud there is at each point of the cloud layer
                        // (lights and sky K4a); a `void Clouds(CloudInput input, inout CloudOutput o)`
                        // function, used by a Clouds component
        Decal,          // not a surface of its own: a look projected onto the surfaces inside a Decal
                        // component's box (decals D1, decision 0019); a `void Surface(SurfaceInput
                        // input, inout SurfaceOutput o)` function as a surface's, its `opacity` how
                        // much of the decal there is at the point; used by a Decal's material
        Particles,      // not a surface: how each particle looks over its life (particles P1); a
                        // `void Particle(ParticleInput input, inout ParticleOutput o)` function, used
                        // by a Particle Emitter component
        Post,           // not a surface: a full-screen effect of the project's own, over the finished
                        // picture (post shaders, 2026-11-16); a `float3 Post(PostInput input)` function,
                        // used by a Post Shader component
        SurfaceEffect,  // not a surface of its own: a step run after every surface's own shader, on what
                        // that shader worked out (surface effects, 2026-11-26: weather without copies of
                        // the library's shaders); a `void SurfaceEffect(SurfaceInput input, inout SurfaceOutput o)`
                        // function, used by a Surface Effect component
        Compute,        // not a surface: GPU work of the project's own (decision 0024): kernels it lists,
                        // each a `void Name(ComputeInput input)` function run over a grid, on textures and
                        // buffers the engine keeps for it; used by a Compute Pass component
        Hair,           // a strand of hair or fur (decision 0029)
        HairSimple,     // hair cards: flat strips with strands painted on them (decision 0029)
        Skin,           // light goes in and comes out somewhere else (decision 0027): skin, wax, marble
        Cloth,          // fabric: a soft sheen in place of a reflection, light through thin ones (decision 0026)
        Volume,         // not a surface: what is in the air at a point (decision 0025): how thick, what
                        // colour, a glow; a `void Volume(VolumeInput input, inout VolumeOutput o)`
                        // function; used by a Fog component's Shader
    };

    // How many 32-bit words a Clouds shader's block may take (its number, a spare word, then its
    // properties): the second half of the engine's block (EngineBlock.h, CLOUD_BLOCK_OFFSET).
    inline constexpr uint32_t kCloudBlockWords = 64;

    // A model for a mesh's surface (Standard, Translucent, Cloth, Skin, Hair, HairSimple, Transparent), not a sky's or clouds'.
    inline bool IsSurfaceModel(ShadingModel model)
    {
        return model != ShadingModel::Sky && model != ShadingModel::Clouds && model != ShadingModel::Particles
            && model != ShadingModel::Decal && model != ShadingModel::Post && model != ShadingModel::SurfaceEffect
            && model != ShadingModel::Compute && model != ShadingModel::Volume;
    }

    // A [Preset] name for a field of the component a Particles shader sits on rather than one of the
    // shader's properties ("Emitter.rate=40": the Particle Emitter's Rate), so one preset sets how
    // particles move as well as how they look (particles P1).
    inline constexpr const char* kEmitterPresetPrefix = "Emitter.";

    enum class ShaderPropertyType
    {
        Texture,        // a texture asset; `fallback` when none is set
        Float,          // a number, clamped to [min, max] when a range is given
        Color,          // three numbers, linear
        Toggle,         // true or false
    };

    // What a texture property reads as when no texture is set.
    enum class TextureFallback
    {
        White,
        Black,
        FlatNormal,     // (0.5, 0.5, 1): a normal map's "no change"
    };

    struct ShaderProperty
    {
        ShaderPropertyType type = ShaderPropertyType::Float;
        std::string name;               // the HLSL name the shader uses: "BaseColorMap"
        std::string label;              // the Inspector's: "Base Color Map"
        std::string tooltip;            // what it does, the Inspector's tooltip (a second "text" after the label)
        donut::math::float3 defaults = { 0.f, 0.f, 0.f };   // a Float's or Toggle's (0/1) is defaults.x
        bool hasRange = false;
        float min = 0.f;
        float max = 0.f;
        bool srgb = false;              // Texture: colour data (decoded from sRGB when read)
        // Texture: `channel`, a single-value map (roughness, metallic, height): the material picks which
        // of the texture's channels holds it (red by default) and can invert it (a smoothness map as
        // roughness), so a packed map (an ORM, a Mask Map) works as it comes; the shader reads it with
        // SampleChannel (texture packing, 2026-11-18: "the lack of source files being changed is EPIC").
        bool channel = false;
        TextureFallback fallback = TextureFallback::White;
        bool hdr = false;               // Color: may go above 1 (emission)
        // Color or Float: the surface gives off light only while every property marked so is above
        // zero (Standard: Emission and its strength). Decides, without running the shader, which
        // meshes are lights (the light list holds every emissive triangle).
        bool emission = false;
        // Color or Float, on a Particles shader (particles P2a): its particles take the scene's light
        // only while every property marked so is above zero (Particles Sharp: Lit Color). Decides,
        // without running the shader, whether the fog's grid must light the cells they're in.
        bool lit = false;
        // Any type, on a Sky shader with `detail`: read only by its SkyDetail function, which runs for
        // each ray, so a change of it doesn't draw the sky's map again (the stars' Rotation, set every
        // frame by game code, costs nothing more).
        bool detail = false;
        // Float: an `animated` shader moves with time only while every property marked `motion` is
        // not zero (Clouds Simple's Wind Speed): at 0 the engine doesn't draw it again every frame.
        bool motion = false;
        // Float or Color: `ignoredWith(Map)` names a texture property declared before it; while that
        // texture is set, the shader takes this value from it instead and the Inspector greys this
        // out (2026-10-15: "When ORM maps are used ... Roughness and Metallic sliders should be
        // ignored"; now its Roughness Map and Metallic Map).
        std::string ignoredWith;
        // Float or Color: `ignoredWhen(Toggle)` names a toggle property declared before it; while that
        // toggle is on, the shader doesn't use this value and the Inspector greys it out (the author,
        // 2026-10-21: the Water's Wind Speed and Direction while Scene Wind is on).
        std::string ignoredWhen;
        // Float, Color or Toggle: `ignoredUnless(Toggle)` names a toggle property declared before it;
        // while that toggle is off, the shader doesn't use this value and the Inspector greys it out
        // (2026-10-22: the Water's Surf, Spray Amount and Caustics need Shore Waves).
        std::string ignoredUnless;
        // Filled in by the engine, not set by a material or shown in the Inspector: a Terrain shader's
        // layer properties (below), which come from the Terrain component's Layers.
        bool engine = false;
        // A `// [Section] "Label" [closed]` line before this property: the Inspector shows a heading
        // here that folds the properties after it, up to the next section (K4b-4, 2026-10-23: four
        // layers of cloud noise, too many settings for one list). `sectionClosed`: folded at first.
        std::string section;
        bool sectionClosed = false;
        // `switch Name` on that line: a toggle property of the shader shown as a checkbox in the
        // heading, which greys out the section's properties while off (2026-10-24: "an enabled
        // checkbox to each cloud layer"). Its own row isn't shown (IsSectionSwitch).
        std::string sectionSwitch;
    };

    // A Terrain shader's layers (terrain T1, decision 0007): `terrain` on its [Shader] line gives it,
    // after its own properties, LayerCount, TerrainWidth and TerrainLength (metres) and then these
    // nine properties for each of kTerrainLayers layers, named "Layer<n><Field>" ("Layer0ColorMap"),
    // filled in by the engine from the Terrain component (decision 0007). Their words in the block
    // are consecutive, layer after layer, so surface/Terrain.hlsli reads layer n at a fixed stride.
    inline constexpr int kTerrainLayers = 8;
    // (Roughness, Height and Metallic Maps are single-value maps, `channel`: texture packing C, 2026-11-18;
    // Metallic last, so the others keep their words.)
    inline constexpr const char* kTerrainLayerFields[] = { "ColorMap", "NormalMap", "RoughnessMap", "HeightMap", "WeightMap",
        "Tiling", "HeightBlend", "ParallaxDepth", "MetallicMap" };
    inline constexpr int kTerrainLayerFieldCount = 9;
    std::string TerrainLayerProperty(int layer, const char* field);

    // A preset (`// [Preset] "Label" Name=value ...`, several lines with one label adding up): values
    // for some of the shader's properties, which the Inspector's Preset list sets all at once (one
    // undo step). A number's value in x; a colour's in x, y, z; a toggle's 0 or 1 (K4b-4, the author
    // 2026-10-24: cloud types to start from).
    struct ShaderPreset
    {
        std::string label;
        std::vector<std::pair<std::string, donut::math::float3>> values;
    };

    // ---- A Compute shader's own lines (decision 0024) ----
    // A texture the engine makes for a Compute shader and keeps from frame to frame:
    //   // [Texture] Height rg16f 512 512       (or `screen` for the picture's size)
    // Its kernels read and write it by name (an RWTexture2D); every shader of the project reads it with
    // ComputeTexture(Height) (not an r32ui one: it holds whole numbers, not something to sample).
    enum class ComputeFormat { R32F, RG32F, RGBA32F, R16F, RG16F, RGBA16F, RGBA8, R32UI };
    struct ComputeTexture
    {
        std::string name;
        ComputeFormat format = ComputeFormat::RGBA16F;
        bool screen = false;                // the picture's size (made again when it changes)
        uint32_t width = 0, height = 0;     // else this
    };
    // A buffer of numbers, the same way: // [Buffer] Points float4 4096   (an RWStructuredBuffer)
    enum class ComputeElement { Float, Float2, Float3, Float4, Uint, Uint2, Uint3, Uint4, Int, Int2, Int3, Int4 };
    struct ComputeBuffer
    {
        std::string name;
        ComputeElement element = ComputeElement::Float4;
        uint32_t count = 0;
    };
    // A kernel: // [Kernel] Step over Height [threads 8 8] [once]
    // run over a resource's texels or elements, `screen` (the picture's pixels), a count (`over 1024`)
    // or a size (`over 256x256`). In the order listed, each finished before the next starts. `once`:
    // only when the pass starts or its settings change.
    struct ComputeKernel
    {
        std::string name;
        std::string over;                   // a resource's name, or "screen"; empty: the size below
        uint32_t sizeX = 0, sizeY = 1;      // `over 1024` / `over 256x256`
        uint32_t threads[3] = { 0, 0, 0 };  // 0: the default (64 for a line, 8 by 8 for a picture)
        bool once = false;
    };
    // How many of each a Compute shader may have (its textures and buffers are bound to it in slots).
    inline constexpr size_t kMaxComputeTextures = 8;
    inline constexpr size_t kMaxComputeBuffers = 8;
    inline constexpr size_t kMaxComputeKernels = 16;
    const char* ComputeFormatName(ComputeFormat format);     // "rg16f": the header's word (and Vulkan's)
    uint32_t ComputeFormatChannels(ComputeFormat format);
    const char* ComputeElementName(ComputeElement element);  // "float4": the header's word (and HLSL's)
    uint32_t ComputeElementBytes(ComputeElement element);

    struct ShaderHeader
    {
        std::string name;               // "Standard"
        Guid id;                        // library shaders: from the header; null otherwise
        ShadingModel model = ShadingModel::Standard;
        // `cutout` on the [Shader] line: it has an Opacity function, so a material can use it with
        // Surface Cutout (holes where Opacity is below the material's Alpha Clip; step S4a).
        bool cutout = false;
        // `cutout from <Texture>` (performance P4): its Opacity is that texture property's alpha and
        // nothing else, so the engine can work out each triangle's solid parts and holes ahead of time
        // from the texture (opacity micromaps). Empty: Opacity is something else, asked on every hit.
        std::string opacityTexture;
        // `cutout from <Texture> or <Map>`: with <Map> set (a `channel` texture property), Opacity is its channel instead (a separate
        // opacity map beside the colour's; Hair Simple, 2026-12-23).
        std::string opacityMap;
        // `animated` on the [Shader] line (Sky and Clouds shaders): it changes with Time, so the sky is drawn
        // again every frame (otherwise only when something it depends on changes).
        bool animated = false;
        // A Volume shader that gives light (its code sets `.emission`): a Volume component's needs a texture for it.
        bool volumeGlows = false;
        // And one that moves or changes by itself (its code reads the time, the wind or a compute pass's texture): a Volume component's is
        // worked out again every frame, any other only when its box or settings change.
        bool volumeMoves = false;
        // `atmosphere` on the [Shader] line (Sky shaders): it draws with the engine's Earth air
        // (SkyInput.atmosphere), made from its material's Haze and GroundColor properties (the
        // Directional Light's Sun Through Air uses the same air). Without it there's no atmosphere
        // (black in SkyInput.atmosphere) and the sun goes through a clear day's air.
        bool atmosphere = false;
        // `detail` on the [Shader] line (Sky shaders; 2026-11-26): it also has `float3 SkyDetail(SkyInput
        // input)`, light added to the sky for each ray that reaches it (the camera's, a mirror's), behind
        // the clouds: what the sky's map is too coarse for (stars, a moon). Never part of the sky's light
        // on the scene.
        bool skyDetail = false;
        // `simulated` on the [Shader] line (a water shader, decision 0014: the library's Water): the engine
        // simulates its waves (an FFT ocean from its Swell and wind properties) and hands the shader
        // their heights and slopes (surface/Ocean.hlsli).
        bool simulated = false;
        // `volumetric` on the [Shader] line (a Clouds shader, decision 0016: the library's Clouds): its
        // clouds fill a slab of sky the Clouds component's Thickness deep above its Altitude, and the
        // shader gives their density at each point of it (CloudInput.height says where up the slab);
        // the engine marches through it. Without it, a Clouds shader draws a flat layer.
        bool volumetric = false;
        // `covermap` on the [Shader] line (a volumetric Clouds shader, 2026-10-24: the library's Clouds):
        // asked with CloudInput.height -4, it gives up to four layers' 2D cover (o.density and o.color),
        // which the engine keeps in a texture (the cover map) and the shader reads while the clouds are
        // marched (CloudCoverRead) instead of working its cover out at every step.
        bool coverMap = false;
        // `soft` (particles P3): a Particles shader whose particles go into the fog's grid as smoke
        // (thickness and colour, lit and shadowed with the fog) instead of being drawn as sprites.
        bool soft = false;
        // `solid` (particles P4): a Particles shader whose particles are each a copy of the emitter's
        // Prefab's mesh in the scene (lit, shadowed, reflected as any object), its `size` their scale.
        bool solid = false;
        // `lean` on the [Shader] line (Deform D1): it has a Lean function, so every instance of a mesh
        // with its material tilts as the function says (with the wind), every frame.
        bool lean = false;
        // `deform` on the [Shader] line (Deform D2): it has a Deform function, so a mesh with its
        // material has its vertices moved as the function says, every frame (bending, fluttering).
        bool deform = false;
        // `terrain` on the [Shader] line (terrain T1): a shader for the Terrain component, given the
        // layer properties above (engine-filled). Offered in the Terrain's Shader list, not to materials.
        bool terrain = false;
        std::vector<ShaderProperty> properties;
        std::vector<ShaderPreset> presets;
        // A Compute shader's (model Compute; decision 0024).
        std::vector<ComputeTexture> computeTextures;
        std::vector<ComputeBuffer> computeBuffers;
        std::vector<ComputeKernel> kernels;
        // Its text says TraceScene, or includes a file that might: the scene's objects are worked out for it.
        bool traces = false;
        [[nodiscard]] const ComputeTexture* FindComputeTexture(std::string_view name) const;
        [[nodiscard]] const ComputeBuffer* FindComputeBuffer(std::string_view name) const;
        // A kernel's grid size and thread group (its `over`, `threads` and the resources' sizes; a
        // `screen` one: `screenWidth` x `screenHeight`).
        void KernelGrid(const ComputeKernel& kernel, uint32_t screenWidth, uint32_t screenHeight, uint32_t grid[3]) const;
        void KernelThreads(const ComputeKernel& kernel, uint32_t threads[3]) const;

        [[nodiscard]] const ShaderProperty* Find(std::string_view property) const;
        // Whether a property is a section's switch (shown in its heading, not as a row of its own).
        [[nodiscard]] bool IsSectionSwitch(std::string_view property) const;
    };

    // Reads the header from a shader file's text. False (with every problem in `errors`, each with its
    // line number) if it has none or a line can't be read; lines that aren't header lines are ignored.
    bool ParseShaderHeader(std::string_view text, ShaderHeader& header, std::vector<std::string>& errors);

    const char* ShadingModelName(ShadingModel model);
}
