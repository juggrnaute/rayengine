# Writing shaders

How surfaces get their look in RayEngine: what a shader file is, how to write one, and the
library that comes with the engine. For people writing shaders and for agents.

**Status:** steps S1 to S6 (2026-10-14): the contract exists, the library has Standard, a
material picks its shader in the Inspector (which shows that shader's properties), textures are
read at the detail the ray's footprint needs, and a project can have its own shaders, compiled
while the editor runs, Cutout materials have holes, and the Translucent model (with the Translucent
shader) lets light through leaves, paper and cloth, and the Transparent model (with the
Transparent shader) bends light through glass and water, exactly in the reference path tracer
and closely in real time (S5b). The rest come next; each step fills in its part of this guide in the same change that builds it, so
this file always describes what the engine actually does. Sections marked *(to come)* aren't
there yet.

## The idea in one paragraph

A shader works out a surface's inputs at a point: its base colour, roughness, metallic, normal,
emission, opacity. It never lights anything. The lighting (the path tracer, the light sampling, the denoisers,
the fog's shadows) belongs to the engine and is the same for every shader, which is what keeps a
path-traced image correct. If you know node-based shader graphs from other engines: a shader file here is a
graph, `SurfaceOutput` is the master stack's inputs, and a shading model is the graph's target and
material type (Lit and Translucent, say).

## A first shader
1. In the Explorer, right-click a folder > **Create > Shader**. You get `New Shader.surface.hlsl`
   (type a name: the shader's name in the Shader list follows the file's), a copy of Standard to
   start from. Or right-click one of the shaders under **Engine > Shaders** (below Assets) > **Copy to Assets**:
   it lands in `Assets/Shaders/`.
2. Double-click it: it opens in your text editor (Notepad if Windows has nothing set for `.hlsl`).
   Change it, for example a tint that darkens towards the ground:

   ```hlsl
   // [Shader] name "Wet Rock" model Standard
   // [Property] color Tint = (0.5, 0.45, 0.4) "Tint"
   // [Property] float WetHeight = 0.5 range(0, 5) "Wet Below"
   void Surface(SurfaceInput input, inout SurfaceOutput o)
   {
       const float wet = saturate((WetHeight - input.position.y) * 4.0);
       o.baseColor = Tint * lerp(1.0, 0.4, wet);
       o.roughness = lerp(0.7, 0.15, wet);
   }
   ```
3. Save. The Console says "Shaders: compiled in ... s" a moment later (or what's wrong, with the
   line). Select a material, pick the shader in its **Shader** list; its properties appear below.
   Every save after that shows in the viewport within a second or two.

## Giving a material a shader
Select the material in the Explorer; the Inspector's **Shader** list holds the library's shaders.
Below it are the chosen shader's properties, built from its header: a texture slot for each
`texture`, a colour picker for each `color`, a slider (short range) or drag field for each
`float`, a checkbox for each `toggle`. Every change is saved to the material file at once and can
be undone. Hovering a property shows its name in the shader's code.

Switching shader keeps the values: they are stored by property name, so whatever the two shaders
share (same name, same type) carries over, and the rest stays in the file for switching back. A
property the material has no value for uses the shader's default. A material whose shader the
engine doesn't have (a project's shader deleted, say) draws as Standard, with a Console warning.

## Before you write a shader

Writing a shader costs compile time (2026-11-26: "the length of compile time is a major
roadblock"). A project with no shader files of its own uses the engine's shaders as they were
compiled with the engine: nothing to wait for. A project with **any** shader file has the editor
compile every pass that shades surfaces again, in the background, when the project opens for the
first time and each time a shader file is saved. So, in this order:

1. **A material on a library shader.** Standard, Translucent, Transparent, Terrain and the rest
   cover most surfaces with their settings and textures. Nothing to compile.
2. **A Surface Effect with the library's Weather** ("Surface effects", below), for rain and snow on
   everything at once. A component and its sliders. Nothing to compile.
3. **A shader of your own**: a surface shader for a look no library shader has, or a surface effect
   of your own for one look on many materials (dust, moss, a spreading effect). Both compile as
   above. Prefer one surface effect to copies of library shaders with the same lines added: a copy
   puts that whole shader into the compile again, and stops following the library's fixes.

## The shader file

A shader is one file, `<Name>.surface.hlsl`. The library's Standard shader
(`shaders/library/Standard.surface.hlsl`) in full:

```hlsl
// [Shader] name "Standard" id "a4ee46f5419c42d494a2393cafcc37ab" model Standard
// [Property] texture BaseColorMap "Base Color Map" srgb white
// [Property] color BaseColor = (1, 1, 1) "Base Color"
// [Property] texture RoughnessMap "Roughness Map" white channel
// [Property] float Roughness = 0.5 range(0, 1) "Roughness" ignoredWith(RoughnessMap)
// [Property] texture MetallicMap "Metallic Map" white channel
// [Property] float Metallic = 0 range(0, 1) "Metallic" ignoredWith(MetallicMap)
// [Property] texture NormalMap "Normal Map" normal
// [Property] color Emission = (0, 0, 0) "Emission" emission
// [Property] float EmissionStrength = 1 range(0, 10000) "Emission Strength" emission
// [Property] float EmissionTemperature = 6500 range(1700, 20000) "Emission Temperature"
// [Property] texture EmissionMap "Emission Map" srgb white

void Surface(SurfaceInput input, inout SurfaceOutput o)
{
    o.baseColor = BaseColor * SampleTexture(BaseColorMap, input).rgb;
    const float2 rm = SampleChannels(RoughnessMap, MetallicMap, input);   // (one read when they share a texture)
    o.roughness = HasTexture(RoughnessMap) ? rm.x : Roughness;
    o.metallic = HasTexture(MetallicMap) ? rm.y : Metallic;
    o.normal = SampleNormal(NormalMap, input);
    o.emission = Emission * EmissionStrength * SampleTexture(EmissionMap, input).rgb * TemperatureColour(EmissionTemperature);
}
```

### The header
Comment lines at the top, read by the engine without compiling the shader (the material Inspector
is built from them, and so is the code that hands each material's values to the shader):
- `// [Shader] name "Name" model Standard [cutout [from Texture [or Map]]] [lean] [deform] [terrain] [soft]`: the shader's name, its shading
  model (`Standard`, `Translucent`, `Cloth`, `Skin`, `Hair`, `HairSimple` or `Transparent` for a surface; `Sky`, `Clouds` or `Particles` for those components; `Decal`; `Post` for a full-screen effect, see "Post shaders"; `SurfaceEffect` for a step after every surface's shader, see "Surface effects"), `cutout` if it has an `Opacity` function (see
  "Cutout"; `cutout from BaseColorMap` if that function is just that texture's alpha, `cutout from BaseColorMap or OpacityMap` with an opacity map), `lean` if it has a `Lean` function (see "Moving in the wind"), `deform` if it has
  a `Deform` function (see "Moving vertices") and `terrain` if it is a Terrain component's shader
  (see "Terrain shaders"). Property names can't be these functions' names. The library's shaders also give a fixed `id "<32 hex digits>"`, which
  material files store; a project's own shaders (S3) get theirs from their `.meta` sidecar, like
  every asset.
- `// [Property] <type> <Name> [= default] [range(min, max)] "Label" [flags]`, one per property, in
  the order the Inspector shows them. `<Name>` is what the shader's code calls it.

| Type | Default | Flags |
| --- | --- | --- |
| `texture` | none: say what it reads as when no texture is set | `white` (the default), `black`, `normal` (a flat normal); `srgb` for colour data |
| `float` | `= 0.5`; `range(0, 1)` clamps it (a short range is a slider in the Inspector, a long one a drag field) | `emission`; `lit` (particles); `ignoredWith(Map)`; `ignoredWhen(Toggle)`; `ignoredUnless(Toggle)`; `motion` |
| `color` | `= (1, 0.5, 0)`, linear; white if left out | `hdr`: may go above 1; `emission`; `lit` (particles); `ignoredWith(Map)`; `ignoredWhen(Toggle)`; `ignoredUnless(Toggle)` |
| `toggle` | `= true` or `= false` | `ignoredUnless(Toggle)` |

**Descriptions.** A second text in quotes after the label is what the property does, shown as
its tooltip in the Inspector: `// [Property] float Detail = 0.5 range(0, 1) "Detail" "Big soft
shapes (0) against small lumps (1)."` Say what changes on screen, in plain words (no double quotes
inside).

**Presets.** `// [Preset] "Label" Name=value Name=value ...` lines give the Inspector a **Preset**
list (for a component's shader: under its Shader field) that sets those properties all at once, one
undo step; several lines with the same label add up. A number is `Name=0.5`, a colour
`Name=(1, 0.9, 0.8)`, a switch `Name=true`. Names must be the shader's own number, colour or switch
properties (the header is refused otherwise). A preset only sets what it names: name every setting
that should change (the Clouds shader's presets turn every layer on or off). A particles shader's preset may
also set its Particle Emitter's numbers, as `Emitter.<field>=value` (`Emitter.rate=30`,
`Emitter.gravity=-0.25`; the field names are the emitter's in scene files), so one preset is a whole
effect (see "Particles shaders").

**Sections.** A `// [Section] "Label"` line between properties puts a heading in the Inspector
before the next property; clicking it folds everything after it, up to the next section (the
Clouds shader's five layers). `// [Section] "Label" closed` starts it folded: for settings most
people leave alone. `switch Name` after the label (`// [Section] "Layer 1: Cumulus" switch
CumulusEnabled`) puts a checkbox in the heading for one of the shader's `toggle` properties, instead
of a row of its own; while it's off, the section's settings are greyed out (the shader decides what
off means: the Clouds shader leaves the layer out). The properties' names stay as they are (a
section is only for the Inspector), so give each a name of its own: `ShapeSize`, `ErosionSize`,
and the same label `"Size"` under each.

`emission` marks the properties that decide whether the surface gives off light: it does only
while every property so marked is above zero (Standard: `Emission` and `EmissionStrength`). The
engine decides from them, without running the shader, which meshes go into the light list (every
emissive triangle is a light the renderer samples), so mark every property your emission is
multiplied by, and a surface whose emission is black isn't counted as a light. (Not a tint that is never black, such as `EmissionTemperature`: marking it would only ask for it to be above zero.) A shader with none
marked is never a light.

`motion` (an `animated` shader's numbers) marks what makes it move: while any property so marked is
0, the engine takes the shader as still and stops drawing it again every frame (Clouds Simple's Wind
Speed; a sky's or clouds' speed of your own).

`ignoredWith(Map)` names a texture property declared above it whose texture, when one is set,
takes this value's place: the Inspector greys the value out and its tooltip says the map sets it.
The shader does the taking, with `HasTexture(Map)` (Standard: `o.roughness = HasTexture(RoughnessMap) ?
rm.x : Roughness;`). 2026-10-15: with a map, Roughness and Metallic are ignored.

`channel` on a texture property makes it a **single-value map** (roughness, metallic, height: one
number per texel). The material picks which of the texture's channels holds the value (red by
default) and can invert it, so a texture that packs several (an ORM: roughness green, metallic blue;
a Mask Map: metallic red, smoothness alpha, inverted for roughness) goes in each slot as it is, and
your files never change. The Inspector shows a **Channel** and **Invert** under the slot. Read it
with `SampleChannel(Map, input)` (one number; 1 without a texture), or two at once with
`SampleChannels(A, B, input)`, which reads the texture once when both slots use the same one. For
your own reads, `TextureChannel(Map, SampleTexture(Map, input))` picks the channel from a reading,
and `SameTexture(A, B)` says whether two slots read one texture. `Parallax` reads its height map's
channel. `SampleTexture` on such a slot returns the whole texel, all four channels.

`ignoredWhen(Toggle)` names a toggle property declared above it which, while on, leaves this value
unused: the Inspector (a material's, and a component's shader settings: a Sky's, Clouds' or
Water's) greys it out and says so on hover. The shader does the ignoring (the Water: Wind Speed and
Wind Direction while Scene Wind is on, the scene's Wind then setting the chop).

`ignoredUnless(Toggle)` is the other way round: the value is unused while that toggle is **off**,
greyed out the same way (the Water: Surf, Spray Amount and Caustics while Shore Waves is off; the
shore's features all need its waves). A toggle can take it too.

A mistake in a header line is reported with its line number and what's expected. A shader's
properties must fit in 126 numbers (a colour is three, everything else one; 62 before terrain T1,
whose layers take 67).

### `Surface`
`void Surface(SurfaceInput input, inout SurfaceOutput o)` works out the surface's inputs. `o` comes
filled with the defaults below, so a shader sets only what it needs.

`SurfaceInput`:

| Field | What it is |
| --- | --- |
| `position` | where the ray hit, world space, metres |
| `geometryNormal` | the triangle's normal, facing the ray |
| `normal` | the mesh's smooth normal there, facing the ray. Lighting treats the smooth surface these normals describe as the real one (the shadow terminator fix, below "SurfaceInput"), so a low-poly mesh with smooth normals lights smoothly where light grazes it |
| `uv` | the mesh's first texture coordinates (0 if it has none) |
| `rayDirection` | the ray's direction, towards the surface |
| `textureLod` | the engine's, for `SampleTexture`: how much texture the ray's footprint covers |
| `tangent` | the engine's, for `SampleNormal`: world space along +U (xyz) and the bitangent's sign (w); 0 when the mesh has no UVs |
| `uvPerMetre` | the engine's, for `Parallax`: how far the texture coordinates go per metre of surface at the hit |
| `cameraRay` | the engine's (terrain T1): true for what the camera sees, directly or through mirrors and glass; false for the real-time path tracer's bounces off rough surfaces, whose light shows the surface only blurred, and for light rays crossing glass and water on their way to a light, which only ask how much gets through; a shader can skip fine detail there (the Terrain shader drops normal maps, height blending, parallax and all but one projection; Water Simple takes the moved mesh's normal without ripples). Always true in the reference path tracer, which stays the truth |
| `time` | seconds since the editor started, for things that move: `input.uv + float2(0.02, 0) * input.time` slides a texture a fiftieth of its width a second (water, clouds, wind). It stands still while the reference path tracer accumulates, and steps 1/60 s a frame when headless (the same image every run) |

**Light on smooth low-poly meshes (the shadow terminator).** A mesh's triangles are flat, but
its vertex normals describe a smooth surface, and shading follows the normals. Where light grazes
such a mesh, a triangle tipped just past facing away from the light would otherwise go dark all at
once (and shadow rays starting on it would clip its neighbour), showing hard triangle-shaped
shadows (2026-10-18, on a sculpted terrain). So both renderers (Hanika, "Hacking the
Shadow Terminator", Ray Tracing Gems II, ch. 4):
- decide whether light can reach a point against the smooth normal there (before normal maps),
  not the flat triangle's, so a normal map still can't light a point from below the surface;
- start light and bounce rays from the smooth surface, lifted off the flat triangle (a few
  centimetres on a 2 m terrain triangle; at most half the triangle's size).
Meshes without vertex normals, triangles whose vertex normals point more than about 75 degrees
away from them (cards bent on purpose; corners bent past 60 degrees are eased in for the lift),
and thin, see-through or
cut-out surfaces (Translucent, Transparent and Cutout materials: leaves, glass, water) keep the
flat triangle, as before. A shader's `normal` should be unit length (it's made so if not). The cost is a few arithmetic operations a hit, no extra rays. A shader
sees `geometryNormal` (the flat triangle) and `normal` (smooth) as before.

`SurfaceOutput`:

| Field | Default | What it is |
| --- | --- | --- |
| `baseColor` | white | linear colour; for metals, the colour of the reflection |
| `roughness` | 0.5 | 0 mirror-smooth to 1 fully rough; below 0.05 a perfect mirror (an exact reflection, in both renderers) |
| `metallic` | 0 | 0 non-metal to 1 metal |
| `specular` | 0.5 | how much non-metals reflect head-on: 0.5 is the usual 4% |
| `normal` | the smooth normal | world space, unit length |
| `emission` | black | light given off, any brightness |
| `opacity` | 1 | (not read: Cutout asks the `Opacity` function) |
| `sheen` | black | Cloth: the colour and strength of the light its fibres catch at the edges |
| `transmission` | black | Translucent, Cloth and HairSimple: the colour of the light from behind that comes through (0 to 1). Transparent: the colour light takes going through (thin: one pass; solid: after `transmissionDistance` inside) |
| `scatterDistance` | (0.00367, 0.00137, 0.00068) | Skin: how far light spreads under the surface before it comes out, metres, per colour. 0: a plain surface |
| `hairRoughnessAround` | 0.3 | Hair: how widely light spreads round a strand, 0 to 1 (`roughness` is how widely along it) |
| `hairTilt` | 0.035 | Hair: how far a strand's scales lean towards its tip, in radians |
| `hairDirection` | down the texture | HairSimple: the way the strands painted on the card run, root to tip, world space |
| `shine` | 1 | HairSimple: how strong the highlights are, 0 none to 1 real hair's |
| `ior` | 1.5 | Transparent: index of refraction: 1.5 glass, 1.33 water, 1.31 ice, 2.42 diamond |
| `transmissionDistance` | 1 | Transparent, solid: metres inside before the light has the `transmission` colour |
| `scattering` | black | Transparent, solid: of the light the inside takes out of a beam (what `transmission` and `transmissionDistance` say), the share it scatters rather than absorbs, per colour, 0 to 1. Black for glass; water's makes it glow from inside (the Water shader's **Scatter Color**, "Light inside water" below). Costs a ray towards the sun per pixel seen through it, in real time |
| `thin` | false | Transparent: a thin sheet (a window pane as one quad): light isn't bent, and is tinted once |
| `coat` | 0 | Standard: a clear lacquer layer on top, 0 none to 1 full (Clear Coat, S6) |
| `coatRoughness` | 0.1 | Standard: how rough the coat is (below 0.05 a perfect mirror, as `roughness`) |
| `cover` | 0 | Transparent: an opaque, rough layer over part of the surface, 0 none to 1 all (foam on water; frost or dirt on glass). Where it covers, the camera sees the layer, lit as a rough surface of `coverColor`, and doesn't see through. A cover between 0 and 1 shows in that share of frames (the denoiser blends them) |
| `coverColor` | 0.9 | Transparent: the cover's colour, linear |
| `coverShore` | 0 | Transparent: metres. The cover also gathers where the water under the point is shallower than this (foam along a shore): the engine finds the depth with a ray straight down. 0: not |
| `coverBreakup` | 0.5 | Transparent: 0 to 1, the pattern the shore's cover breaks up by: touching the shore it's all cover, towards `coverShore` deep only where this is low |

### Textures
Read textures only with the engine's helpers:
- `SampleTexture(Map, input)`: the texture at the hit (its fallback if none is set).
- `HasTexture(Map)`: whether the material set a texture for it (for `ignoredWith`).
- `SampleTextureFootprint(Map, uv, uvFootprint)`: the texture at coordinates the shader works out
  itself, at the detail a pixel covering `uvFootprint` of them holds (the texture's own size
  decides the level): the Water shader's Foam Texture, laid on the water by position.
- `SampleNormal(Map, input)`: a normal map's normal, in world space.
  `SampleNormalStrength(Map, input, strength)` scales the bumps (0 flat, 1 as baked, more
  exaggerates; the library shaders' Normal Strength). Maps are **OpenGL-style** (green towards the
  image's top), as Blender and Substance's "OpenGL" preset bake them; DirectX-style maps
  show their bumps inverted until a Flip Green option exists. The tangents are
  MikkTSpace's, computed on import (`src/assets/MeshTangents`), what bakers use, so baked maps
  match. A mesh without UVs has none: the smooth normal.
- `input = Parallax(HeightMap, input, height);` (first thing in `Surface`): parallax occlusion
  mapping (pixel displacement). Every texture read after it with `input` shows the
  surface the height map describes (white: the surface itself; black: `height` metres deep), seen
  from the ray's own direction, so reflections and bounced light see it too. It steps down
  through the height (8 steps looking straight down to 32 along the surface), stops at the
  first point under it, then homes in on the crossing with 5 more reads (the secant method), so
  steep slopes of the map seen at a low angle don't show as terraces (2026-10-18). The triangles don't move: silhouettes stay flat, and shadows and contact
  fall as on the flat surface. It does nothing without a map, on a mesh without UVs, or where the
  bumps would be smaller than a texel of the map at the detail the ray reads it (far away, most
  bounce rays), so those cost nothing. Height is in metres in the world: a scaled-up instance's
  texture stretches but its bumps stay as deep. `Opacity` doesn't get it (a Cutout's holes stay where the flat
  surface has them).

Why not `.Sample` like a raster shader: a ray has no screen derivatives, so the hardware can't pick
a texture's detail level. The helpers pick it from the ray's footprint instead (ray cones,
`shaders/surface/RayCone.h`): each ray carries a cone that widens with the distance travelled; where
it hits, the cone's width against the size of a texel picks the mip level. Far away and at
grazing angles textures read smaller mips, so they don't sparkle or shimmer. Camera rays widen by a
pixel per metre of distance, and keep that through mirrors (reflections stay sharp); after a
bounce off anything rougher the cone widens faster (about 1 degree), since those textures only
show, blurred, in the light the bounce brings.

## How shaders are compiled and shipped
- **Today** (the engine's library only): when the engine is built, the shaders are compiled with
  the rest of the engine's shaders into GPU programs (DXIL for DirectX 12, SPIR-V for Vulkan) in
  `bin/shaders/`; the passes that read surfaces contain the library's shaders. A packaged build
  ships that compiled folder beside the executable, and the library's `.hlsl` files in
  `bin/shaders/library/` (the engine reads their headers when it starts: the shader list and the
  Inspector).
- **How a material's values reach its shader**: each material has a block of 64 numbers on the GPU
  (`shaders/surface/SurfaceProperties.hlsli`): the shader's number, the material's Alpha Clip, then
  its properties in header order (a texture is its index, -1 for none). The code that turns a shader's property names into
  reads from that block, and the switch that runs each material's shader, is generated from the
  headers (`shaders/surface/SurfaceShaders.generated.hlsli`, written by
  `src/assets/SurfaceShaders.cpp`); a shader file never changes for it. Changing a library shader's
  header means regenerating it: run the tests with `RAY_UPDATE_GENERATED=1` (the tests fail while
  it's out of date). Standard is always number 0, the rest in file-name order.
- **The light list** asks each emissive triangle's shader for its emission once, at the triangle's
  centre, with textures read at the mip level that averages them over the triangle.
- **Your project's shaders in the editor** (S3): when the project opens and whenever a
  `.surface.hlsl` in Assets/ is saved, added, renamed or removed, the editor compiles the passes
  that run surface shaders (the reference path tracer, the G-buffer, the bounce light's passes, the light
  list: those that include `SceneAccess.hlsli`) again, in the background, with the engine's own
  shader build tool (ShaderMake and DXC, with exactly the build's settings) into the project's
  `Cache/Shaders/`. About a second. The library's shaders come first (Standard is number 0), then
  the project's by path; a project shader's id is its `.meta` GUID. The generated binding file is
  the project's own (`Cache/Shaders/generated/ProjectSurfaceShaders.generated.hlsli`; the passes
  pick it with `RAY_PROJECT_SURFACE_SHADERS`).
- **Only the passes that run** (2026-11-01): the editor's compile leaves out the compute versions
  of the camera's pass, bounce light's path passes and the reference, which run only when a
  measurement switch (View > Debug > Measurements) or a GPU without ray tracing pipelines asks for
  them: about two fifths of the compiler's work (on Linux, compiling one at a time: the compute
  versions about 3 minutes, the reference's pipeline about 2, the rest about 2.5). Turned on, the
  editor compiles them into your shaders then (the Console says so; a minute or so); until it's
  done, the engine's own versions run, and materials using your shaders draw as Standard in them.
  The reference is compiled into your shaders only while View > Reference Path Tracer is on (the author,
  2026-11-04; before, always: it was most of every save's wait). Ticked the first time, it compiles
  in the background, a few minutes (the Console says so, and the line over the Scene shows the time
  so far); until then it runs the engine's own, your shaders' materials drawn as Standard in it.
  Its pipeline is still made at start, the engine's own or yours. A game's shader compile leaves the
  reference out too, and its pack has none.
- **Loading in the background** (2026-11-04): after a compile, the graphics driver builds the new
  ray tracing pipelines (on a laptop, a minute or two after the first compile of a project), on a
  background thread: the editor keeps working with the old shaders, a line over the Scene's
  bottom-right corner says "Loading the new shaders" with the time so far, and they switch in between
  two frames when ready. Switching the ray tracing pipelines or the reference meanwhile waits for it.
  A built game does the same at its start, its splash shown until its shaders are in (2026-11-04: the
  game's window had stopped responding for that minute).
  Opening a project whose shaders are already compiled loads them the same way, once the scene is
  open (its materials drawn as Standard for that minute); the reference's pipeline from your shaders
  is made only while the reference is on (else the engine's, ready at once).
- **Nothing to compile when nothing changed** (2026-11-01): opening the project compiles only if
  its shaders, the compiler or the engine's passes differ from the last compile (the same stamp a
  game checks, `Cache/Shaders/<api>/compiled.txt`); otherwise the last compile is used at once.
- **A save compiles only what the saved shader is in** (2026-11-03). Each compiled pass keeps a
  key of everything it was made from (`Cache/Shaders/<api>/compiledkeys.txt`); a save compiles
  only the passes whose key changed:
  - The three ray tracing pipelines (the camera's pass, bounce light's paths, the reference) are
    compiled as a shared part plus a small piece per shader (`GBufferDxrBase.bin`,
    `GBufferDxrHit3.bin`, ...). Saving a surface shader compiles its pieces and the shared parts
    that run surface shaders.
  - Each pass runs some kinds of shader: surface shaders, Cutout ones' Opacity only, sky, clouds
    or particles. Saving a sky, clouds or particles shader compiles only the passes that run that
    kind (the sky's passes, the cloud panorama, the particles' simulation); saving a surface shader
    leaves those out.
  - A Cutout shader is no different (2026-11-04: before, saving one compiled every shader's piece).
  - Changing a shader's properties (its `[Property]` lines, which every pass reads) or adding,
    renaming or removing a shader still compiles everything.
  - With the reference path tracer on, a surface shader's save also compiles its shared part, the
    slowest of all (about 2 minutes on Linux, compiling on two cores; it holds the volumetric
    clouds). Off, it isn't compiled at all.
  - A file your shader includes (quoted, beside it) counts as part of the shader.
  - Measured on Linux (Vulkan, two cores): saving a surface shader about 24 s, against 52 s for
    everything.
- **A new compiler compiles everything again.** The compiler only remakes a shader that is older
  than its source, so after a new compiler version or shader model (an engine update, or switching
  to a branch built with another one) its old shaders would stay and could fail to load. The build
  and the project's `Cache/Shaders/` each keep a note of what made their shaders
  (`toolchain.txt`); when it differs, they're all compiled again, once. Every engine shader is
  Shader Model 6.9.
- **Where it can compile:** on a machine that has the engine's source folder, where the engine was
  built: the engine's own shader sources aren't shipped with a packaged editor. A packaged editor elsewhere still runs the
  library and shows a warning instead of compiling. (A ray tracing pipeline version, decision
  0004's option B, would compile a shader on its own; measured in step B0 and kept for later.)
- *(to come)* **A game build**: every shader compiled once when packaging; players never compile
  shaders or see their source.

## Shading models
The lighting part, owned by the engine; a shader names one. One thing the engine changes after any
shader, near water: where a simulated Water's swash has wetted the ground (**Wet Sand**, below), a
solid surface (anything but Transparent) is darker and, for a couple of seconds after the water
leaves, shinier, whatever its shader said (decision 0015). A shader can't see or undo it.
- **Standard**: metal/rough PBR, as glTF defines it. Reads `baseColor`, `roughness`, `metallic`,
  `specular`, `normal`, `emission`. Non-metals reflect `0.08 x specular` head-on (4% by default) and
  show the rest of their base colour as diffuse; metals reflect their base colour and have no
  diffuse. **Clear Coat** (S6) is a feature of it: with `coat` above 0, a clear lacquer layer on
  top reflects like varnish (4% head-on, more at grazing angles, its own `coatRoughness`) and
  dims everything under it by what it reflects: car paint, varnished wood, lacquered furniture.
  0 costs nothing. In real time the denoisers get a roughness between the base's and the coat's
  (by how much coat). (In mirrors and through glass the coat's reflection dims with them but
  keeps its colour; a mirror-smooth metal with a coat is shown as a mirror, without the coat.)
- **Translucent** (S4b): thin surfaces light comes through: leaves, grass, paper, cloth, a
  lampshade. Standard's reflection (no metals), plus `transmission`: light arriving from behind
  comes through in that colour, spread evenly on the near side (as Lambert diffuse does when
  reflecting). What comes through is taken from the diffuse reflection (the base colour is scaled
  down by the transmission's strongest channel), so the surface never gives out more light than
  arrives. Everywhere the lighting reads it: the light sampling picks lights behind a leaf,
  its bounce paths and the reference's paths go through, shadow rays leave from the right side,
  and the denoisers count it as diffuse light.
- **Cloth** (2026-12-22, decision 0026): fabric: cotton, wool, denim, felt, velvet. `baseColor` as
  Standard's, and instead of a reflection a **sheen**: the soft light fibres catch at the edges, in the
  colour and strength of `sheen`, `roughness` how wide it spreads (0.2, the least, a tight rim: velvet; 1 a haze
  all over: wool). `transmission` lets light through from behind, as Translucent's (a curtain, a thin
  shirt). `metallic`, `specular` and the coat aren't read. What the sheen takes is left out of the cloth
  under it, so white cloth never gives back more light than it gets. Silk and satin shine along their
  threads, which this doesn't do: use Standard for them.
- **Skin** (2026-12-22, decision 0027): skin, wax, marble: Standard's surface (no metals), but the light that isn't
  reflected goes in, wanders under the surface and comes out somewhere else, `scatterDistance` metres off or so, each colour its own.
  Shadows on a face get soft, warm edges and thin parts glow against the light. The base colour is still the colour it
  has in even light. The mesh must be closed, with its normals pointing out, and modelled at its real size. The Reference
  follows the light through the mesh. Real time finds one place nearby for each pixel each frame and lights that instead (the **Skin light**
  row in Stats, there only while the scene has a material on this model): on a face the two look alike; a thin ear against the sun
  glows about a quarter less in real time. Skin seen in a rough reflection, or that bounced light meets, is plain in real time, and so is skin so far away
  that the scattering is smaller than a pixel. The coat isn't read.
- **Transparent** (S5a): see-through things that bend the light: glass, water, ice, clear
  plastic, gems. No diffuse colour: at each point the light either reflects (how much from `ior`
  by Fresnel's law: 4% head-on for glass, all of it at grazing angles, and all of it inside past
  the critical angle) or goes through, bent by `ior` and coloured by `transmission`. A solid
  object fades light by the distance it travels inside (thick parts deeper in colour); it must be
  a closed mesh with its normals pointing out, so the engine knows inside from outside. `thin`
  is for a single sheet. `roughness` frosts it; `baseColor`, `metallic` and `specular` aren't
  read. The reference path tracer does all of it
  exactly. **Real time** treats glass as a see-through filter: the camera's ray bends through it to what's behind (up to six
  glass surfaces deep), which is then lit and denoised as if seen directly, tinted by the glass;
  the glass's reflection of lights and sky is added on top (not of the lit surfaces around it,
  only 4% head-on); light reaches things behind glass straight through it, tinted (coloured
  shadows, sunlight through a window, light shafts in the fog), without bending (no caustics:
  the reference has those). Frosted glass (Roughness above 0) is seen through the same way, and
  what it shows is then blurred among its own pixels (S5c, a screen-space blur): wider for rougher
  glass (by Roughness squared, per glass surface) and for things further behind it, up to 64
  pixels each way. Every pixel within the blur counts (a tap per pixel, up to 64 a side, wider
  blurs reading between pixels), so a bright sun or lamp behind it spreads into a soft glow rather
  than a grid of dots (2026-10-18). It costs more the wider it is; the Stats panel's
  "Frosted glass" line shows it. The sun behind frosted glass isn't blurred with the rest: it's
  drawn as the round glow the glass spreads it into (a Gaussian as wide as the glass's spread, all
  of its light kept) and added after the blur, since blurred it showed the blur's square reach.
  Other very bright things behind it (a lamp's sphere, an emissive cube) are blurred as before. The blur reads
  the glass's pixels by how far inside the glass they are: one touching the glass's edge counts a thousandth of one
  five rendered pixels or more from it. A pixel near the edge also holds a little of whatever stands beside or in
  front of the glass there, and a bright lamp in front of a frosted window otherwise spreads into the glass round and
  below it as speckle. The edge's own pixels are still blurred, mostly from those further in.
  What frosted glass reflects directly (a lamp, the sky) is blurred on its own and added after: as wide as the glass
  spreads a reflection (four times what one surface spreads what's seen through it) of something that far from it,
  whatever stands behind the pane. (Each pixel blurs at its own width, so where the things mirrored change distance
  the softness changes with them. With DLSS Ray Reconstruction, fog in front of the glass doesn't dim that
  reflection. The light on what the glass mirrors, as against lamps and sky seen in it, is still blurred with what's
  seen through.) It is a second blur: the "Frosted glass" line shows both. Past six glass surfaces, glass turns into a surface light glows through.
- **Hair** (2026-12-22, decision 0029): one strand of hair or fur. Light glances off it (a white highlight), goes through
  it (hair glows with the light behind it), or comes back off its far wall (a second, coloured highlight nearer the root), and what is
  left goes on to the next strand. `baseColor` is the colour a mass of it looks. For meshes made of strands (`.hair` files,
  `docs/assets.md`): the mesh's tangent has to run along the strand, from root to tip. The
  Reference follows light through up to 200 strands, real time through up to 20 (the **Hair light** row in Stats; there only while
  the scene has hair). In real time the strands after the first take the first one's colour and roughness. Hair
  seen in a reflection, or that bounced light meets, is plain in real time, so skin under thin hair is a little darker than in the
  Reference.
- **HairSimple** (2026-12-23, decision 0029): hair cards, flat strips with many strands painted on them. `baseColor` lit as a soft
  surface, light from behind coming through (`transmission`), and a strand's two highlights in place of a reflection: a white one,
  and a wider one in the hair's colour, both stretched across the strands. `hairDirection` says which way the strands run and
  `shine` how strong the highlights are. For models that come with cards; strands on the Hair model look better, up close most of all. It's
  lit with everything else, in no pass of its own.

**Features, not shaders** (2026-10-14; spec 03): Emission (every model; every library
shader has Emission, Emission Strength and an Emission Map), Cutout (a material's Surface, on any
shader with `Opacity`) and Clear Coat (Standard) are options of a shader, not shaders of their
own. Glowing glass (Transparent with emission) is a light: in real time, the rays that find
lights by hitting them (direct light's rays along a reflection, bounce light's bounces) stop at it; shadow rays pass it as any glass. There's no Unlit shader: glowing things are emission, which also lights the
scene; Unlit waits until something needs it.

## Cutout: `Opacity`
For fences, leaves, grass cards: a material with **Surface: Cutout** has holes where its shader's
`Opacity` is below the material's **Alpha Clip** (both in the material's Inspector, above the
properties). A shader offers it by putting `cutout` on its [Shader] line and defining:

```hlsl
// [Shader] name "Leaf" model Standard cutout
float Opacity(SurfaceInput input)
{
    return SampleTexture(LeafMap, input).a;
}
```

- **`cutout from <Texture>`: faster leaves.** If `Opacity` returns one texture property's alpha
  and nothing else (as above: `// [Shader] name "Leaf" model Standard cutout from LeafMap`), say
  so on the [Shader] line. The engine then works out ahead of time, from that texture, which parts
  of each triangle are solid and which are holes (opacity micromaps), and the ray tracing hardware
  settles those parts by itself: `Opacity` runs only near the edges of the leaves. It's the same
  picture, faster; it needs a GPU and driver with opacity micromaps (the log says at start), and
  costs a moment when the scene loads (the log says how long). If `Opacity` does anything else (a
  second texture, a number it multiplies by, the time), leave `from` out: the engine would trust
  the texture and get the holes wrong. With a separate opacity map, declare it with `channel`, `return
  SampleOpacity(LeafMap, HolesMap, input);` and say `cutout from LeafMap or HolesMap`: the map where a material has one, else the first
  texture's alpha. The library's Cutout-capable shaders have `cutout from BaseColorMap`; Standard, Translucent, Cloth and Hair Simple `or OpacityMap`. Bounce light goes further: it settles even the edges from the
  micromaps (each tiny piece solid or empty by the texture at its middle), so `Opacity` doesn't run
  for it at all; the camera, shadows and sharp reflections still ask it at the edges.
- Far away, textures read inside `Opacity` keep their coverage (2026-10-19): a smaller mip's
  alpha averages leaves with the gaps between them, so it falls below the Alpha Clip and far trees
  and grass thinned to nothing; while `Opacity` is asked, the engine raises a texture's alpha by a
  quarter for each mip level smaller. Nothing to do in the shader.
- Every ray that touches a Cutout surface asks, so light, shadows, bounce light, reflections and
  the fog's light shafts all come through the holes. Only Cutout materials pay: the engine marks
  every other surface solid for the ray tracing hardware, which then never asks.
- Keep `Opacity` cheap: a texture read, maybe times a number. It gets `position`, the triangle's
  `geometryNormal` (also as `normal`: the smooth normal isn't worked out for it), `uv`,
  `rayDirection`, `textureLod` and `time`.
- Standard's is its **Opacity Map**, or without one its Base Color Map's alpha. Setting an Opacity Map in the Inspector sets Surface to
  Cutout. It reads the map's red channel; pick Alpha under **Channel** for a picture whose shape is in its alpha.
- Not yet: the editor's selection outline treats holes as solid (clicks go through a micromap's
  holes, not yet through the unsure edges); the ray tracing pipeline version of the reference (off
  by default) treats Cutout surfaces as solid except where micromaps say otherwise.

## Sky shaders (`model Sky`)
*(Lights and sky K3, 2026-10-15.)* A shader on the **Sky** model draws the sky instead of a
surface, as skybox shaders do in other engines. The **Sky** component (on the Settings prefab) picks it in
its **Shader** dropdown (the project's sky shaders, Sky Atmosphere first), and **holds that
shader's settings itself** (decision 0006, 2026-10-17): they show right under the Shader in
the Inspector, built from the shader's [Property] lines, and each is a field of the component, so
one scene's Sky can override one setting of the Settings prefab's without touching other scenes.
Switching shader keeps every setting (shared names carry over; the rest wait for switching back).
In files: `"shader" : "<GUID>"` and `"shader.Haze" : 0.8`. A new project's Sky is Sky Atmosphere
at its defaults. (Before decision 0006 the Sky pointed at a material asset; older files are
upgraded as they're read.)

What the Sky component does, whatever the shader (2026-10-15: everything on the component
applies to every sky): **Shader** (draws the sky), **Intensity** (multiplies what the
shader draws), **Sun Through Air** (the Directional Light dims and reddens as it goes through the
sky's air, and goes out below the horizon). The air itself is the shader's business: a shader with
`atmosphere` on its [Shader] line gets the engine's Earth air, made from its settings' **Haze**
(float) and **GroundColor** (color) properties, and the sun goes through the same air; a shader
without it gets none (`input.atmosphere` is black) and the sun goes through a clear day's air.

```hlsl
// [Shader] name "My Sky" model Sky
// [Property] color Top = (0.1, 0.2, 0.6) "Top" hdr

float3 Sky(SkyInput input)
{
    return lerp(input.atmosphere, Top, saturate(input.direction.y));
}
```

`Sky` returns the light coming from `input.direction`, linear, on the atmosphere's scale; the Sky
component's **Intensity** multiplies it after. What it's given (`SkyInput`):

| Field | What it is |
| --- | --- |
| `direction` | world space, unit length, out towards the sky (+Y up) |
| `sunDirection` | towards the sun (the Directional Light); 0 without one |
| `sunColor` | the sun's light as it reaches the ground, through the air: its colour times its intensity; 0 without one or below the horizon |
| `atmosphere` | Earth's sky in this direction for this sun, made from the material's Haze and GroundColor when the shader says `atmosphere` (black otherwise): use it, tint it, or ignore it |
| `time` | seconds, as `SurfaceInput.time`; the sky only moves with it when the [Shader] line says `animated` |
| `pixelAngle` | the angle a pixel covers along this direction, in radians: for `SkyDetail` (below), which keeps what it draws at least this wide. In `Sky`: a texel of the sky's map, about 0.012 |

- The sky is drawn into the environment map (512 x 256), which lights the scene (the real-time
  environment light, the reference's escaping paths, the fog's distant glow) and is what rays
  that leave the scene see. It is drawn again only when something it depends on changes: the
  sun, the Sky's settings, its material. An `animated` shader is drawn every frame; the reference
  path tracer then never settles (it starts over each time the sky changes), so leave `animated`
  off unless the sky moves.
- A Sky shader draws without a sun too (a night sky of stars): the atmosphere is then black.
- The sun's disc isn't the shader's: it is the Directional Light, added wherever the sky is seen.
- Textures: there is no surface, so `SampleTexture` doesn't apply; work out the coordinates and
  read with `SampleTextureLevel(Map, uv, level)` (level 0 the full texture; 1, half as detailed).
- The library has **Sky Atmosphere** (`atmosphere`: Haze, Ground Color and a Tint, and its stars,
  below; copy it to start from Earth's sky) and **Sky Gradient** (three colours and a sun glow: a
  start for stylised skies).
- A material with a Sky shader on a mesh draws as Standard, from its values by name (a Console
  warning; the Inspector says so too). A Sky's material without a Sky shader is ignored (a
  Console warning; the atmosphere).
- File names end `.surface.hlsl` like every shader file (the asset type), sky or not.

### Small things in the sky: `SkyDetail` (stars, a moon)
*(2026-11-26.)* The sky's map is 512 x 256: one texel of it is about 0.7 degrees wide, wider than
the moon. Anything small drawn in `Sky` comes out as a smudge. For those, put `detail` on the
[Shader] line and write a second function:

```hlsl
// [Shader] name "Moon Sky" model Sky atmosphere detail
// [Property] float Haze = 1 range(0, 20) "Haze"
// [Property] color GroundColor = (0.3, 0.3, 0.3) "Ground Color"
// [Property] float MoonSize = 1.5 range(0.2, 10) "Moon Size" "How wide the moon is, in degrees." detail
// [Property] color MoonColor = (0.5, 0.5, 0.45) "Moon Color" hdr detail

float3 Sky(SkyInput input)
{
    return input.atmosphere;
}

float3 SkyDetail(SkyInput input)
{
    const float3 moon = normalize(float3(0.3, 0.6, 0.7));
    const float size = max(radians(MoonSize) * 0.5, input.pixelAngle);
    const float away = acos(saturate(dot(input.direction, moon)));
    return MoonColor * smoothstep(size, size - input.pixelAngle, away);
}
```

`SkyDetail` returns light **added** to the sky along one ray, on the same scale as `Sky`. It is given
the same `SkyInput`, with `atmosphere` the sky's own light in that direction as the map has it
(whatever the shader says on its [Shader] line: fade into it, as the library's stars do).

- **Where it runs**: for each ray that reaches the sky and is looked at: the camera's, and what
  mirrors, glass and still water show. Behind the clouds, which hide it.
- **It never lights the scene.** The sky's light on things comes from the map, and `SkyDetail` isn't in
  it. That is on purpose: small bright points in the sky are what a path tracer turns into noise. A
  moon that should light the ground is a Directional Light (the code guide's day and night example).
- **Not multiplied by the Sky's Intensity**, which scales the map.
- **Keep what you draw at least `input.pixelAngle` wide**, or it flickers as the camera moves: at a
  low rendering resolution a pixel is several times wider than at the window's.
- **`detail` on a [Property] line** (any type) says only `SkyDetail` reads it. Changing such a setting
  doesn't draw the sky's map again, so game code can set one every frame for nothing (the stars'
  rotation). A setting `Sky` reads too must not have it.
- **`input.time` moves here without `animated`**: nothing is drawn again for it. (The reference path
  tracer, which adds frames up, shows a moving detail blurred.)
- **Cost**: its function for each such ray, in the rows whose rays see the sky (Primary rays;
  Layer: shade for reflections). **Tests > No Sky Detail** switches it off to compare. Return early
  when there's nothing to draw, as the library's does with Stars at 0.
- **Compiling**: a Sky shader of your own is compiled into the passes that look at the sky (the
  camera's, the reflections') as well as the sky's own, whether or not it has `detail`; the library's
  compile nothing.

**Sky Atmosphere's stars**: **Stars** (0 to 1; 0, the default, none), **Star Brightness**, **Star
Size**, **Star Twinkle**, **Star Rotation** (degrees about a tilted axis, for game code to turn them
through the night). They show only where the sky behind is darker than they are, so they come out at
dusk and go at dawn by themselves, and fade towards the horizon.

### A sample sky: Black Hole
*(2026-11-26.)* A whole sky to copy into a project, not part of the engine: a black hole with a
glowing disc of gas, its light bent the way gravity bends it (the far side of the disc showing over
the top of the hole, a thin ring at its edge, the stars behind pulled into arcs). It uses both
functions as they're meant to be used:

- **`Sky`**, the map: the colour of space and a soft share of the disc's light (**Disc Light on
  Scene**), so the disc lights the ground and the water from where it hangs. Drawn again only when a
  setting changes.
- **`SkyDetail`**, each ray looked at: the disc sharp, its gas moving, and the stars. The gas and star
  settings are marked `detail`, so changing them never draws the map again.

To use it: save the block below as `BlackHole.surface.hlsl` in your project's `Assets` (the project's
shaders are compiled then, the camera's passes among them: "How shaders are compiled and shipped"),
pick **Black Hole** as the Sky's Shader, and turn the Directional Light off or very dim, so the
disc is the light. It has no ground of its own and no air: a sky for a night, or for somewhere that
isn't Earth.

Cost: where a ray passes near the hole, `SkyDetail` follows its bent path in up to 300 short steps;
everywhere else it is a few lines. So it costs by how much of the picture the hole and its disc fill,
in the Primary rays row (and Layer: shade where a mirror or water shows it). Not measured here: put
it in view and compare with **Tests > No Sky Detail** on.

```hlsl
// Black Hole: a black hole hanging in the sky, with a glowing disc of gas around it, bent by its
// gravity the way light really bends near one: the far side of the disc shows over the top and under
// the bottom of the hole, a thin ring of light hugs its edge, and the stars behind it are pulled into
// arcs. The disc's side turning towards you is brighter and bluer than the side turning away.
//
// How it's drawn: each ray is followed past the hole, bending a little at each step, until it falls
// in (black), crosses the disc (its light) or gets away (the stars it ends up pointing at).
//   - Sky: the sky's map, which lights the scene: the disc's light, soft (Disc Light on Scene of it),
//     and the space colour. The disc lights the ground from where it is in the sky.
//   - SkyDetail: per camera, mirror and water ray: the disc sharp, with its moving gas, and the
//     stars. Never lights the scene.
// Turn the Directional Light off (or very dim) for a sky with no sun; the disc is then the light.
// Cost: SkyDetail follows the bent ray (up to 300 short steps) only for pixels near the hole; the
// rest of the sky is a few lines (Primary rays row; Layer: shade in mirrors).
//
// [Shader] name "Black Hole" model Sky detail
// [Section] "Hole"
// [Property] float HoleSize = 10 range(1, 60) "Hole Size" "How wide the black middle looks, in degrees. The disc around it is several times wider."
// [Property] float HoleAzimuth = 0 range(-180, 180) "Direction" "Which way round the horizon the hole is, in degrees from +Z towards +X."
// [Property] float HoleElevation = 20 range(-80, 80) "Height" "How high above the horizon the hole is, in degrees."
// [Section] "Disc"
// [Property] float DiscInner = 3 range(1.5, 10) "Inner Edge" "Where the disc starts, in the hole's own size (3: where gas can still orbit; less is unphysical but allowed)."
// [Property] float DiscOuter = 12 range(4, 40) "Outer Edge" "Where the disc ends, in the hole's own size."
// [Property] float DiscTilt = 8 range(-90, 90) "Tilt" "How far the disc is tipped towards you from edge-on, in degrees. Small values give the arc of the far side over the top."
// [Property] float DiscRoll = 12 range(-180, 180) "Roll" "Turns the disc about the line to the hole, in degrees."
// [Property] float DiscBrightness = 4 range(0, 1000) "Brightness" "How bright the disc's brightest part is, on the sky's scale."
// [Property] float DiscTemperature = 6000 range(1700, 25000) "Temperature" "The colour of the disc's hottest part, in Kelvin. Further out is cooler and redder."
// [Property] float DiscOpacity = 0.9 range(0, 1) "Opacity" "How much the disc hides what's behind it (the hole, the far side's light)."
// [Property] float Doppler = 0.6 range(0, 1) "Doppler" "How much brighter and bluer the side coming towards you is: 1 as it really is, 0 even all round."
// [Property] float SpinDirection = 1 range(-1, 1) "Spin" "Which way the disc turns: 1 one way, -1 the other (which side is bright)."
// [Property] float DiscLight = 0 range(0, 1) "Disc Light on Scene" "How much of the disc's light is in the sky's map, which lights the scene: soft, a glow round the sharp disc. The rest is drawn sharp, per pixel, and lights nothing."
// [Section] "Gas"
// [Property] float Turbulence = 0.7 range(0, 1) "Turbulence" "How streaky and patchy the gas is: 0 smooth." detail
// [Property] float GasScale = 1.2 range(0.1, 8) "Gas Detail" "How fine the gas's streaks are." detail
// [Property] float GasSpeed = 1 range(0, 10) "Gas Speed" "How fast the gas orbits (the inside faster than the outside, as in a real disc)." detail
// [Section] "Space"
// [Property] color SpaceColor = (0.0004, 0.0005, 0.0009) "Space Color" "The faint light of empty space, in the sky's map: what lights the scene's shadows." hdr
// [Property] float Stars = 0.6 range(0, 1) "Stars" "How many stars: 0 none. Bent round the hole like everything else; they light nothing." detail
// [Property] float StarBrightness = 0.05 range(0, 5) "Star Brightness" "How bright the brightest are." detail
// [Property] float StarSize = 1 range(0.5, 4) "Star Size" "How big they're drawn (never under a pixel)." detail

// Everything below is in the hole's own size (its edge, where nothing gets out, at 1), with the hole
// at the origin. The camera is far enough away for the black middle to look HoleSize degrees wide.

struct BHFrame
{
    float3 toHole;      // from the viewer to the hole, unit length
    float3 normal;      // the disc's, unit length
    float distance;     // the viewer's distance from the hole
};

BHFrame BHMakeFrame()
{
    BHFrame f;
    const float az = radians(HoleAzimuth);
    const float el = radians(HoleElevation);
    f.toHole = float3(cos(el) * sin(az), sin(el), cos(el) * cos(az));
    // Up across the line to the hole, then turned by Roll; edge-on its normal is that up.
    const float3 up = normalize(float3(0.0, 1.0, 0.0) - f.toHole * f.toHole.y);
    const float3 side = cross(up, f.toHole);
    const float roll = radians(DiscRoll);
    const float3 rolledUp = up * cos(roll) + side * sin(roll);
    // Tipped towards the viewer (who is at -toHole from it), so its top is seen.
    const float tilt = radians(DiscTilt);
    f.normal = normalize(rolledUp * cos(tilt) - f.toHole * sin(tilt));
    // The black middle's edge: rays passing closer than 2.6 (the photon sphere's) fall in.
    f.distance = 2.598 / sin(radians(HoleSize) * 0.5);
    return f;
}

// Turns unit `v` towards unit `towards` by `angle` radians.
float3 BHTurn(float3 v, float3 towards, float angle)
{
    const float3 across = towards - v * dot(towards, v);
    const float len = length(across);
    return len > 1e-6 ? v * cos(angle) + (across / len) * sin(angle) : v;
}

// How a ray that never comes near the disc is bent: by (1 + cos) / b towards the hole, b how close it
// passes (weak gravity, far from the hole; exact enough there and seamless with the followed rays).
float3 BHFarBend(float3 dir, BHFrame f)
{
    const float c = dot(dir, f.toHole);
    const float b = f.distance * sqrt(max(1.0 - c * c, 1e-8));
    return BHTurn(dir, f.toHole, min((1.0 + c) / b, 1.5));
}

// Whether the ray must be followed: it heads towards the hole and passes close enough to cross the disc.
bool BHNear(float3 dir, BHFrame f)
{
    const float c = dot(dir, f.toHole);
    const float b = f.distance * sqrt(max(1.0 - c * c, 0.0));
    return c > 0.0 && b < DiscOuter * 1.2 + 2.0;
}

// The gas at a point of the disc: 0.4 to about 1.6, streaks along its orbit. Two copies turning, faded
// in and out in turn, so the inside's faster orbit shears it into streaks without ever winding up.
float BHGas(float3 p, float r, BHFrame f, float time, float footprint)
{
    const float3 u = normalize(cross(f.normal, f.toHole + float3(1e-4, 0.0, 0.0)));
    const float3 w = cross(f.normal, u);
    const float2 q = float2(dot(p, u), dot(p, w));
    const float speed = sqrt(0.5 / max(r - 1.0, 0.1)) / r;     // its orbit's angle per unit of time
    const float period = 40.0;
    const float t = time * GasSpeed * 0.4;
    float gas = 0.0;
    [unroll] for (int k = 0; k < 2; ++k)
    {
        const float phase = frac(t / period + 0.5 * k);
        const float weight = 1.0 - abs(phase * 2.0 - 1.0);
        const float angle = -SpinDirection * speed * (phase * period + 30.0);   // (30: already streaky at the start)
        const float2 turned = float2(q.x * cos(angle) - q.y * sin(angle), q.x * sin(angle) + q.y * cos(angle));
        const float2 at = turned * GasScale * 0.6 + float2(37.0, 11.0) * k + floor(t / period + 0.5 * k) * 7.3;
        gas += weight * FractalNoise(at, 5, footprint * GasScale * 0.6);
    }
    // Rings too: brighter and darker bands with distance from the middle.
    const float rings = ValueNoise(float2(r * 2.3 * GasScale, 3.7));
    return lerp(1.0, saturate(gas * 1.6 - 0.25) * 1.3 + 0.2 * rings + 0.1, Turbulence);
}

// The disc's light where the ray crosses it at `p` (radius r), the ray going along `v` (away from the
// viewer: the light comes back along -v).
float3 BHDiscLight(float3 p, float r, float3 v, BHFrame f, bool gas, float time, float footprint, out float alpha)
{
    // How brightly it glows at r (a thin disc's: peak a little out from the inner edge), and so its
    // temperature, the fourth root of that.
    const float x = r / DiscInner;
    const float flux = max(pow(x, -3.0) * (1.0 - rsqrt(x)), 0.0) / 0.05667;
    const float edges = smoothstep(DiscInner, DiscInner * 1.05, r) * (1.0 - smoothstep(DiscOuter * 0.6, DiscOuter, r));
    // Moving round at its orbit's speed (half light's at the inner edge of 3): the light from the
    // side coming towards the viewer is shifted bluer and brighter; and redder climbing out of the
    // hole's gravity.
    const float beta = min(sqrt(0.5 / max(r - 1.0, 0.05)), 0.95);
    const float3 orbit = SpinDirection * normalize(cross(f.normal, p)) * beta;
    const float3 vHat = normalize(v);
    const float gamma = rsqrt(1.0 - beta * beta);
    const float shift = sqrt(max(1.0 - 1.0 / r, 0.01)) / (gamma * (1.0 + dot(orbit, vHat)));
    const float g = exp(Doppler * log(max(shift, 0.01)));
    const float kelvin = DiscTemperature * pow(max(flux, 1e-4), 0.25) * g;
    const float g2 = g * g;
    float brightness = DiscBrightness * flux * g2 * g2 * edges;
    alpha = DiscOpacity * edges;
    if (gas)
    {
        const float n = BHGas(p, r, f, time, footprint);
        brightness *= n;
        alpha = saturate(alpha * (0.5 + 0.5 * n));
    }
    return TemperatureColour(clamp(kelvin, 1700.0, 25000.0)) * brightness;
}

struct BHTrace
{
    float3 disc;        // the disc's light along the ray (in front of whatever's behind)
    float through;      // how much of what's behind shows through the disc
    float3 outDir;      // where it points once it gets away (for the stars)
    bool escaped;       // false: it fell into the hole
};

// Follows a ray from the viewer past the hole. The path is a light ray's near a (non-spinning) black
// hole: x'' = -1.5 h^2 x / r^5, h how close it would pass without gravity, stepped in short steps (the
// shorter the nearer the hole, so it can circle it: the thin ring at its edge is light that did).
BHTrace BHFollow(float3 dir, BHFrame f, bool gas, float time, float footprint)
{
    BHTrace result;
    result.disc = 0.0;
    result.through = 1.0;
    result.outDir = dir;
    result.escaped = false;
    float3 x = -f.toHole * f.distance;
    float3 v = dir;
    const float3 m = cross(x, v);
    const float h2 = dot(m, m);
    float r = f.distance;
    float3 a = -1.5 * h2 * x / (r * r * r * r * r);
    [loop] for (int i = 0; i < 300; ++i)
    {
        const float dt = clamp(0.05 * r, 0.01, 2.0);
        const float3 xn = x + v * dt + 0.5 * a * (dt * dt);
        const float rn = length(xn);
        const float3 an = -1.5 * h2 * xn / (rn * rn * rn * rn * rn);
        const float3 vn = v + 0.5 * (a + an) * dt;
        // Through the disc's plane between the two points?
        const float s0 = dot(x, f.normal);
        const float s1 = dot(xn, f.normal);
        if (s0 * s1 < 0.0)
        {
            const float3 p = lerp(x, xn, s0 / (s0 - s1));
            const float rp = length(p);
            if (rp > DiscInner && rp < DiscOuter)
            {
                float alpha;
                const float3 light = BHDiscLight(p, rp, v, f, gas, time, footprint * (1.0 + 0.1 * rp), alpha);
                result.disc += result.through * light;
                result.through *= 1.0 - alpha;
                if (result.through < 0.01)
                    return result;
            }
        }
        x = xn;
        v = vn;
        a = an;
        r = rn;
        if (r < 1.0)
            return result;                              // in: nothing more comes from this way
        if (r > f.distance * 2.0 && dot(x, v) > 0.0)
        {
            // Away: the little bending still to come, as BHFarBend's, so the two meet without a seam.
            const float3 vHat = normalize(v);
            const float c = dot(vHat, -normalize(x));
            result.outDir = BHTurn(vHat, -normalize(x), (1.0 + c) / sqrt(h2));
            result.escaped = true;
            return result;
        }
    }
    return result;                                      // circled too long: as good as fallen in
}

// The stars, along `dir` (bent already): squares on a cube round the viewer, a star or not in each.
float3 BHStars(float3 dir, float pixelAngle)
{
    if (Stars <= 0.0 || StarBrightness <= 0.0)
        return 0.0;
    const float3 a = abs(dir);
    float2 uv;
    int face;
    if (a.x >= a.y && a.x >= a.z)
    {
        uv = dir.yz / a.x;
        face = dir.x > 0.0 ? 0 : 1;
    }
    else if (a.y >= a.z)
    {
        uv = dir.xz / a.y;
        face = dir.y > 0.0 ? 2 : 3;
    }
    else
    {
        uv = dir.xy / a.z;
        face = dir.z > 0.0 ? 4 : 5;
    }
    const float squares = 48.0;
    const int2 cell = int2(floor((uv * 0.5 + 0.5) * squares));
    const int2 key = cell + int2(face * 977, face * 131);
    const float2 chance = NoiseHash22(key);
    if (chance.x >= Stars * 0.6)
        return 0.0;
    const float2 place = 0.3 + 0.4 * NoiseHash22(key + int2(5791, 3203));
    const float2 starUv = ((float2(cell) + place) / squares) * 2.0 - 1.0;
    const float3 toStar = face < 2 ? float3(dir.x > 0.0 ? 1.0 : -1.0, starUv.x, starUv.y)
        : face < 4 ? float3(starUv.x, dir.y > 0.0 ? 1.0 : -1.0, starUv.y)
                   : float3(starUv.x, starUv.y, dir.z > 0.0 ? 1.0 : -1.0);
    const float away = length(dir - normalize(toStar));
    const float size = 0.0007 * StarSize;
    const float drawn = min(max(size, 0.75 * pixelAngle), 0.003);
    const float near = saturate(1.0 - (away * away) / (4.0 * drawn * drawn));
    if (near <= 0.0)
        return 0.0;
    const float bright = 0.06 + 0.94 * pow(chance.y, 6.0);
    const float warmth = NoiseHash21(key + int2(211, 7919));
    const float3 colour = lerp(float3(0.75, 0.85, 1.0), float3(1.0, 0.88, 0.72), warmth);
    return colour * (StarBrightness * bright * near * near * near * (size / drawn));
}

// One direction of the map, unblurred.
float3 BHMapPoint(float3 dir, BHFrame f)
{
    if (!BHNear(dir, f))
        return SpaceColor;
    const BHTrace t = BHFollow(dir, f, false, 0.0, 0.0);
    return SpaceColor * (t.escaped ? t.through : 0.0) + t.disc * DiscLight;
}

// The sky's map (lights the scene): space, darkened where the hole and disc hide it, and the soft
// share of the disc's light (its gas smoothed out: the map is too coarse for it, and this way the map
// needn't be drawn again as the gas moves). Each texel is the average of 16 directions over about three
// texels: a texel is 0.7 degrees, and the hole's sharp edges drawn at that size come out as steps
// round the sharp per-pixel disc. Blurred, they're a soft glow instead. (Only near the hole, and only
// when a setting changes: the map isn't drawn every frame.)
float3 Sky(SkyInput input)
{
    const BHFrame f = BHMakeFrame();
    const float3 d = input.direction;
    const float reach = asin(min((DiscOuter * 1.2 + 2.0) / f.distance, 1.0)) + 3.0 * input.pixelAngle;
    if (acos(clamp(dot(d, f.toHole), -1.0, 1.0)) > reach)
        return SpaceColor;
    const float3 across = normalize(abs(d.y) < 0.99 ? cross(d, float3(0.0, 1.0, 0.0)) : cross(d, float3(1.0, 0.0, 0.0)));
    const float3 across2 = cross(d, across);
    const float radius = 1.5 * input.pixelAngle;
    float3 sum = 0.0;
    [loop] for (int i = 0; i < 16; ++i)
    {
        const float r = radius * sqrt((i + 0.5) / 16.0);
        const float a = i * 2.39996;                    // the golden angle: evenly spread
        sum += BHMapPoint(normalize(d + (across * cos(a) + across2 * sin(a)) * r), f);
    }
    return sum / 16.0;
}

// Per ray looked at: the rest of the disc's light, sharp and with its gas, and the stars.
float3 SkyDetail(SkyInput input)
{
    const BHFrame f = BHMakeFrame();
    if (!BHNear(input.direction, f))
        return BHStars(BHFarBend(input.direction, f), input.pixelAngle);
    // How wide a pixel is on the disc: its angle times how far the disc is.
    const BHTrace t = BHFollow(input.direction, f, true, input.time, input.pixelAngle * f.distance);
    float3 light = t.disc * (1.0 - DiscLight);
    // Stars, but not right by the hole's edge: bent there into a ring they'd be blown up into blobs.
    const float c = dot(input.direction, f.toHole);
    const float passes = f.distance * sqrt(max(1.0 - c * c, 0.0));
    if (t.escaped)
        light += BHStars(t.outDir, input.pixelAngle) * t.through * smoothstep(3.5, 6.0, passes);
    return light;
}
```

## Clouds shaders (`model Clouds`)
*(Lights and sky K4a, 2026-10-21.)* A shader on the **Clouds** model shapes a layer of clouds high
over the scene. The **Clouds** component (on the Settings prefab, right below the Sky) picks it in
its **Shader** dropdown (Clouds first: the volumetric one, its own since 2026-10-24; a new
project's starts on it too) and holds its settings itself, as the Sky does
(decision 0006: `"shader" : "<GUID>"` and `"shader.Coverage" : 0.6` in files, each setting
overridable per scene). The shader only says **where the cloud is and how thick**; the engine does
everything else the same way for every clouds shader:
- **Lights it**: the sun's light through the layer (a few steps towards the sun, so thick clouds
  have dark bellies and bright edges, and a silver lining with the sun behind), several orders of
  scattering added up, and the sky's light from above and the horizon. The sun's colour is the
  Directional Light's after the air (orange at sunset).
- **Shows it**: in the sky's light (the environment map, so clouds light the scene and an overcast
  layer greys it), and seen directly, in mirrors and in still water, drawn per pixel over the sky
  without them, sharp. Far off it fades into the sky behind, gone at about 120 km; the layer curves
  down with the planet, so it meets the horizon instead of running on forever.
- **Shadows** (0, none, by default since 2026-11-10; 1 as thick as the clouds): every ray towards the sun is dimmed by the cloud where it crosses the layer, so the
  clouds' shadows fall on everything the sun lights (the fog included) and drift with them; the
  sun's disc and the Fog's Sun Glow dim behind them.

```hlsl
// [Shader] name "My Clouds" model Clouds animated
// [Property] float Coverage = 0.5 range(0, 1) "Coverage"

void Clouds(CloudInput input, inout CloudOutput o)
{
    const float2 p = input.position / 2000.0 + float2(input.time * 0.004, 0.0);   // 2 km clouds, drifting
    o.density = saturate((FractalLumps(p, 5, input.footprint / 2000.0) - (1.0 - Coverage)) * 4.0);
}
```

What it's given (`CloudInput`) and what it sets (`CloudOutput`):

| Field | What it is |
| --- | --- |
| `input.position` | metres on the layer: x along the world's x, y along the world's z |
| `input.time` | seconds, as `SurfaceInput.time`; the clouds only move with it when the [Shader] line says `animated` |
| `input.footprint` | metres a pixel covers there (wider towards the horizon): detail finer than about two of these only shimmers, so leave it out (the noise helpers below take it, in the noise's own units); 0 keeps everything |
| `input.shadow` | true when asked for the sun's way through the cloud (its shadow, its light): fine detail can be skipped there, the shapes kept |
| `o.density` | 0 clear sky; 1 a cloud you can't see through; more is thicker still (darker underneath, darker shadows). Starts at 0 |
| `o.color` | what the cloud does to light: 1 white (the default), less tints and darkens it |

- The Clouds component's own settings, whatever the shader: **Altitude** (metres above y = 0;
  2,000 by default), **Thickness** (only for volumetric shaders, below: how deep their slab is;
  2,500 m by default), **Shadows** (0 to 1: how much of the sun the shadows take) and **Enabled**.
- A clouds shader's properties must fit in 62 numbers (a colour three, everything else one): its
  values live in the engine's own block, which every pass reads.
- **Cost**: the shader runs once per pixel of sky seen directly (plus four more steps towards the
  sun), once per point of the 512 x 256 sky map, and once per texel of the **shadow map** (512 x
  512 over 12 km of the layer round the camera, drawn each frame while the clouds move), which every
  ray towards the sun reads instead of running the shader (past about 5 km from the camera the
  shadows fade out). Keep it to noise and a little arithmetic. While the clouds move, the sky map's
  clouds are drawn again four times a second (not the sky behind them; the clouds seen directly and
  the shadows move every frame); the Stats show it as **Sky and clouds**. Still clouds (an
  `animated` shader whose `motion` properties are 0, as Clouds Simple at Wind Speed 0) are drawn only
  when something changes,
  and the reference path tracer then starts over each frame (it freezes time while it gathers, so
  this only happens while the editor's time runs).
- A material with a Clouds shader on a mesh draws as Standard (a Console warning), as with Sky shaders.

### Volumetric clouds (`volumetric`)
*(Lights and sky K4b, 2026-10-23; decision 0016.)* With `volumetric` on its [Shader] line, a Clouds
shader's clouds fill a **slab** of sky instead of a flat layer: from the Clouds component's
**Altitude** up through its **Thickness** (2,500 m by default), curving down with the planet as the
layer does. The shader is asked for the density at points inside it, and two more fields tell it
where:

| Field | What it is |
| --- | --- |
| `input.height` | metres above the clouds' Altitude, 0 to `input.thickness`: where up the slab the point is |
| `input.thickness` | the slab's depth (the Clouds component's Thickness) |
| `o.density` | how much cloud there is: 1 is the inside of a cumulus (light goes about 20 m between droplets; a kilometre of it is opaque), more is denser (at most 4 counts) |

- **A high flat layer** (K4b-4: the Clouds shader's Cirrus). Asked with `input.height` -3, a
  volumetric shader may answer with an altitude (`o.density`: metres above y = 0; 0 for none, the
  default): the engine then asks, with `input.height` -2, how much cloud there is at points of a flat
  layer there (`o.density` as a Clouds Simple shader's: 1 hides most of the sky behind), and draws
  it behind the slab's clouds, in both renderers (thin, lit by the sun mostly forward and by the
  sky; it casts no shadow). Placed at least half a kilometre above the slab's top.
- **The column query.** The engine also asks, with `input.height` -1: "what is the most cloud
  anywhere in the slab over here, within `input.footprint` metres?" Answer with an upper bound
  (0 for clear sky): the engine strides over clear sky where it's 0 and tests closely only where
  cloud can be. Too low a bound is wrong (light goes through cloud there); too high is only slower;
  `o.density = 4` is always right. The library's Clouds answers from its weather pattern alone,
  before any 3D noise.
- **The cover map (`covermap`).** *(2026-10-24.)* With `covermap` on its [Shader] line as well, the
  engine also asks, with `input.height` -4: "how much of each of your layers is over here?" Answer
  with up to four layers' 2D cover, 0 to 1: the first in `o.density`, the others in `o.color`'s
  red, green and blue (the library's Clouds: Cumulus, Stratocumulus, Stratus, Wisps). The engine
  keeps the answers in a texture over a square about 140 km across round the camera (2048 texels
  across, about 68 m each), made a few rows a frame and again when the settings change, the camera
  has moved 5 km, or a minute of the clouds' time has passed. While the clouds are marched, the
  shader reads it instead of working its cover out at every step, with these (from
  `surface/CloudNoise.hlsli`):
  - `bool CloudCoverReady()`: whether the map is there. Right after an edit there is none for a few
    frames; work the cover out as without it then.
  - `float4 CloudCoverRead(float2 position)`: the four layers' cover at a world position (x, z,
    metres) as the map has it; 0 outside it.
  - `float CloudCoverTime()`: the clouds' time (`input.time`) it was made for. A layer drifting
    with the wind reads it where its clouds were then: `position` moved back along the wind by its
    speed times `input.time - CloudCoverTime()`.

  Most of the real-time march is spent in empty sky between clouds, and each of those steps used
  to work the pattern out from noise; a read of the map is several times cheaper. Detail of the 2D
  pattern finer than a texel is softened (the 3D noise brings the clouds' fine edges). Answer -4
  from the same function you use for the cover, so the map matches what the shader would work out.
- **How they're drawn.** The **reference path tracer** traces light through them for real
  (stopping in them by chance, scattering by water droplets' phase function hundreds or thousands
  of times inside a thick cloud, the sun dimmed through them): the truth. The **real-time passes**
  read a **cloud panorama** (K4b-2): the clouds as the camera sees them in every direction above the
  horizon (2048 x 1024 texels, about a tenth of a degree each, finer towards the horizon), marched
  through the slab with their light: the sun's through the cloud towards each point, scattered by
  the droplets' phase function, plus weaker, wider copies standing in for light scattered again and
  again (fitted to light traced from the sun through single clouds and through slabs of cloud: a
  lone cloud's sunlit side within about 1.1 to 2.3 times of it and its shaded side about as much
  darker as it should be, so shaded sides are lit mostly by the blue sky; a deck's belly darker
  than it should be, about 0.25 to 0.5 times), plus the sky's, plus the ground's from below (a
  tenth of the sun's and sky's light on the ground, `CLOUD_GROUND_ALBEDO`: what keeps a big cloud's
  base grey rather than black), dimmed where the cloud is thin (the crevices between its lumps
  and its edges: `CLOUD_THIN_DARKENING`, so the lumps stand out in light and shade); worked
  out afresh every other step, and kept once a cloud is mostly opaque (it changes little from step
  to step, and what's behind a thick cloud adds little). Inside cloud the march takes finer steps,
  and finer still on near clouds (at most 0.3% of the distance: 6 m at 2 km), and its long steps
  through clear sky are shorter near by too (at most 2% of the distance: 40 m at 2 km, the full
  200 m from 10 km on), so a near cloud's edges and thin wisps don't turn grainy. One texel in 64 is marched each frame, so the whole sky is redrawn
  about once a second, blended with what it had (after a change, new clouds fill in over that
  second); still clouds stop being marched once settled. Their
  **shadows** come from a map of how much cloud the sun's light crosses through the whole slab.
- **Clouds fade with distance:** thinner farther from the camera across the ground, gone by 60 km
  (both renderers), as far-off clouds disappear into the haze.
- **Limits:** the panorama is the sky as seen from near the ground: a camera inside or above the
  clouds, or mountains reaching into them, isn't drawn right yet (a later step marches per pixel).
  Clouds seen directly are a little softer than the screen's pixels (a texel is about three pixels
  at 1080p); a reflection sees the same clouds as the camera.
- **Cost:** see the Stats panel's **Sky and Clouds** rows (`panorama`, `shadows`, `cover map`);
  switching the Clouds component's Shader to Clouds Simple draws the same clouds flat (since
  2026-10-26; the measurement Volumetric Clouds as a Flat Layer is gone), Clouds Without the Cover Map has the shader work its cover out at every step, and Clouds
  Without Fine Near Steps steps near the camera as coarsely as far off, to compare.
- `volumetric` and `covermap` are only for model Clouds; since 2026-10-26 `covermap` works for a
  flat shader too (Clouds Simple has it: its sky picture and shadows read its placement from the
  map instead of working it out at every look-up).
- **Where a volumetric shader runs:** only in the sky pass (the panorama, the shadow map, the cover
  map) and the reference path tracer. The real-time passes read what the sky pass draws, so a
  change to a volumetric shader doesn't make them compile again at the editor's start; beyond the
  shadow map's edge, the clouds' shadow comes from the cover map (no shadow there without one).

## Particles shaders (`model Particles`)
*(Particles P1, 2026-10-30.)* A shader on the **Particles** model says how each particle of a
**Particle Emitter** looks over its life; the emitter's own fields say how many there are and how
they move (`docs/editor.md`, "Particles"). The emitter picks it in its **Shader** dropdown
(**Particles Sharp** is its own) and holds its settings, as the Water does (decision 0006). The
function runs once per living particle per frame, in the particles' simulation pass:

```hlsl
// [Shader] name "My Glow" model Particles
// [Property] color Tint = (0.3, 0.8, 1) "Tint"
// [Property] float Brightness = 10 range(0, 1000) "Brightness"
// [Preset] "Fireflies" Brightness=30 Emitter.rate=5 Emitter.lifetime=6 Emitter.speed=0.2 Emitter.turbulence=1

void Particle(ParticleInput input, inout ParticleOutput o)
{
    o.color = Tint * Brightness;
    o.opacity = sin(input.life * 3.14159);   // in and out over its life
    o.size = 0.03;
}
```

| Field | What it is |
| --- | --- |
| `input.age` | seconds since it was born |
| `input.life` | how far through its life: 0 at birth, 1 as it dies |
| `input.lifetime` | seconds it lives (the emitter's Lifetime, less its share of Lifetime Variety) |
| `input.random` | four numbers from 0 to 1 of its own, the same every frame (sizes, colours, flicker that differ per particle) |
| `input.position`, `input.velocity` | where it is and how it moves (world space; metres, metres a second) |
| `input.time` | seconds, as `SurfaceInput.time` |
| `o.color` | the light it gives off, on the same scale as an emissive material's emission (1 a white wall in shade; 20 a spark that blooms). Starts white (1) |
| `o.opacity` | 0 to 1, times its glow (it adds light; covering what's behind it comes with lit particles, P2). Starts at 1 |
| `o.size` | metres across. Starts at 0.1 |
| `o.stretch` | seconds of its movement it's drawn out along, as a streak (0: round). Starts at 0 |
| `o.softness` | 0 a hard-edged disc, 1 a soft blob fading from its middle. Starts at 1 |
| `o.albedo` | the colour it takes from the light around it (P2a): the light the fog's grid holds where it is (sun, sky, lamps, with their shadows), scattered towards the camera as the fog's is. Starts at 0 (it only glows). **The property that sets it must be marked `lit`** (below) |
| `o.forward` | how that light is sent on: 0 evenly, towards 1 mostly onwards (it shines looking towards the light through it). Starts at 0 |
| `o.cover` | 0 to 1: how much it hides what's behind it (0 only adds light, as fire; 1 hides it as far as it's there). Starts at 0 |
| `o.density` | soft shaders only (`soft`, below): how thick it is at its middle, extinction per metre. Starts at 0 |
| `o.spin` | solid shaders only (`solid`, below): degrees a second it turns, about an axis of its own. Starts at 0 |
| `o.bounce` | solid shaders only: 0 to 1, how much of its speed into a surface it keeps, bouncing off. Starts at 0.3 |
| `o.friction` | solid shaders only: 0 to 1, how much of its speed along a surface it loses as it hits it. Starts at 0.4 |
| `o.flipbook` | sharp shaders only (P5): a texture property (its picture: `o.flipbook = Flipbook;`), a sheet of frames; its colour times the particle's, its alpha the shape instead of the round one. Starts with none (`HasTexture` false: the round shape) |
| `o.columns`, `o.rows` | the sheet's frames across and down (1 to 256), played left to right, then top to bottom. Start at 1 |
| `o.frame` | the frame shown, counting from 0, round again past the last; between two whole frames the two are blended. Starts at 0 |
| `o.rotation` | degrees the picture is turned. Starts at 0 |
| `o.reflected` | sharp particles (P6): 1 seen in mirrors and through glass and water too, 0 only directly (Particles Sharp's Reflected). Starts at 1 |

- **Drawn over the finished image** (after the denoiser, before the post effects): camera-facing
  quads whose light is added to the image and which hide what's behind as far as they cover it,
  hidden behind surfaces and fading as they near one, dimmed by the fog and smoke in front of them.
  Glowing ones light the scene through their emitter's Lights (P2b); they cast no shadows.
- **In mirrors and through glass and water** (P6): while `o.reflected` is 1, each also has a box in
  a ray-tracing structure of its own, which only the rays leaving a mirror (or a mirror-smooth
  surface) or going through glass and water test: each it passes adds its glow, and a lit one its
  colour times the sun and the sky (without shadows), as a round spot facing the ray, drawn out
  along its movement. Behind the first mirror, glass or water it's drawn by those rays only (bent as
  they bend), not on screen. Not seen by bounce light or shadow rays.
- **In the Reference renderer** (P5d): standing still (no time passes there), traced where real time
  shows them (from the camera; the reflected ones in mirrors and through glass and water): `o.color`
  added, `o.cover` dimming what's behind, and a lit one's `o.albedo` lit for real (the sun and the
  lights with shadow rays, bounce light), scattering by `o.forward`. A `soft` shader's smoke there is
  a medium the paths go through (its volume as real time fills it): `o.density` its thickness,
  `o.albedo` its colour.
- **`lit`**: a colour or number property marked `lit` (Particles Sharp's Lit Color) says, without
  running the shader, whether its particles take the scene's light: only while every `lit` property
  is above zero does the fog's grid light the cells they're in (with no Fog in the scene, it runs for
  them alone). A shader that sets `o.albedo` from a property not marked `lit` gets the light only
  where the fog already lights the grid. Their light is the fog grid's (its cells about 8 pixels
  across: soft, no sharp shadow edges on a particle); past its reach (the Fog's Max Distance, or 150 m
  without fog), the sun and the sky's average without shadows.
- **`soft`** on the [Shader] line (P3; Particles Soft): its particles aren't drawn but added to the
  fog's grid as soft balls of smoke, `o.density` thick at their middle and thinning to nothing at
  `o.size` / 2, `o.albedo` their colour; `o.color`, `o.cover`, `o.stretch` and `o.softness` are
  ignored. The fog's passes light them (the light the fog holds, each sample dimmed by the smoke
  between it and the light, so smoke shadows itself and the fog) and draw them with the fog, with or
  without a Fog in the scene. The smoke lives in a volume of its own round where the smoke's
  emitters' particles can get (96 cells a side, about 20 MB once for all the smoke, each axis's cells
  sized on their own), drawn per pixel, its light from the fog's coarser grid; it shadows surfaces too (the light's rays to them look into its volume).
- **`solid`** on the [Shader] line (P4; Particles Solid): each particle is a copy of the emitter's
  **Prefab**'s first mesh, with its materials, placed in the scene for real: lit, shadowed and seen in
  mirrors and through glass and water as any object, and in the Reference renderer. `o.size` is the
  mesh's scale (1: as modelled; 0 hides it), `o.spin` how fast it turns; `o.color`, `o.albedo`,
  `o.cover`, `o.density`, `o.stretch` and `o.softness` are ignored. Up to 512 alive at once per
  emitter. They collide with what's solid in the scene (P4b; not glass, water or cut-out leaves, nor
  each other): a ray along each step, against the scene as last frame had it, stopping a piece about
  its mesh's size short and bouncing it off (`o.bounce`, `o.friction`); slow enough on ground facing
  up, it settles there and stops costing rays. Moving objects don't push them, and they don't push
  anything.
- The shader can read the engine's block (`SurfaceTime()`, `WindAt`) and the noise helpers. Its
  properties are numbers, colours, switches and textures (P5: a flipbook, `o.flipbook`, sampled where
  the particle is drawn; a texture isn't part of a preset). A flipbook shows on screen and in mirrors,
  glass and water (facing the reflected ray, upright, turned and stretched as on screen).
- A NaN or infinite colour or size isn't drawn (rather than a black or white square).
- A material with a Particles shader on a mesh draws as Standard, as with Sky shaders.
- **Cost**: the function runs once per living particle a frame (thousands, not millions): keep it to
  a little arithmetic. The Stats show **Particles (simulate)** (moving them and running this) and
  **Particles (draw)** (mostly the pixels the sprites cover: large overlapping ones cost the most).

## Decal shaders (`model Decal`)

A decal isn't a surface of its own: it is a look put over the surfaces inside a **Decal**
component's box (Hierarchy > Create > Decal; the editor's guide has the component). Its shader
has the same `Surface` function as a surface's, with `model Decal` on its [Shader] line, and a
material on it goes in the Decal's Material.

```hlsl
// [Shader] name "Stain" model Decal
// [Property] color Color = (0.1, 0.08, 0.06) "Color"
// [Property] texture Mask "Mask" white

void Surface(SurfaceInput input, inout SurfaceOutput o)
{
    o.baseColor = Color;
    o.opacity = SampleTexture(Mask, input).a;
}
```

It runs at each point of a surface that is inside the box. **`o` comes in as the surface there, as
it is so far** (its colour, roughness, normal and the rest, with any decals under this one): what
your function changes is blended over the surface by `o.opacity`, and what it leaves alone stays
the surface's. So a decal that only sets `o.roughness` is a wet patch on whatever is under it, and
`lerp(o.baseColor, Color, 0.5)` tints the surface's own colour.
- `input.uv` runs 0 to 1 across the box: u along its width, v down its height. Textures read with
  `SampleTexture` are filtered for it as on a mesh.
- `input.position`, `input.normal` and `input.geometryNormal` are the surface's own there (a
  procedural decal can use the world position); `input.time` as ever.
- `o.opacity` is how much of the decal there is at the point, 0 to 1 (1 if you don't set it); the
  Decal's own Opacity multiplies it.
- `o.baseColor`, `o.metallic`, `o.roughness`, `o.specular`, `o.normal` and `o.emission` are blended
  over the surface's by that amount. Set `o.metallic = 0.0` with a colour of your own (a stain on
  metal is not metal). The other outputs aren't read.
- `SampleNormal(Map, input)` works as on a mesh: +U of the map runs along the box's width, up in
  the map is the box's height, over the surface's own normal there (so the surface's bumps stay
  under a decal that has no normal map).
- `DecalShape(alpha)` turns a map's alpha into the decal's shape as its material's **Surface**
  asks: **Blend** gives the alpha back as it is (a stain painted with soft edges); **Cutout** gives
  1 where it is at least the material's Alpha Clip and 0 below, with a crisp edge (a map made as a
  cutout, whose alpha is often uneven inside its shape). Use it for `o.opacity`
  (`o.opacity = DecalShape(SampleTexture(Mask, input).a);`) and the material's choice works on your
  shader; without it a decal shader always blends. Both cost the same.
- `o.emission` shows bright to the camera and doesn't light other surfaces (only meshes' emission
  does: a decal isn't in the list of lights).

Limits and costs:
- A property can't be named `Opacity` (that name is the Cutout function's): `Amount`, say.
- Only the camera's rays run decal shaders (with mirrors and the view through glass); not bounce
  light. Water and glass (the Transparent model) take no decals.
- Every decal shader is compiled into every pass that runs surface shaders, so saving one compiles
  those again, as saving a surface shader used everywhere would. Keep them to texture reads and a
  little arithmetic: a surface under four decals runs four of them.
- At most 8 decals over one point.

## Volume shaders (`model Volume`)
*(2026-12-22, decision 0025.)* A shader on the **Volume** model says what is in the air at a point: how
thick it is, its colour, and whether it glows. The engine does the rest: lights it, shadows it, and draws
light shafts through it. It goes in one of two places:

- **The Fog's Shader** gives the whole scene's fog a shape: mist in drifting patches, a layer over a swamp.
- **A Volume** (Create > Volume) is a box of its own, with much finer cells: mist in one hollow, smoke, a portal. See "In a
  box of its own: the Volume component" below.

To use one on the fog, pick it in the **Shader** dropdown at the end of the **Fog** component. **None** (the default) is
the engine's even fog, and costs nothing. **Mist** is in the library, ready to pick; one of your own is
a file in the project ending `.surface.hlsl` (Explorer > right click > Create > Shader, then paste over
what it holds). Its settings show under the dropdown and belong to the component. In files:
`"shader" : "<GUID>"` and `"shader.PatchSize" : 20`; code changes them while playing with
`SetShaderValue("HeightFog", "PatchSize", 20.0f)`.

```hlsl
// [Shader] name "Ground Mist" model Volume
// [Property] float Top = 1.5 range(0.1, 20) "Top (m)" "The height the mist stops at."
// [Property] float Thickness = 0.15 range(0, 2) "Thickness (per m)"

// A thin layer of mist with a rolling top, whatever the Fog's own heights say.
void Volume(VolumeInput input, inout VolumeOutput o)
{
    const float roll = ValueNoise(input.position.xz * 0.2 + input.time * 0.1);
    const float top = Top * (0.5 + roll);
    o.density = input.density + Thickness * smoothstep(top, top * 0.3, input.position.y);
}
```

`Volume` is given a point (`VolumeInput`):

| Field | What it is |
| --- | --- |
| `position` | where in the world, in metres |
| `density` | how thick the Fog has it there (from its Attenuation Distance and heights), per metre |
| `color` | the Fog's Albedo |
| `time` | seconds, running (as `SurfaceInput.time`) |
| `footprint` | how much space the answer stands for, in metres across |
| `local` | in a Volume: where in its box, 0 to 1 along each side (`y` 0 at the bottom, 1 at the top). In the Fog, 0.5 |

and changes what it wants of `o` (`VolumeOutput`), which starts as the Fog has it, so an empty function
is the even fog:

| Field | What it is |
| --- | --- |
| `density` | how thick, per metre: 0 is clear air, 0.01 you see about 100 m, 1 about a metre |
| `color` | the share of light it scatters rather than soaks up, 0 to 1: near 1 for mist, dark for smoke |
| `emission` | light of its own, per metre looked through; 0 to start with |

- **Large, soft shapes.** It runs once for each cell of the fog's grid. Near the camera a cell is a few
  centimetres across; 100 m away, a metre or two. Detail smaller than a cell only shimmers as the camera
  moves: hand `input.footprint` to the noise functions (divided by your scale) and they leave it out.
  The Fog's **Quality** makes the cells finer.
- **Where it shows.** In what the camera sees directly, out to the Fog's **Max Distance**. Beyond that,
  and in mirrors, the fog is the Fog's own, even one. So multiply `input.density` by something that is 1 on average,
  as Mist does, and the far fog carries on from the near; or, for fog of your own making in one
  place, set the Fog's Attenuation Distance high, so its own is nearly clear.
- **Its shadows** fall on itself and on the fog under it, for the first 64 m of the light's way and as far
  as the camera sees. Light on surfaces is dimmed as by the even fog.
- **`emission` is seen but lights nothing** round it: put a Point Light there too.
- **Never read the camera's place** to decide the fog: it would swim as the camera moves. Nothing is
  given for it.
- It can read textures (`SampleTextureLevel(Map, uv, 0)`), the scene's wind (`SurfaceWind()`), the noise
  functions, and what a compute pass made (`ComputeTexture`, `ComputeBuffer`).
- The Reference renderer runs the shader itself, all the way to the horizon, so it shows what the
  real-time fog should look like. It is slower with one.
- **Cost**: the Stats panel's **Fog: its shader** row, and a little more in **Fog: light (froxel grid)**. It
  goes with the Fog's Quality, the resolution, and how much noise the shader adds up (estimated 0.1 to
  0.4 ms for three octaves at High; not measured yet). It takes video memory while one is on: about 66 MB at High
  rendering 1920 x 1080, a third of that at Balanced. View > Debug > Measurements > **No Fog Shader** turns
  it off to compare.

### In a box of its own: the Volume component
*(2026-12-23.)* **Create > Volume** makes a box, 4 m across and 2 m high, with the engine's Mist in it. The object's Position,
Rotation and Scale are the box's: Scale (4, 2, 4) is 4 x 2 x 4 m. Its **Shader** takes the same files as the Fog's, with
`input.density` and `input.color` the component's **Density** and **Color** (the Fog has nothing to do with it, and the scene needs
none). With no Shader it's even mist.

- **Fine cells.** **Detail** is how many cells lie along the box's longest side: Low 48, Medium 96, High 128. A 2 m box at Medium
  has 2 cm cells; a 20 m one, 20 cm. The Inspector says how big they are. For things up to about 20 m: wide mist belongs on the Fog.
- **Edge Fade** thins it towards each side, so the box itself never shows. A shader that stops short of the sides on its
  own (as the portal below) can have it near 0.
- **When it's worked out.** Every frame if the shader moves (it reads `input.time`, `SurfaceWind()` or a compute pass's
  texture or buffer); otherwise only when something about the box changes, so one that stands still costs only its drawing.
- **It shadows** the ground, objects and itself, and shows in mirrors.
- **At most 8 at once**: those in view first, then the nearest. The Console says when there are more. Past its **Max Distance** one isn't
  there and costs nothing.
- **`emission` lights what's round it**, with shadows: no Point Light needed. In real time the box is split into chunks (4 along its
  longest side, at most 64), each a small round light as bright as the glow in it, so the light flickers and moves with
  the shader. **Lights the Scene** on the component turns that off, and the glow is only seen (the Reference always lights with it).
  Glow finer than a chunk lights as if it were spread out in it: close to a surface, its light is softer than it should be.
- **Cost** (estimates; not measured yet): 0.1 to 0.3 ms to fill one that moves (Stats: **Volumes (their shaders)**), and 0.3 to 0.5 ms
  to draw one covering a third of a 1920 x 1080 picture. One that fills the screen, or several behind each other, can pass 1 ms.
  Lighting the scene with a glow: about 0.1 ms for all of them (Stats: **Volumes (lights)**), and many small lights can add grain.
  Video memory: about 7 MB for a cube at Medium and 17 MB at High; twice that when one glows. View > Debug > Measurements > **No Volumes**
  turns them off to compare.
- Code changes its settings while playing: `SetShaderValue("Volume", "Strength", 20.0f)`.

### Swamp mist
For a Volume lying on the ground: scale it wide and low, (8, 1, 8), with its bottom at the ground. A Density of 4 and a near-white
Color suit it.

```hlsl
// [Shader] name "Swamp Mist" model Volume
// [Property] float Size = 1.2 range(0.1, 10) "Patch Size (m)"
// [Property] float Rise = 0.15 range(0, 2) "Rise (m/s)"
// [Property] float Tendrils = 0.5 range(0, 1) "Tendrils" "How far up wisps reach out of the layer on the ground."

// A layer lying on the bottom of the box, with wisps curling up out of it.
void Volume(VolumeInput input, inout VolumeOutput o)
{
    float3 p = input.position / Size;
    p.y -= input.time * Rise / Size;
    p.xz += (ValueNoise3D(p * 0.6 + input.time * 0.04) - 0.5) * 1.5;   // (curls)
    const float wisps = smoothstep(0.4, 0.65, FractalNoise3D(p, 3, input.footprint / Size));
    const float height = input.local.y;                                  // (0 at the bottom of the box, 1 at its top)
    const float top = lerp(0.2, 0.2 + 0.8 * Tendrils, wisps);
    o.density *= smoothstep(top, 0.0, height) * lerp(0.3, 1.5, wisps);
}
```

### A portal
For a Volume scaled thin along its Z, (2, 3, 0.4), with an Edge Fade of 0.05, a Density of 0.5 and Detail on High. It lights the
room in its own colors.

```hlsl
// [Shader] name "Portal" model Volume
// [Property] color Rim = (0.15, 0.45, 1) "Rim"
// [Property] color Heart = (0.6, 0.2, 1) "Heart"
// [Property] float Strength = 12 range(0, 200) "Strength"
// [Property] float Spin = 0.6 range(-5, 5) "Spin"
// [Property] float Twist = 5 range(0, 20) "Twist" "How tightly the arms wind in towards the middle."

// A turning disc of glow, facing along the box's Z: scale the box thin that way (2 x 3 x 0.4).
void Volume(VolumeInput input, inout VolumeOutput o)
{
    const float2 at = input.local.xy * 2.0 - 1.0;
    const float out01 = length(at);                                      // (0 in the middle, 1 at the sides)
    const float turn = Twist * (1.0 - out01) - Spin * input.time;
    const float2 turned = float2(at.x * cos(turn) - at.y * sin(turn), at.x * sin(turn) + at.y * cos(turn));
    const float arms = smoothstep(0.35, 0.75, FractalNoise3D(float3(turned * 3.0, input.local.z + input.time * 0.2), 3, 0.0));
    const float rim = smoothstep(0.55, 0.8, out01) * smoothstep(0.98, 0.85, out01);
    const float disc = smoothstep(0.98, 0.8, out01);
    o.density *= disc * (0.3 + arms);
    o.emission = (Rim * (3.0 * rim * (0.5 + arms)) + Heart * (disc * arms)) * Strength;
}
```

### A flame
Real depth, from any side, with smoke that the flame lights from inside; for a small campfire or a torch, the **Flames** particles are
cheaper. Scale the Volume (1, 2, 1) with its bottom on the ground, with an Edge Fade of 0.05, a Density of 6 and a dark grey Color for the smoke.

```hlsl
// [Shader] name "Flame" model Volume
// [Property] color Hot = (1, 0.55, 0.15) "Hot" "Its middle."
// [Property] color Cool = (1, 0.12, 0.01) "Cool" "Its edges and tips."
// [Property] float Strength = 40 range(0, 500) "Strength"
// [Property] float Size = 0.35 range(0.02, 5) "Flame Size (m)" "How big its tongues are."
// [Property] float Rise = 1.6 range(0, 10) "Rise (m/s)"
// [Property] float Smoke = 0.5 range(0, 1) "Smoke" "How thick the smoke over it is, of the component's Density."

// Tongues of flame rising out of the bottom of the box, with smoke over them that they light from below.
void Volume(VolumeInput input, inout VolumeOutput o)
{
    const float height = input.local.y;                                  // (0 at the bottom of the box, 1 at its top)
    float3 p = input.position / Size;
    p.y -= input.time * Rise / Size;                                     // (up it goes)
    float2 side = input.local.xz * 2.0 - 1.0;                            // (0 in the middle, 1 at the sides)
    side.x += (ValueNoise3D(p * 0.4) - 0.5) * 1.2 * height;              // (swaying more the higher it is)
    side.y += (ValueNoise3D(p * 0.4 + 17.0) - 0.5) * 1.2 * height;
    const float noise = FractalNoise3D(p * float3(1.0, 0.5, 1.0), 4, input.footprint / Size);
    const float width = lerp(0.9, 0.35, saturate(height * 1.2));
    const float heat = saturate(1.15 - length(side) / width + (noise - 0.5) * 2.4 - height * 0.85) * smoothstep(0.0, 0.06, height);
    o.emission = lerp(Cool, Hot, heat) * (heat * heat * Strength);
    o.density *= Smoke * smoothstep(0.2, 0.6, height) * smoothstep(1.0, 0.4, length(side)) * smoothstep(0.3, 0.6, noise);
}
```

### Swamp gas
Glowing wisps that rise and fade, for one place. Set **Centre** to where they should be. By day it takes a
higher **Strength** to show than at night.

```hlsl
// [Shader] name "Swamp Gas" model Volume
// [Property] float CentreX = 0 "Centre X (m)"
// [Property] float CentreY = 1 "Centre Y (m)"
// [Property] float CentreZ = 0 "Centre Z (m)"
// [Property] float Radius = 5 range(0.5, 50) "Radius (m)"
// [Property] color Glow = (0.2, 1, 0.45) "Glow"
// [Property] float Strength = 2 range(0, 50) "Strength"

void Volume(VolumeInput input, inout VolumeOutput o)
{
    const float3 from = input.position - float3(CentreX, CentreY, CentreZ);
    const float inside = saturate(1.0 - length(from) / Radius);
    if (inside <= 0.0)
        return;   // the Fog's own, everywhere else
    const float scale = Radius * 0.3;
    const float3 p = float3(input.position.x, input.position.y - input.time * 0.4, input.position.z) / scale;
    const float wisps = smoothstep(0.5, 0.75, FractalNoise3D(p, 3, input.footprint / scale)) * inside;
    o.density += wisps * 0.3;
    o.emission += Glow * (Strength * wisps);
}
```

### Mist that parts round the player
The game's code can change a shader's settings each frame: here, where the player is.

```hlsl
// [Shader] name "Parting Mist" model Volume
// [Property] float PlayerX = 0 "Player X"
// [Property] float PlayerZ = 0 "Player Z"
// [Property] float Clear = 3 range(0, 30) "Clear (m)" "How far round the player the mist is gone."

void Volume(VolumeInput input, inout VolumeOutput o)
{
    const float away = length(input.position.xz - float2(PlayerX, PlayerZ));
    o.density *= smoothstep(Clear * 0.5, Clear, away);
}
```

The code that hands it over:

```cpp
#include <rayengine/RayEngine.h>

// On the Fog's object: drag the player onto Player.
struct MistClearer
{
    ray::Object player;
};
RAY_COMPONENT(MistClearer, player);

RAY_SYSTEM(PartTheMist, ray::Phase::AfterGameplay, (ray::Object self, const MistClearer& clearer))
{
    if (!clearer.player.Valid())
        return;
    const ray::Vec3 at = clearer.player.WorldPosition();
    self.SetShaderValue("HeightFog", "PlayerX", at.x);
    self.SetShaderValue("HeightFog", "PlayerZ", at.z);
}
```

## Post shaders (`model Post`)
*(2026-11-16.)* A shader on the **Post** model changes the finished picture: it runs once on every
pixel of the screen, and what it returns is what's shown. A retro look (big pixels, a dither), a
painterly blur, a tint that pulses when the player is hurt: full-screen effects of your own.

The engine ships none: a Post shader is a file in your project. The three below are complete;
copy one into a file ending `.surface.hlsl` anywhere in the project's `Assets` (Explorer > right
click > Create > Shader, then paste over what it holds) and it compiles like every shader.

To use one, add a **Post Shader** component (Inspector > Add Component), usually to the project's
Settings prefab so every scene has it, and pick the shader in its **Shader** dropdown (the
project's Post shaders; **None** until you pick). The shader's settings show under it, built from
its [Property] lines, and belong to the component, as a Sky's or Clouds' do: one scene can
override one setting. In files: `"shader" : "<GUID>"` and `"shader.PixelSize" : 6`.

```hlsl
// [Shader] name "Tint" model Post
// [Property] color Tint = (1, 0.9, 0.8) "Tint"

float3 Post(PostInput input)
{
    return input.color * Tint;
}
```

`Post` returns the pixel's new colour, 0 to 1 (clamped). What it's given (`PostInput`):

| Field | What it is |
| --- | --- |
| `color` | the picture's colour at this pixel |
| `uv` | where the pixel is in the picture: 0, 0 its top left corner to 1, 1 its bottom right |
| `pixel` | the pixel itself (`int2`), counted from the top left |
| `size` | the picture's size in pixels |
| `texel` | one pixel's size in `uv` (1 / `size`) |
| `time` | seconds, running (as `SurfaceInput.time`) |

And what it can call, to read other places in the picture:

| Function | What it gives |
| --- | --- |
| `ScreenColor(uv)` | the picture's colour at a place, smoothed between the pixels around it; past the edges, the edge |
| `ScreenPixel(pixel)` | the picture's colour at one pixel exactly; past the edges, the edge's pixel |
| `PostLuminance(color)` | how bright a colour looks, 0 black to 1 white |

- **Where it runs.** Last: after upscaling and every post effect of the engine's (exposure, bloom,
  tone mapping, colour grading, the lens effects), at the screen's size, and before the game's UI,
  which is drawn over it sharp. The editor's own drawing (gizmos, outlines) is over it too.
- **The colours are the screen's**: 0 to 1, after tone mapping, as they will be shown (sRGB
  encoded: half grey is about 0.5). Not light: there is nothing brighter than 1 to find, so an
  effect that needs the scene's real brightness (a bloom of your own) can't be made here.
- **Colour only.** A Post shader can't read the scene's depth or normals (they are made at the
  render resolution, before upscaling, and would need enlarging). So no
  outlines from depth, and fog of your own is a Volume shader (above), not one of these; edges found from the colours work.
- **One at a time.** The first Post Shader component that is on applies (the Console says when
  several are). To chain two effects, write them into one shader.
- **Cost**: one pass over the screen's pixels, the Stats panel's **Post shader** row. It goes with
  how many times the shader reads the picture: Pixellate and Dither read once (estimated under
  0.1 ms at 1440p on a laptop RTX 5050), Kuwahara at Radius 4 a hundred times a pixel (estimated 1
  to 2 ms; the cost goes with the radius squared). View > Debug > Measurements > **No Post Shader**
  turns it off to compare. With no Post Shader on, nothing runs.
- Textures: there is no surface, so read with `SampleTextureLevel(Map, uv, 0)` (a lens dirt, a
  paper grain, a pattern of your own), as a Sky shader does.
- Helper functions are fine; give them names no other shader of the project uses (all the
  project's shaders are compiled together).
- The debug views (View > Debug) show without it; the Reference renderer's picture gets it as the
  real-time one does.
- A material with a Post shader on a mesh draws as Standard (a Console warning).

### Pixellate
Big square pixels: each block shows the colour at its middle.

```hlsl
// [Shader] name "Pixellate" model Post
// [Property] float PixelSize = 6 range(1, 64) "Pixel Size" "How big each block is, in the picture's pixels (1: no change)."

float3 Post(PostInput input)
{
    // Every pixel of a block shows the colour at the block's middle.
    const float block = max(floor(PixelSize), 1.0);
    const float2 middle = (floor(float2(input.pixel) / block) + 0.5) * block;
    return ScreenColor(middle * input.texel);
}
```

### Dither
Few colours, mixed with a pattern of dots (the look of early home computers): each of red, green
and blue is cut to **Levels** steps, a 4 x 4 ordered pattern deciding which way each pixel rounds.
**One Color** makes it two colours of your choosing. Put it together with Pixellate (in one
shader) for a complete retro look.

```hlsl
// [Shader] name "Dither" model Post
// [Property] float Levels = 4 range(2, 16) "Levels" "How many steps each of red, green and blue has: 2 is the harshest, 16 close to the picture."
// [Property] float DotSize = 2 range(1, 8) "Dot Size" "How big the pattern's dots are, in the picture's pixels."
// [Property] toggle OneColor = false "One Color" "Light and dark only, between the two colours below."
// [Property] color Dark = (0.05, 0.05, 0.1) "Dark" ignoredUnless(OneColor)
// [Property] color Light = (0.9, 0.95, 0.8) "Light" ignoredUnless(OneColor)

// The 4 x 4 ordered pattern: each pixel's threshold, 0 to 1, so a flat grey becomes a mix of dots.
float DitherThreshold(int2 pixel)
{
    static const float pattern[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
    return (pattern[(pixel.y & 3) * 4 + (pixel.x & 3)] + 0.5) / 16.0;
}

float3 Post(PostInput input)
{
    const int dotSize = int(max(floor(DotSize), 1.0));
    const float threshold = DitherThreshold(input.pixel / dotSize);
    const float steps = max(floor(Levels), 2.0) - 1.0;
    if (OneColor)
    {
        const float light = floor(PostLuminance(input.color) * steps + threshold) / steps;
        return lerp(Dark, Light, light);
    }
    return floor(input.color * steps + threshold) / steps;
}
```

### Kuwahara
A painterly blur: flat areas smear like brush strokes while edges stay sharp. The costly one:
keep **Radius** low on slow machines.

```hlsl
// [Shader] name "Kuwahara" model Post
// [Property] float Radius = 4 range(1, 8) "Radius" "How wide the brush is, in the picture's pixels: higher is more painterly, and costs more (the cost goes with its square)."

float3 Post(PostInput input)
{
    // Four squares around the pixel, each sharing it as a corner: the pixel takes the average colour
    // of whichever square is the most even. Flat areas smear like paint; edges stay sharp, since a
    // square that crosses an edge is never the most even one.
    const int radius = int(clamp(Radius, 1.0, 8.0));
    const int2 corners[4] = { int2(-1, -1), int2(1, -1), int2(-1, 1), int2(1, 1) };
    const float count = float((radius + 1) * (radius + 1));
    float3 best = input.color;
    float bestSpread = 1e9;
    for (int corner = 0; corner < 4; ++corner)
    {
        float3 sum = 0.0, sumOfSquares = 0.0;
        for (int y = 0; y <= radius; ++y)
            for (int x = 0; x <= radius; ++x)
            {
                const float3 c = ScreenPixel(input.pixel + int2(x, y) * corners[corner]);
                sum += c;
                sumOfSquares += c * c;
            }
        const float3 mean = sum / count;
        const float3 variance = sumOfSquares / count - mean * mean;
        const float spread = variance.r + variance.g + variance.b;
        if (spread < bestSpread)
        {
            bestSpread = spread;
            best = mean;
        }
    }
    return best;
}
```

## Compute shaders (`model Compute`)
*(2026-12-21; decision 0024.)* A **Compute shader** is GPU work of your own: a simulation that
carries on from frame to frame (ripples on a pond, a heat map, a trail left on snow), a texture made
fresh every frame, numbers worked out in bulk. It isn't called for a surface or a pixel: it lists its
own **kernels**, functions the GPU runs once for every cell of a grid, and the **textures and
buffers** they work on. The engine makes those, keeps them from frame to frame, and every other
shader of the project can read its textures by name.

A **Compute Pass** component runs it (Inspector > Add Component > Effects > Compute Pass; pick the
shader in its **Shader** dropdown, which lists the project's Compute shaders). Its settings show
under it, built from the shader's [Property] lines, as a Post Shader's do. Every Compute Pass that is
on runs every frame at its **When** (below; before anything is drawn unless you pick another), in the
order they were added to the scene. A pass switched off runs nothing and keeps what it made.

### A recipe: ripples on a pool

Two shaders. The first is the simulation. **Step** works out the
water's next height from the heights around each texel (Hugo Elias's well-known 2D water: half the
neighbours' sum, less the height a frame ago), and drops a raindrop now and then (where, from Thomas
Wang's integer hash); **Settle** keeps the new
height and the one before it for the next frame. **Place** notes where the pool is (the Compute Pass's
GameObject) and how big, for the pool's surface to read. The **Poke** settings are for the game's code:
"Ripples from the game, and something that floats" in `docs/code.md` makes the player leave ripples.
Copy it into a file ending `.surface.hlsl` in the
project's `Assets` (Explorer > right click > Create > Shader, then paste over what it holds):

```hlsl
// [Shader] name "Ripples" model Compute
// [Texture] RippleHeight rg16f 256 256   // x: the water's height now; y: a frame ago
// [Texture] RippleNext r16f 256 256      // the next height, made by Step
// [Texture] RipplePlace rgba32f 1 1      // xyz: the pool's middle in the world; w: its size
// [Kernel] Place over RipplePlace
// [Kernel] Step over RippleNext
// [Kernel] Settle over RippleHeight
// [Property] float Damping = 0.985 range(0.9, 1) "Damping"
// [Property] float DropsPerSecond = 3 range(0, 30) "Drops per Second"
// [Property] float DropSize = 3 range(1, 10) "Drop Size"
// [Property] float Size = 10 range(0.1, 1000) "Pool Size (m)"
// [Property] float Poke = 0 range(0, 1) "Poke" "Pushes the water down at Poke X, Poke Z every frame it isn't 0: for the game's code."
// [Property] float PokeX = 0 "Poke X (m from the middle)"
// [Property] float PokeZ = 0 "Poke Z (m from the middle)"
// [Property] float PokeSize = 0.3 range(0.05, 10) "Poke Size (m)"

// A number from 0 to 1 for each whole number: where the next drop falls.
float RippleHash(uint n)
{
    n = (n ^ 61u) ^ (n >> 16);
    n *= 9u;
    n ^= n >> 4;
    n *= 0x27d4eb2du;
    n ^= n >> 15;
    return float(n & 0xFFFFFFu) / 16777216.0;
}

void Place(ComputeInput input)
{
    if (input.inside)
        RipplePlace[input.id.xy] = float4(input.position, Size);
}

void Step(ComputeInput input)
{
    if (!input.inside)
        return;
    const int2 p = int2(input.id.xy);
    const int2 last = int2(input.size.xy) - 1;
    const float2 here = RippleHeight[p];
    const float around = RippleHeight[clamp(p + int2(1, 0), 0, last)].x + RippleHeight[clamp(p - int2(1, 0), 0, last)].x
        + RippleHeight[clamp(p + int2(0, 1), 0, last)].x + RippleHeight[clamp(p - int2(0, 1), 0, last)].x;
    float next = (around * 0.5 - here.y) * Damping;
    // A drop each time the clock passes another 1 / DropsPerSecond seconds, somewhere new.
    const uint drop = uint(input.time * DropsPerSecond);
    if (DropsPerSecond > 0.0 && drop != uint(max(input.time - input.deltaTime, 0.0) * DropsPerSecond))
    {
        const float2 at = float2(RippleHash(drop * 2u), RippleHash(drop * 2u + 1u)) * float2(input.size.xy);
        if (distance(float2(p) + 0.5, at) < DropSize)
            next -= 0.5;
    }
    // Something in the water, where the game's code says it is.
    if (Poke > 0.0 && distance((input.uv - 0.5) * Size, float2(PokeX, PokeZ)) < PokeSize)
        next -= Poke;
    RippleNext[p] = next;
}

void Settle(ComputeInput input)
{
    if (!input.inside)
        return;
    RippleHeight[input.id.xy] = float2(RippleNext[input.id.xy], RippleHeight[input.id.xy].x);
}
```

The second is the pool's surface, a shader like any other, which reads the simulation's height with
`ComputeTexture(RippleHeight)` and tilts its normal by the slope (put it on the pool's material). It
finds its place on the simulation from where the pool is in the world, so any flat, level mesh will do:

```hlsl
// [Shader] name "Rippled Pool" model Standard
// [Property] color Color = (0.02, 0.05, 0.06) "Colour"
// [Property] float Strength = 4 range(0, 20) "Ripple Strength"

void Surface(SurfaceInput input, inout SurfaceOutput o)
{
    // The heights a texel either side (the simulation's texture is 256 across).
    const SurfaceTexture ripples = ComputeTexture(RippleHeight);
    const float texel = 1.0 / 256.0;
    // Where this is on the pool: 0 to 1 along the world's X and Z.
    const float4 place = SampleTextureLevel(ComputeTexture(RipplePlace), float2(0.5, 0.5), 0.0);
    const float2 at = (input.position.xz - place.xz) / max(place.w, 0.1) + 0.5;
    if (all(at > 0.0) && all(at < 1.0))
    {
        const float left = SampleTextureLevel(ripples, at - float2(texel, 0.0), 0.0).r;
        const float right = SampleTextureLevel(ripples, at + float2(texel, 0.0), 0.0).r;
        const float back = SampleTextureLevel(ripples, at - float2(0.0, texel), 0.0).r;
        const float front = SampleTextureLevel(ripples, at + float2(0.0, texel), 0.0).r;
        const float2 slope = float2(right - left, front - back) * Strength;
        o.normal = normalize(input.normal - float3(slope.x, 0.0, slope.y));
    }
    o.baseColor = Color;
    o.roughness = 0.03;
    o.metallic = 0.0;
}
```

Then: a plane for the pool with a material using **Rippled Pool**, and a Compute Pass with
**Ripples** on the pool itself (**Pool Size** is how far across it is: 10 for the engine's plane at its
own size). Drops fall at once; turn **Damping**
down for thicker water, **Drop Size** up for bigger drops.

### The header

| Line | What it does |
| --- | --- |
| `// [Shader] name "Name" model Compute` | as every shader's |
| `// [Texture] Name format width height` | a texture the engine makes, keeps and clears to zero when made; `screen` in place of the sizes makes it the picture's size (made again, empty, when that changes). Formats: `r32f`, `rg32f`, `rgba32f`, `r16f`, `rg16f`, `rgba16f`, `rgba8` (0 to 1, 8 bits a channel), `r32ui` (whole numbers). A kernel reads and writes it by name: an `RWTexture2D<float>`, `<float2>` or `<float4>` by its channels (`<uint>` for r32ui) |
| `// [Buffer] Name type count` | a buffer of `count` numbers of `type` (`float`, `float2`, `float3`, `float4`, `uint`...`uint4`, `int`...`int4`), cleared to zero when made: an `RWStructuredBuffer` by name |
| `// [Kernel] Name over Grid [threads x [y [z]]] [once]` | a kernel: your function `void Name(ComputeInput input)`, run once for every cell of `Grid`: a texture (its texels), a buffer (its elements), `screen` (the picture's pixels), a count (`over 1024`) or a size (`over 256x256`) |
| `// [Property] ...` | settings, as every shader's: on the Compute Pass, read by name |

- **Kernels run in the order listed**, each finished before the next starts (what Step wrote, Settle
  reads). Then the next pass.
- **`once`**: the kernel runs only when the pass starts (the scene opened, the pass switched on, its
  shader saved) or its settings change: filling a texture with a starting state, say. While playing, a
  changed setting doesn't run it again (the game's code changes settings as it goes): Play, Stop and the
  code's `Restart()` do, clearing the textures and buffers first.
- **`threads`**: how many threads go in a group (default 8 by 8 for a picture's grid, 64 for a
  line's; at most 1024 in all). Only matters with `groupshared` memory, which works as usual.
- **The edge is yours to keep.** The last groups reach past the grid's edge: start a kernel with
  `if (!input.inside) return;` (unless it uses `groupshared` memory with barriers: then skip the
  writes, not the barriers).
- At most 8 textures, 8 buffers and 16 kernels a shader. The names of its textures, buffers and
  kernels can't start with `Ray` or `Compute`.

What a kernel is given (`ComputeInput`):

| Field | What it is |
| --- | --- |
| `id` | this thread's cell in the grid (`uint3`; x and y for a texture) |
| `size` | the grid's size |
| `inside` | whether `id` is inside the grid |
| `uv` | the middle of the cell, 0 to 1 across the grid |
| `group`, `local`, `localIndex` | the thread's group, its place in it, and that place as one number (for `groupshared` memory) |
| `time`, `deltaTime` | seconds, the game's (as `SurfaceInput.time`), and since the last frame (0 while the game is paused) |
| `frame` | how many frames the pass has run (0 the first) |
| `position` | the place of the Compute Pass's GameObject in the world, metres |
| `camera` | the camera's place in the world, metres |

### When it runs, and what it sees of the frame

The Compute Pass's **When** picks the point of the frame:

| When | Where in the frame | The picture (`ReadPicture`, `WritePicture`) |
| --- | --- | --- |
| **Before Rendering** (the default) | before anything is drawn: every shader reads what it makes this frame | none |
| **Before Post** | the picture lit and cleaned of noise, at its full size, before exposure, bloom, colour grading and tone mapping | light: linear, any brightness (as lights and emission are set) |
| **After Post** | the finished picture, before the project's Post shader and the interface | the colours as shown: 0 to 1, encoded for the screen |

`screen` (a `[Kernel]`'s grid, a `[Texture]`'s size) means the picture's size at the two later
points, and the size the frame is rendered at before rendering. The two later points run only in the
final picture (not in the debug views); Before Post doesn't run in the reference renderer (its
picture is a running average).

What a kernel can call, besides its own textures and buffers:

| Call | What it gives |
| --- | --- |
| `FrameSurface FrameSurfaceAt(float2 uv)` | what the camera sees at `uv` (0, 0 the picture's top left): `hit` (false for the sky, and always Before Rendering), `position` (world, metres), `normal`, `depth` (metres along the view), `roughness` |
| `uint2 PictureSize()` | the picture's size in pixels (0 Before Rendering) |
| `float4 ReadPicture(uint2 pixel)` | a pixel of the picture (black Before Rendering and past the edges) |
| `void WritePicture(uint2 pixel, float4 color)` | writes one (nothing Before Rendering; a NaN or infinity is dropped; Before Post negative light becomes 0, After Post colours are kept to 0 to 1) |
| `SceneHit TraceScene(float3 origin, float3 direction, float maxDistance)` | a ray against the scene's meshes, at every point: `hit`, `distance` (metres), `position`, `normal` (the triangle's, facing back along the ray). Before Rendering it is last frame's scene. Cut-out surfaces (leaves, fences) count as whole triangles. Also `object`, the object it met, for the game's code |
| `SceneHit TraceScene(float3 origin, float3 direction, float maxDistance, SceneFilter filter)` | the same, leaving things out. Start with `SceneFilter filter = (SceneFilter)0;`. `filter.ignore`: an object the ray passes through, with everything that hangs under it (who is looking, so its own body isn't in the way). `filter.skipSeeThrough = true`: pass through leaves, fences and glass altogether |
| `bool HitIs(SceneHit hit, uint object)` | whether a ray hit that object, or anything that hangs under it |

- Read a pixel and write the same pixel in one kernel, as the recipe below does. A kernel that reads
  pixels other threads write (a blur) gets whichever came first: copy the picture into a texture of
  your own in one kernel, then read that in the next.
- `FrameSurfaceAt` reads the frame at the size it is rendered at, which can be smaller than the
  picture: neighbouring pixels can share a surface.
- A ray costs about as much as one of the renderer's: thousands per frame are cheap, one per pixel at
  1920 x 1080 is about 2 million (measure: the pass's Stats row).

### A recipe: a scanner pulse

A ring of light that sweeps out from a GameObject across everything it can see, then starts again.
One kernel, over the picture, at **Before Post** (so the ring's light is exposed, bloomed and tone
mapped with the rest). For each pixel it finds the surface the camera sees there, how far that is from
the GameObject, and lights it on the ring, if a ray from the surface back to the GameObject meets
nothing on the way:

```hlsl
// [Shader] name "Scanner Pulse" model Compute
// [Kernel] Pulse over screen
// [Property] color Color = (0.2, 0.8, 1.0) "Colour"
// [Property] float Brightness = 4 range(0, 50) "Brightness"
// [Property] float Speed = 10 range(0.1, 100) "Speed (m/s)"
// [Property] float Reach = 40 range(1, 500) "Reach (m)"
// [Property] float Width = 0.5 range(0.05, 5) "Ring Width (m)"

void Pulse(ComputeInput input)
{
    if (!input.inside)
        return;
    const FrameSurface surface = FrameSurfaceAt(input.uv);
    if (!surface.hit)
        return;
    // The ring's distance from the GameObject now: out to Reach, then from the middle again.
    const float ring = frac(input.time * Speed / Reach) * Reach;
    const float away = distance(surface.position, input.position);
    const float onRing = 1.0 - saturate(abs(away - ring) / Width);
    if (onRing <= 0.0)
        return;
    // Only what the GameObject can see: a ray from the surface (lifted off it a little) back to it.
    const float3 from = surface.position + surface.normal * 0.02;
    const float3 back = input.position - from;
    if (TraceScene(from, back, length(back) - 0.05).hit)
        return;
    const float fade = 1.0 - ring / Reach;
    WritePicture(input.id.xy, ReadPicture(input.id.xy) + float4(Color * Brightness * onRing * fade, 0.0));
}
```

Then: an empty GameObject where the pulse starts (a mesh on it would block its own rays), with a
Compute Pass using **Scanner Pulse** and **When** set to **Before Post**. The ring runs in the editor
too. **Brightness** is light, so how bright it looks depends on the exposure.

### A recipe: line of sight for a crowd

Whether each of up to 64 watchers sees its target, all traced at once on the graphics card, against
the same scene the picture is drawn from: walls, terrain, drawn grass, Colliders or not. The game's
code sends where each looks from and to, and reads back who sees (`docs/code.md`, "Guards that see the
player", is its other half; the shader does nothing without it):

```hlsl
// [Shader] name "Line Of Sight" model Compute
// [Buffer] LookFrom uint4 64    // from the game: where from (three floats' bits), and who looks (0: nobody)
// [Buffer] LookTo uint4 64      // from the game: where to, and at whom
// [Buffer] Seen uint2 64        // for the game: who looked, and 1 if they see it
// [Kernel] Look over LookFrom

void Look(ComputeInput input)
{
    if (!input.inside)
        return;
    const uint4 from = LookFrom[input.id.x];
    const uint4 to = LookTo[input.id.x];
    Seen[input.id.x] = uint2(from.w, 0);
    if (from.w == 0)
        return;
    const float3 eye = asfloat(from.xyz);
    const float3 way = asfloat(to.xyz) - eye;
    SceneFilter filter = (SceneFilter)0;
    filter.ignore = from.w;   // not its own body
    const SceneHit hit = TraceScene(eye, way, length(way), filter);
    // It sees its target if nothing is in the way, or the first thing there is the target.
    if (!hit.hit || HitIs(hit, to.w))
        Seen[input.id.x] = uint2(from.w, 1);
}
```

- An object is a whole number here: the game's code gets it with `ray::Object::ShaderId()`, and turns
  one read back into an object with `ray::Object::FromShaderId()`. Put it in a `uint` buffer, never in
  a `float` one or a setting (a float can't hold every whole number).
- Leaves and fences stop these rays as whole triangles, holes included. To look through them (and
  glass) altogether, set `filter.skipSeeThrough`. There is nothing between: a ray doesn't work out the
  holes in a texture.

### Reading what it made: `ComputeTexture(Name)`

Any shader of the project (a surface shader, a decal's, a particles', a Post shader, another Compute
shader) reads a Compute shader's texture with `ComputeTexture(Name)`: a texture, read as a texture
property is (`SampleTexture(ComputeTexture(Name), input)` at the surface's own texture coordinates,
or `SampleTextureLevel(ComputeTexture(Name), uv, 0)` anywhere). It is black until the pass has run.

- The name is the texture's own, so give each Compute shader's textures names no other one uses: two
  with the same name, the first shader's wins (the Console says so). An `r32ui` texture can't be read
  this way (whole numbers, not colours).
- A kernel reads its **own** textures by name, not with `ComputeTexture`.
- If two Compute Passes run the same shader, each has its own textures; `ComputeTexture` reads the
  first one's.
- **Buffers too**: `ComputeBuffer(Name, index)` is element `index` of a `[Buffer]`, of the type its line
  says (`ComputeBuffer(Points, 3).xyz`), in any shader of the project: a Post shader that draws what
  rays found. Zeros until the pass has run and past the buffer's end. At most 32 buffers in all can be read this
  way, and 96 textures. In its own kernels, a buffer is read by name.
- A Sky or Clouds shader sees a change only when the sky is drawn again (every frame for an
  `animated` one).

### Cost, and what isn't there yet

- **Cost**: what its kernels do, over how many cells. Each pass is a row of its own in the Stats
  panel, `Compute: <shader's name>`; View > Debug > Measurements > **No Compute Passes** stops them
  all, to compare (what they made stays as it was). Its textures and buffers are in the Memory list,
  under Compute passes. A pass with nothing on runs nothing.
- **A kernel that never ends** (a loop that doesn't stop) stalls the graphics card until its driver
  resets it, which can close the editor. Save often while writing loops.
- A save of any shader of the project compiles the kernels again (each kernel is a small program of
  its own); what a pass made carries on through it while its [Texture] and [Buffer] lines stay the
  same, and its `once` kernels run again.
- **From the game's code**: `ray::ComputePass` sets a pass's settings, fills its buffers, starts it afresh and
  reads its textures and buffers back (`docs/code.md`, "Compute Pass").
- **Not yet** (decision 0024's later phase): meshes made by a pass; the frame's motion (which way each pixel moved).

## Surface effects (`model SurfaceEffect`)
*(2026-11-26.)* A **surface effect** is a step after every surface's own shader. Each surface's
shader (Standard, Terrain, Tree Bark, one of yours) works out its colour, roughness, normal and
the rest as always; then the effect gets that result and may change it, before anything is lit. One
shader changes every material in the scene at once.

### Weather, the library's

Add a **Surface Effect** component (Inspector > Add Component > Atmosphere) to one object, usually
the one with the sky and the fog. Its **Shader** is **Weather** until you pick another, and
Weather's settings show under it:

| Setting | What it does |
| --- | --- |
| **Wetness** (0 to 1) | 0 dry, 1 soaked. Surfaces darken (not metal) and get shinier; walls take half of what the ground does. |
| **Puddles** (0 to 1) | How much of the level ground stands under water once it's soaked: patches that fill as Wetness rises, flat and mirror-smooth. |
| **Puddle Size** | Metres across. |
| **Snow** (0 to 1) | Snow on what faces up: on level ground first, on steeper slopes the more there is. It follows the surface's own bumps, so it gathers on a rock's ledges. |
| **Snow Color** | Its colour. |

Drag Wetness or Snow: the whole scene changes, in the editor, without playing. At 0 and 0 Weather
does nothing. Nothing to compile: Weather is the engine's (`shaders/library/Weather.surface.hlsl`).
The settings belong to the component, as a Sky's or a Post Shader's do. In files:
`"shader.Wetness" : 0.7`.

**From code**, while playing: `self.SetShaderValue("SurfaceEffect", "Wetness", 0.7f)` on the object
with the component (`docs/code.md`, "The engine's components"). Numbers only; Stop puts it back.

**A material that should stay as it is** (under cover, or something that shouldn't get wet): tick
**Ignore Surface Effect** in the material's Inspector, under Surface. Any shader's material has it.

### What an effect reaches

- **Every ray** that reaches a surface runs it, bounced light and reflections too: what shows in a
  puddle's reflection is wet as well.
- **Not** water and glass (the Transparent model), the sky, clouds, fog or particles, nor a
  material with Ignore Surface Effect ticked.
- **One effect a scene**: the first Surface Effect that is on (the Console says so if two are).
- It has no thickness: snow is a look on the surface, and nothing moves.

**What it costs.** With no Surface Effect on: one read at each surface a ray reaches, nothing else.
With one: its function at every such surface (not on materials that ignore it), in the rows that
shade surfaces (the Stats' Primary rays and Bounce light rows; it has no row of its own). Weather at 0
and 0 returns at once; above 0 its own cost is the puddles' noise (three octaves) on every surface
(about a quarter of a millisecond, measured on a laptop RTX 5050 at 768 x 399). **Puddles cost more
than that where there is Fog**: they are mirrors, and the fog is lit again along what a mirror
shows (1.4 ms more of the Fog row in that measurement, with Puddles at 0.4 over a beach). Puddles 0
takes it away.
**Tests > No Surface Effect** switches it off to compare.

### Writing your own

A shader on the **SurfaceEffect** model, with one function. Dust on everything that faces up:

```hlsl
// [Shader] name "Dust" model SurfaceEffect
// [Property] float Amount = 0.5 range(0, 1) "Amount" "How much dust lies on what faces up."
// [Property] color DustColor = (0.45, 0.4, 0.33) "Dust Color"
void SurfaceEffect(SurfaceInput input, inout SurfaceOutput o)
{
    if (Amount <= 0.0)
        return;   // nothing to do: nothing paid
    // On what faces up, thinner on slopes, broken up by a soft pattern a few metres across.
    const float settled = smoothstep(0.3, 0.9, o.normal.y) * lerp(0.6, 1.0, ValueNoise(input.position.xz * 0.5));
    const float dust = Amount * settled;
    o.baseColor = lerp(o.baseColor, DustColor, dust);
    o.roughness = lerp(o.roughness, 0.9, dust);
    o.metallic *= 1.0 - dust;
}
```

Save it as a file ending `.surface.hlsl` in the project's `Assets` (Explorer > right click > Create
> Shader, then paste over what it holds) and pick it in a Surface Effect's Shader dropdown. Or
right-click Weather under **Engine > Shaders** > **Copy to Assets** to start from it. A shader file
in the project means the editor compiles the project's shaders ("Before you write a shader").

`void SurfaceEffect(SurfaceInput input, inout SurfaceOutput o)`: `input` is what the surface's own
shader was given (`position`, `normal`, `geometryNormal`, `uv`, `rayDirection`, `time`: see
"Surface"), and `o` is what that shader made (and any decals over it, for what the camera sees).

- **It can** change `baseColor`, `roughness`, `metallic`, `specular`, `normal`, `coat`,
  `coatRoughness` and a Translucent surface's `transmission`; read its own properties, textures
  included (lay them out by `input.position`: `input.uv` means something different on every mesh);
  use the noise helpers, the Wind (`SurfaceWind()`) and `input.time`.
- **It can't** read the material's own textures or settings (it doesn't know which shader ran), or
  tell one material from another (all it knows of the surface is in `o`); move vertices; change
  the shading model or the holes of a Cutout; or change `emission` (what it writes there is
  dropped: which surfaces give off light, and how much, was worked out from their own shaders).
- Two looks at once go in one shader (one effect a scene).
- Keep it small, and return early when it has nothing to do: it runs wherever a ray reaches a
  surface.

## Moving in the wind: `Lean` and the Wind
In a rasterizer, wind is a vertex shader offset. A path
tracer has no vertex stage: every ray (camera, shadows, reflections, bounce light, fog) must hit
things where they are drawn, so moving geometry means updating the ray tracing structures. The
cheapest way is to move whole objects rather than their vertices, and that is `Lean`: a shader with
`lean` on its [Shader] line and this function tilts every instance of every mesh with its material,
about the instance's pivot, every frame:

```hlsl
// [Shader] name "Swaying" model Standard lean
// [Property] float LeanStrength = 1 range(0, 4) "Lean Strength"
// [Property] float Stiffness = 0.3 range(0, 1) "Stiffness"
float3 Lean(LeanInput input)
{
    return LeanWithWind(input.wind, LeanStrength, Stiffness);
}
```

- It returns how far the object's top moves per metre of height, in world space: 0 stands
  upright, `float3(0.2, 0, 0)` leans 20 cm per metre towards +X. Only the sideways part counts, and
  at most 45 degrees. The engine rotates the instance about its pivot (so grass meshes want their
  pivot at the base, as most foliage assets have).
- `LeanInput` has `pivot` (world space), `up` (the instance's up axis), `height` (its scale along
  it), `time`, and `wind`: the scene's wind at the pivot, now (`WindAt(pivot, time)`).
- It runs once per instance per frame, on the GPU, before any ray: cheap at any instance count
  (the TLAS is then built every frame: about 0.7 ms at 100,000 instances).
  It runs for last frame's time too, so motion vectors follow the sway.
- It sees the material's own properties, the time and the wind, but not textures (there is no
  surface point to read them at).
- A mesh with several materials leans by the first whose shader has a `Lean`.
- The reference path tracer freezes time while it accumulates, so a leaning scene still converges.
- A `Lean(` function without `lean` on the [Shader] line isn't used; the Console says so.

**The Wind** is a component in the Settings prefab (a new project's has one; add one with Add
Component otherwise): Direction (degrees around the up axis, the way it blows: 0 towards +Z, 90
towards +X), Strength, Gust Strength, Gust Size (metres), Gust Speed (metres a second),
Turbulence, Sway Distance (metres from the camera things lean to: past it a `Lean` function's
tilt fades out over the last fifth and far instances stand as placed, since their sway would be
under a pixel and leaning each one costs frame time; 0: everywhere. It limits `Lean` only, not
`Deform`). It moves nothing itself: its values are global values every shader reads, as other
engines' global shader parameters (2026-10-16). No Wind is still air. The helpers
(`surface/Wind.hlsli`, available to every surface shader; Sky shaders don't get the wind yet):
- `float3 WindAt(float3 position, float time)`: the wind at a point and moment, a level vector the
  way it blows, as long as it is strong: Strength, plus gusts (patches Gust Size across, carried
  along at Gust Speed), plus Turbulence's quick wobble.
- `float3 LeanWithWind(float3 wind, float strength, float stiffness)`: the usual plant lean, less
  for stiffer things (Stiffness 0 to 1), saturating in strong wind.
- `SurfaceWind()` (the Wind's raw values) and `SurfaceTime()`, `SurfacePreviousTime()`.

`--create-wind-sample` makes a field of 1,600 leaning stalks with a project shader that does this.

## Noise
*(Lights and sky K4a, 2026-10-21.)* Helpers every shader can use (`surface/Noise.hlsli`, in the
library like Wind and Parallax), over a plane, hashed from whole-number cells so they hold up far
from the origin:
- `float ValueNoise(float2 p)`: smooth noise, 0 to 1, varying over about one unit.
- `float WorleyNoise(float2 p)`: the distance to the nearest of random points (one per unit cell),
  0 to about 1; `1 - WorleyNoise(p)` is round lumps (cloud puffs, pebbles).
- `float FractalNoise(float2 p, int octaves, float footprint)` and `float FractalLumps(...)`: the
  same summed over up to 8 octaves, each twice as fine and half as strong, 0 to 1. `footprint` is
  a pixel's width in `p`'s units (a Clouds shader's `input.footprint` divided by its scale): octaves
  finer than about two pixels fade out and stop, so far-off detail doesn't shimmer (0 keeps every
  octave).
- In space (K4b, for volumetric clouds): `float ValueNoise3D(float3 p)`, `float WorleyNoise3D(float3
  p)`, and their sums `float FractalNoise3D(float3 p, int octaves, float footprint)` and `float
  FractalPuffs3D(...)` (`1 - WorleyNoise3D` summed: round puffs, a cumulus's billows), the same as
  the plane's but through 3D cells. WorleyNoise3D looks at 8 cells (its points keep to the middle
  of theirs, so its puffs are a little more even than the plane's); the 3D sums still cost several
  times the plane's: keep octaves few where they're evaluated often.
- **The clouds' baked noise** (K4b-2b, for Clouds shaders): two 3D textures the engine makes once
  at start, each one texture read where the procedural noise above takes dozens of steps, so a
  volumetric shader can afford several layers of it. Both repeat seamlessly every 1 unit of `p`;
  `footprint` (in those units, 0 for all of it) fades each channel to the noise's middle (0.5) once
  it spans that channel's own features, so far-off clouds don't shimmer but keep their coarser
  channels' detail.
  - `float4 CloudShapeNoise(float3 p, float footprint)`: R heaps that billow (smooth noise carved by
    round cells: the body of a cloud); G, B, A round cells, 8, 16 and 32 to a unit, each with finer
    octaves of its own. All 0 to 1. 128 texels a unit.
  - `float4 CloudDetailNoise(float3 p, float footprint)`: R, G, B round cells at 2, 4 and 8 to a
    unit, with finer octaves, for edges; `1 -` one is the same cells turned inside out (wisps).
    64 texels a unit.
  - Before the engine has made them (a moment at start) they read 0.5.

## Moving vertices: `Deform`
Bending the vertices themselves: blades curving
over, leaves fluttering, later waves. A shader with `deform` on its [Shader] line and this function
moves every vertex of a mesh with its material, every frame:

```hlsl
// [Shader] name "Grass" model Standard deform
// [Property] float BendStrength = 1.5 range(0, 4) "Bend Strength"
void Deform(inout DeformVertex v, DeformInput input)
{
    BendByHeight(v, input.wind * BendStrength * 0.04, 1.0);   // tips move with the wind, the base stays
}
```

- `DeformVertex` is the vertex in the mesh's own space (y up, metres, pivot at the origin, so its
  height above the pivot is `v.position.y`): `position`, `normal`, `tangent`, `uv` (the first
  texture coordinates). Each frame starts again from the mesh as imported. Turn the normal with the
  surface, or the lighting stays as it was (`BendByHeight` does). Setting `uv` moves the texture
  coordinates the surface sees (`SurfaceInput.uv`): a way to hand `Surface` something per vertex
  (the Water shader keeps there the still water's point each vertex came from); a mesh without
  texture coordinates has none to keep.
- `DeformInput` has `uv`, `worldPosition`, `time`, `wind` (the wind at `worldPosition`, now),
  `phase` (0 to 1: which copy, see below), and `objectToWorld` and `worldToObject` (Deform D5: the
  instance's rotation and scale, and the inverse; the identity for shared copies), `boundsMin` and
  `boundsMax` (the mesh's bounds in its space), `origin` (where its pivot stands) and `vertexCount`
  (its vertices: on a flat grid, with the bounds, how far apart they are).
- **Each material moves its own parts.** A mesh with several materials runs each deforming
  material's `Deform`, with that material's settings, on the vertices of its own parts (one pass
  each); the parts of materials without `Deform` stay as imported. A vertex shared by two parts
  takes the later one's move. So two materials of one object come apart wherever their moves
  differ: for a tree, use **Tree Bark** and **Tree Leaves**, whose sway has no settings of the
  material's (`TreeSway`, below). The material's Copies come from the first deforming material.
- **`TreeSway(v, input, sway)`** and **`TreeFlutter(v, input, flutter, speed)`** (surface/Wind.hlsli,
  terrain T6a): a tree's sway from where the vertex is in the tree and the mesh's own size
  (`input.boundsMin`/`boundsMax`, the mesh's bounds in its space) and the wind at its foot
  (`input.origin`): the trunk bends from the root (more towards the top, swinging slowly; taller
  trees slower), the branches sway on top (more further from the trunk and higher), the leaves
  flutter. Every material calling it with the same `sway` moves alike. The tree stands upright
  with its pivot at the foot of its trunk.
- **Copies, not instances.** A rasterizer's vertex shader runs for every instance it draws. Here the moved
  vertices are stored and every ray uses them, so a mesh is moved in a few **copies** per frame and
  its instances share them: the material's **Copies** (8 by default; 1 makes every instance bend
  alike, the cheapest). Each copy is a different moment of the sway: its own `phase` (copy k of N:
  k / N) and its own stand-in `worldPosition` (the vertex's position plus a spot a few metres away
  in the wind field, so gusts reach the copies at different times). Each instance gets one copy, by
  a hash of its entity, so neighbours bend out of step and an instance keeps its copy as it moves.
  The cost is per copy, not per instance (2026-10-16: 900 to 14,400 clumps changed only the
  TLAS build, 0.10 to 0.15 ms). The bend is in the mesh's space: an instance turned around its up
  axis bends its own way round; `Lean`, which follows the wind at each instance in the world,
  carries the wind's direction.
- **Per Instance** (Deform D5, the material's checkbox beside Copies): each instance gets a copy of
  its own, moved where it really stands: `worldPosition` is exact, and `objectToWorld` is the
  instance's own. For things that must line up with their neighbours, like water tiles whose waves
  meet at their edges, or a hero plant in front of the camera. The cost is one copy per instance
  (about 2 MB and a share of the refit for a 32,768-triangle tile; about 16 such tiles fit in
  0.2 ms on the desktop), so it is for tens of instances, not thousands;
  past 256 the rest share copies (the Console says so). Adding instances uploads the meshes again
  to give them copies (a short pause); a copy no instance uses costs memory only.
- **Working in the world**: `MoveInWorld(inout DeformVertex v, DeformInput input, float3 offset,
  float3 worldNormal)` (`surface/Surface.hlsli`) moves the vertex `offset` metres in the world and
  gives it `worldNormal`, whatever the instance's turn and scale (the tangent follows the
  surface). With Per Instance, a shader that works out its effect from `worldPosition` alone, like
  the wave sample below, matches across neighbouring instances exactly.
- Last frame's place is kept for motion vectors, so they follow the vertices: what the shader
  gave last frame (the frame after a mesh starts moving, or skips a frame, it runs for last frame's
  time too). So `Deform` runs once a frame per vertex. Then the mesh's ray tracing structure is
  refitted (all deforming meshes in one batch) and
  the scene's TLAS built every frame.
- It sees the material's properties, the time and the wind, not textures.
- A mesh with several materials deforms by the first whose shader has a `Deform`.
- `BendByHeight(inout DeformVertex v, float3 bend, float height)` (`surface/Wind.hlsli`): moves the
  vertex along `bend` (the top's sideways move) by the square of its height's share of `height`,
  lowers it a little as it bends, and turns its normal and tangent with the slope; the top's move
  saturates at about two thirds of `height`.

**Waves** (`surface/Waves.hlsli`, every surface shader has it; water W1):
- `GerstnerWaves(float2 p, float t, float height, float longestLength, float direction, float
  choppiness, float speed, out float3 offset, out float3 normal)`: a sea's six waves at `p` (metres
  across the water): how far the surface moves there and its normal, in the world. In a `Deform`,
  `MoveInWorld(v, input, offset, normal)` with `input.worldPosition.xz`; in `Surface`, the normal
  alone gives the same waves as shading (for water too far away to move).
- `RippleSlope(float2 p, float t, float size, float speed)` and `RippledNormal(normal, slope,
  strength)`: small ripples tilting a normal, for the shading only.

`--create-deform-sample` makes a field of 900 grass clumps with a project shader that leans and
bends them. `--create-wave-sample` makes 3 by 3 water tiles, each turned its own way, on a Per
Instance material whose project shader (Wave Test) sums six Gerstner waves at `worldPosition`
(Wave Height, Wave Length, Direction, Choppiness, Speed) and moves the surface with
`MoveInWorld`: the waves cross the tiles' edges without a seam. `--create-field-sample` makes the
measuring scene (Deform D6): 40,000 Grass clumps and 16 of those tiles.

## The library
Built-in shaders in `shaders/library/`, read-only: the Explorer lists them under **Engine > Shaders**
(double-click to read one; right-click > Copy to Assets to make your own).
- **Standard** (shading model Standard): the usual PBR surface. Base colour, roughness and metallic
  from numbers times textures (ORM: occlusion red, roughness green, metallic blue, as glTF),
  emission from a colour times a strength times a texture; **Coat** (0, off, by
  default) and **Coat Roughness** put a clear lacquer layer on top; a **Height Map** and **Height**
  (metres; 2 cm by default) carve it with parallax (`Parallax`, above). New materials use it.
  Transparent and Translucent have the same Height Map and Height (2026-10-15).
  Lights (panels, lamps, torches) are Standard materials with Emission and a strength: there is no
  separate emissive shader (2026-10-14).
- **Weather** (model SurfaceEffect; 2026-11-26): rain and snow on every surface at once, a Surface
  Effect component's shader until another is picked: **Wetness**, **Puddles**, **Puddle Size**,
  **Snow**, **Snow Color** (see "Surface effects").
- **Mist** (model Volume; 2026-12-22): a Fog's Shader that gathers the fog into drifting patches with
  clearer air between, as much fog as before on the whole: **Patchiness**, **Patch Size**, **Flatness** (low
  banks), **Drift** (with the Wind) and **Churn** (see "Volume shaders").
- **Decal** (model Decal): what a Decal component puts on the surfaces in its box. Its properties
  are Standard's, by the same names, so a texture set made for a Standard material goes on a decal
  as it is: **Base Color** times a **Base Color Map**, whose alpha is the decal's shape (blended as
  painted on a Blend material, cut at the Alpha Clip on a Cutout one; with no map, a soft round
  patch of the Base Color); an **Occlusion Roughness Metallic** map, or **Roughness** and
  **Metallic** without one; a **Normal Map** with **Normal Strength**; **Emission**, **Emission
  Strength** and an **Emission Map**. And what only a decal has: **Amount** (how much of it shows,
  1 by default), **Edge Fade** towards the box's sides (0 by default), **Color Amount** (0: the
  surface keeps its colour) and **Roughness Amount** (0 by default: the surface keeps its
  roughness). With an Occlusion Roughness Metallic map, the map's roughness and metallic replace
  the surface's in full; without one, Metallic goes with the colour. Black Emission leaves the
  surface's own glow. No Height Map or Coat.
- **Transparent** (shading model Transparent): glass, water, ice, clear plastic, gems.
  **Color** times a **Color Map** is the colour light takes going through: for a solid object, the
  colour after **Color Distance** metres inside (0.1 by default, so a bottle-sized object shows
  about the colour you pick; deeper parts darker); with **Thin** on (a window pane made of one
  quad), the colour of one pass. A single-sheet window **needs** Thin: without it the engine takes
  the quad for the front of a solid block that never ends, and what's behind goes dark (and, from
  behind, mirror-like). **IOR** (1.5, glass) sets how much it reflects and how much it
  bends: water 1.33, ice 1.31, diamond 2.42. **Roughness** frosts it (what's seen through it and what it reflects, both blurred); with an **Occlusion Roughness Metallic** map (as Standard's), the map's green is the roughness instead (2026-10-15: one packed-map workflow).
  Seen at a grazing angle (calm water from its shore, a glass tower looking up), the real-time renderer looks through the first glass or water surface the camera meets and lights what it reflects in full, as the Reference renderer shows it: about 0.2 ms over water filling the view (Stats: **Reflection layer**). Glass and water seen in a mirror or behind other glass either look through or reflect, each pixel picked at random by how much it reflects, and where they look through, what they reflect shows only its glow and the sky.
  Glass is this shader as it comes (2026-10-14: the library names a shader after its
  model where one shader covers the model, as Translucent; glass, water and gems are materials).
  **Emission** (a colour times a strength times a map) makes it glow: neon, a bulb.
  Its Height Map and Normal Map shape what the camera sees; light passing through it or bouncing off it
  (`input.cameraRay` false) takes its smooth surface, as Water's does, since the detail barely changes how
  much light gets through and every ray of bounce light crossing a window works it out.
- **Cloth** (shading model Cloth, `cutout`; 2026-12-22): fabric. **Sheen** is how much light its fibres
  catch at the edges (0.3 by default; cotton 0.1 to 0.3, wool 0.3 to 0.5, velvet near 1 with a dark Base
  Color), **Sheen Color** its colour and **Sheen From Base Color** how far it takes the dye's;
  **Roughness** how wide it spreads (velvet 0.25, denim 0.5, wool 0.8). **Weave Map** is a small normal map of the
  threads, repeated **Weave Tiling** times over the texture coordinates, on top of the garment's own **Normal
  Map**. **Translucency** lets light through (curtains, thin shirts).
- **Skin** (shading model Skin; 2026-12-22): light goes in and comes out a little way off, redder. **Scatter Distance** is how
  far, in millimetres of the real thing (3.7 for skin; about 10 for wax), so model a head at its true size; **Scatter Color** is
  each colour's share of it, and **Scatter Map** scales it from place to place. **Pore Map** is a small normal map repeated
  **Pore Tiling** times over the skin's own **Normal Map**. A Scatter Distance of 0 makes it a plain surface, and costs as
  little.
- **Hair** (shading model Hair; 2026-12-22): strands of hair or fur, from `.hair` files. **Natural Color** works the colour out from
  the pigment real hair has: **Melanin**, how much (0 white, 0.2 blond, 0.5 brown, 0.9 black), and **Redness**, how much of it is the red
  kind (1 ginger). Off, **Base Color** is used, for dyed hair and fur. **Variation** makes each strand a little different. **Roughness** is how
  wide the highlights are along the hair (0.2 sleek, 0.5 dry) and **Roughness Around** how softly light spreads round each strand.
  Fair hair is fair because light passes through dozens of strands, so the Reference follows it through up to 200, and real time
  up to 20, whatever Bounces says: fair hair costs more than dark hair, whose light is gone after a few.
- **Hair Simple** (shading model HairSimple, `cutout`; 2026-12-23): hair cards, for the many models whose hair, lashes, brows and beards are
  flat strips with strands painted on them. Put the strands' colour in **Base Color Map** and their shape in **Opacity Map** (or in the
  color map's alpha), with Surface on Cutout (picked for you with the shader). **Natural Color** colours the hair by **Melanin** and
  **Redness**, as the Hair shader does, and keeps only the map's light and dark; middle grey leaves the colour as it is. **Roughness** is how
  wide the highlights are along the strands, **Shine** how strong, **Translucency** how much light comes through from behind.
  Turn on **Strands Run Sideways** if the strands go across the texture instead of down it: the highlight then runs the right way.
  It costs about what Translucent does. For hair seen up close, strands with the Hair shader look better.
- **Eye** (shading model Standard; 2026-12-22): a whole eyeball from one mesh. The wet cornea is a clear
  coat; the iris lies behind it, and the view is bent on its way there, so it shifts and swells as you move.
  - The mesh: **Sphere Mapping**, on by default, is for a plain ball whose texture wraps round it like a world
    map, such as the engine's Sphere: the iris stays round, at any size. **Turn it off for an eye model**, whose iris is
    already round in the middle of its texture coordinates (0.5, 0.5); set **Eye Radius** to the ball's in
    the scene, in millimetres. **Iris Size** is the iris's radius in those coordinates.
  - The iris: **Iris Inner Color** and **Iris Outer Color** with threads of its own, or an **Iris Map**, a
    picture filling its square with the pupil about a third of the way out; **Pupil Size** (the pattern stretches
    with it), **Limbal Ring** (the dark edge), **Iris Depth**, **Cornea Bulge**.
  - The white: **White Color**, **White Map**, **Bloodshot** (veins and pink corners).
  - **Wetness** and **Film Roughness**: the film over it all. **Iris Glow** lights the iris up.
  - Not here: the light the cornea gathers into a bright patch across the iris, and the soft shadow of a separate tear line.
- **Translucent** (shading model Translucent, `cutout`): thin things light shines through:
  leaves, grass, paper, cloth, curtains, lampshades, sails. Base colour from a colour times a map
  (its alpha cuts the shape with Surface: Cutout); **Transmission Color** times **Translucency**
  times a **Translucency Map** is the light that glows through from behind; **Variation** (0, off,
  by default) drifts the colour towards **Variation Color** in patches about **Variation Size**
  metres across the world, so a field of one plant isn't one flat green. Named Foliage until
  2026-10-14 (same GUID; the Grass shader, below, was the next Foliage, with its own).
  **Emission** makes it glow: a lit lampshade, a paper lantern.
- **Grass** (shading model Translucent, `cutout`, `lean`, `deform`; Deform D4, 2026-10-16; called
  Foliage until 2026-10-19, same GUID, so materials keep it):
  grass, plants, bushes and leaves that move in the scene's Wind. Translucent's surface (light
  through, Cutout from the base colour map's alpha, Variation), plus **Lean Strength** (the whole
  plant tilts with the wind where it stands), **Bend Strength** (the blades bend over, more at the
  top), **Flutter** and **Flutter Speed** (quick small sways of their own), **Stiffness** (less of
  all of it) and **Bend Height** (the plant's height in its mesh, metres above the pivot: set it to
  your asset's height; 1 by default). The material's **Copies** (8) sets how many bent copies its
  meshes get. Works with modelled blades (Opaque) and alpha cards (Cutout); pivots at the base.
  New projects have **M_Grass** (M_Foliage before 2026-10-19; older projects keep theirs). An **ORM** map (its green, roughness) since 2026-10-19.
- **Tree Bark** and **Tree Leaves** (terrain T6a, 2026-10-19): a tree's two materials, dropped in:
  give the bark material Tree Bark and the leaves' Tree Leaves, fill in the textures, and the tree
  sways as one in the scene's Wind (`TreeSway`, worked out from the tree mesh's height and crown,
  so there is nothing to match between the two). Tree Bark: shading model Standard, colour, ORM and
  normal maps. Tree Leaves: Translucent (light through), `cutout` from the base colour map's alpha,
  ORM and normal maps, Variation, and **Flutter** and **Flutter Speed** (the leaves' own small
  shake; 0 by default: leaf cards often carry their twigs, which flutter would shake off the
  branch). The tree stands upright with its pivot at the foot of its trunk (as tree assets usually
  are); the sway is guessed from distance to the trunk, so a crown leaning to one side or a
  many-trunked bush sways less naturally. Cost: every vertex of the tree is moved in each of its
  material's Copies every frame.
- **Water Simple** (shading model Transparent, `deform`; water plan W1, 2026-10-16; called Water
  until 2026-10-21): ponds, lakes and seas, with waves set by hand. It reflects (more at grazing angles), bends what's seen through it (**IOR** 1.33), and
  light fades to **Water Color** after **Clarity** metres in the water, so the bottom shows
  through the shallows and deep water goes dark in its colour (it fades but doesn't scatter: no
  milky turquoise yet). **Wave Height**, **Wave Length**, **Direction**,
  **Choppiness** and **Speed** set Gerstner waves that move the surface for real (shadows and
  reflections ride on them); **Ripples**, **Ripple Size** and **Ripple Speed** add small ones in
  the shading only. The lighting's waves come from the wave formula itself, not the mesh's
  vertices (water W3), so coarse or flat far water shows the same waves. The easy way to use it is
  a **Water** component (below: Plane or Ocean), which makes the tiles itself; on a mesh of your
  own, use a flat, finely divided one (10 cm squares) with Per Instance on. Light crossing it on
  its way to a light, or bouncing off it, sees the moved mesh's own normal without ripples (only
  how much light gets through depends on it). **Foam** (water W2, 2026-10-19): **Crest Foam** (0 to
  1) puts foam on the crests of steep, choppy waves, where they squeeze the surface together
  (calm water has none, whatever the setting); **Shore Foam** (metres) gathers it where the water
  is shallower than that, along beaches and around rocks: densest at the water's edge but never a
  solid band (lacy lines and blotches, washing in and out a little), thinning out towards that
  depth (0: none; 0.08 by default: on a gently sloping beach a few centimetres of depth reach far
  out); **Foam Size** sets the blotches' size and **Foam Color** its colour. Foam is
  opaque: the camera sees it lit as a rough white surface, and it shows in mirrors; it doesn't yet
  shadow the floor below, and isn't seen in the water's own reflections or by bounce light (a
  known gap). Where the water is too deep for its floor to show
  (under 1% of the light gets down to it), the real-time view ends there as deep water, unlit
  (2026-10-17: lighting a seabed nobody can see was most of the cost of a view over
  water); the reference path tracer still goes all the way down. Hierarchy > Create > Water
  makes a Water component (an Ocean, on the Water shader below); for a mesh of your own, make a material on Water Simple (new projects have no
  M_Water since 2026-10-17). `--create-water-sample` makes tiles over a sand floor
  sloping from a beach into deep water; `--create-ocean-sample` an Ocean with rocks and a pond.
- **Terrain** (shading model Standard, `terrain`; terrain T1, 2026-10-17): the ground of a
  **Terrain** component (below), from its Layers. **Slope Sharpness** (4): how quickly steep slopes
  switch from textures laid on from above to textures laid on from the sides (1 soft, 16 sharp).
  **Parallax** (on): the layers' Parallax Depth carves the ground up close; off skips it
  everywhere. **Emission** (none) for glowing ground. Offered only in a Terrain's Shader list, not to
  materials.
- **Particles Soft** (shading model Particles, `soft`; particles P3, 2026-10-31): smoke, steam, dust
  clouds in the fog's grid. **Color**, **Density**, **Start Size** and **End Size** (metres across),
  **Size Variety**, **Fade In**, **Fade Out**. Presets **Default**, **Campfire Smoke**, **Steam**,
  **Dust Cloud**.
- **Particles Solid** (shading model Particles, `solid`; particles P4, 2026-11-01): debris, pebbles,
  leaves: copies of the emitter's **Prefab**'s mesh. **Size** (the mesh's scale), **Size Variety**,
  **Spin** (degrees a second, each piece about an axis of its own, some slower), **Shrink Out** (the
  share of its life, at the end, over which a piece shrinks away), **Bounce** and **Friction** (what it
  does when it hits something). Presets **Default**, **Debris**, **Debris Burst** (Rate 0, a burst of 40 every 3 seconds),
  **Falling Leaves**.
- **Particles Sharp** (shading model Particles; particles P1, 2026-10-30): small glowing sprites,
  the Particle Emitter's own shader. Colour from **Start Color** to **End Color** over its life
  times **Brightness**; size from **Start Size** to **End Size** (metres), **Size Variety**;
  **Fade In** and **Fade Out** (shares of its life); **Flicker**; **Stretch** (streaks along its
  movement); **Softness**; **Lit Color** (`lit`: the colour it takes from the scene's light, black
  for glowing only), **Covers**, **Forward Scattering** (P2a); **Flipbook** (a texture: a sheet of
  frames instead of the round shape), **Columns**, **Rows**, **Frame Rate** (0: the sheet once over its
  life), **Random Start**, **Rotation Variety** (P5). Presets **Default** (a new emitter as
  it starts), **Sparks**, **Flames**, **Embers**, **Dust Motes**, **Ash**, **Rain** and **Snow** set
  the emitter's motion too: a campfire is Flames, Sparks and Embers on three emitters. Rain and Snow
  are for an emitter turned upside down (Rotation X 180: an emitter gives off along its up) a dozen
  metres overhead.
- **Clouds Simple** (shading model Clouds, `animated`; lights and sky K4a, 2026-10-21; since
  2026-10-26 the Clouds shader's layers drawn flat): the same settings and the same five layers as
  **Clouds** below (one default differs: Layer 2, Stratocumulus, starts on here) (both are made from `surface/CloudLayers.hlsli`), drawn as one flat
  layer at the Clouds component's Altitude instead of a volume: each layer's clouds seen through
  from below (how much light they stop). Switching a Clouds component between the two keeps its
  clouds (raise Altitude about 1 km for Clouds Simple: a volume's clouds rise above it); Clouds
  Simple is far cheaper, with no depth, no parallax and no flying through. The Clouds component's
  shader at first (2026-10-26). Like Clouds, drawn into the cloud panorama by the sky pass (Stats:
  "Sky and clouds: panorama"), which the real-time passes read: a little softer than the screen's
  pixels, its clouds redrawn a share at a time. Copy it to Assets for clouds of your own.
- **Clouds** (shading model Clouds, `animated`, `volumetric`; lights and sky K4b, 2026-10-23; cloud
  types K4b-4, 2026-10-24): real 3D clouds in the cloud zone above Altitude (decision 0016), from
  the engine's baked noise, as **five layers**, each a cloud type to start from, each with an
  **Enabled** checkbox in its heading and blended by their **Density**: **Cumulus** (puffy heaps, flat bases; on at first), **Stratocumulus** (a broken deck of
  packed cells), **Stratus** (flat soft sheets: overcast), **Cirrus** (high thin streaks: a flat layer
  at its **Altitude**, 6 to 12 km, above the zone) and **Wisps** (small torn fragments). Each layer
  places its clouds one by one: how many, how big and how tall are separate controls, so a sky of a
  few big clouds or of many small ones is a setting, not a different shader. The controls, each with
  its tooltip: **Enabled** (off: left out, costing nothing), **Density** (how thick: 1 soft and
  see-through, as real fair-weather clouds look; higher thicker and more solid, with darker
  undersides; since 2026-10-26, 1 is what 0.01 was), **Amount** (how many clouds: 0 none, 0.5 one in every place there is
  room for one, 1 grown together into a deck; the share of the sky covered follows from Amount and
  size), **Cloud Size** (a typical cloud's width, kilometres, 4 at first; bigger clouds also cover
  more of the sky, rather than standing farther apart; a cloud can't be taller than the zone is
  deep, so very big ones need a deeper zone: the Clouds component's Thickness), **Size Variety** (all alike to a few
  big clouds among many small ones), **Height** (flat sheets to towers taller than wide; every cloud
  rises from one flat, level base, and smaller ones are lower), **Detail** (big soft shapes against
  small lumps), **Puffiness** (smooth rounded tops to billowing cauliflower heads: each cloud is a
  heap of rising bubbles, torn by noise near its edges so no two are alike, its sides bulging in
  lobes that change with height, lumps standing out of lumps; the billows and curls are a fixed
  size in metres, so a big cloud is made of many more of them, not a small cloud scaled up),
  **Wispiness** (clean to ragged edges), **Clumping** (spread evenly, at
  random, or gathered in groups), **Stretch** (along the wind) and **Bottom** and **Top** (its share
  of the zone: the base sits at Bottom; a cloud taller than the room up to Top is cut off). Stratus
  (a deck) and Wisps have no Size Variety or Height of their own, and Cirrus, a flat layer of
  streaks, has **Coverage** (the share of the sky covered) and Altitude instead of Amount, Height and
  the band. Layer 1 is Cumulus at first, but any layer can be made into any cloud: the types are
  only where each starts. On top, for every layer: **Edge Sharpness** (soft, foggy edges to crisp
  ones; ragged layers stay softer), **Wind Speed**, **Wind Direction**, **Color**, and the
  **Preset** list (Fair Weather, A Few Big Clouds, Busy Cumulus, Broken Deck, Overcast, Towering,
  High Cirrus, Clear). Each layer costs as much as the Cumulus alone: several on at once cost more.
  Its properties fill the 64 words a Clouds shader may have (`kCloudBlockWords`): a copy can't add
  more without taking some away.
  Drawn in real time through the cloud panorama (above). Copy it to Assets for clouds of your own.
- **Water** (shading model Transparent, `deform`, `simulated`; water realism R1, 2026-10-21;
  called Water Realistic until then): the Water component's water (decision 0014; a new Water starts on it). Its settings, in
  the Inspector's order: how it looks (**Water Color**, **Clarity**, **Scatter Color**, **IOR**,
  **Roughness**: below and as Water Simple); its waves, simulated (**Swell Height**, **Swell
  Length**, **Swell Direction**, **Scene Wind**, **Wind Speed**, **Wind Direction**, **Fetch**,
  **Choppiness**); the shore (**Shore Waves**, then **Surf**, **Spray Amount** and **Caustics**, which
  need it: greyed out while it's off; **Wet Sand**, **Edge Softness** and **Edge Breakup**, which need Surf); its living foam (**Whitecaps**, **Foam Lifetime**, **Foam
  Size**, **Foam Color**, **Foam Texture**); **Wakes** and **Wake Foam**; **Emission**. All below. (Since 2026-10-22 there's no
  Shore Foam, Surf Foam Size or Spray switch: the living foam makes the shore's foam, Foam Size
  shapes all of it, and Spray Amount 0 is no spray.) `--create-beach-sample` makes a sand beach
  running into it.
- *(later)* Decal; Unlit if a need shows. The Shader list shows the library in
  the order Standard, Transparent, Translucent (2026-10-14), then any others by name
  (Grass, then the Sky shaders).

### Light inside water (`scattering`)
*(Water realism R2, 2026-10-21.)* Real water doesn't only fade what's seen through it: it scatters
some of the light back out, which is why shallow water over sand is turquoise, deep water is a deep
blue-green rather than black, and a thin wave face glows green with the sun behind it. A Transparent
shader sets `scattering` (the Water shader's **Scatter Color**, 0 to 1 per colour; black: none):
of the light the water takes out of a beam (set by **Water Color** after **Clarity** metres), the
share that is scattered rather than absorbed. Brighter, more of that colour comes back; a murky
lake has much, clear tropical water little. The light scatters mostly a little off its way and some
evenly every way, so water looks brightest looking towards the sun.

- **Real time**: the camera's ray through the water adds what it scatters back along the way from
  the sun (a ray towards the sun where the ray goes in: through the surface and any water above,
  with the shadows) and the sky (as through a flat surface, unshadowed), worked out in one go for
  flat water. No fog on that light, here or in the reference. Only
  the camera's own ray: the light the water scatters onto other things, and bounces inside it, not
  yet.
- **The reference path tracer** walks paths through the water at random, scattering where the water
  says, the sun sampled straight through the surface: the truth to compare against, except that
  neither bends the sun's light at the surface, so the light a wavy surface focuses on the floor
  (caustics) is missing in both (R6).

### Living foam
*(Water realism R3, 2026-10-21.)* The Water shader's foam lasts: where the waves bunch the surface
together (their fold: whitecaps), where the shore's waves break and where the swash rushes up the
sand, foam is made, and the engine
keeps it frame to frame in a texture over the water round the camera (256 metres across, 25 cm a
texel), carried along with the water (it drifts with the texture itself, so it stays sharp) and
fading. It moves with the waves (it's kept by the still
water's position, so the waves carry it up, down and towards their crests) and drifts slowly the way
the wind blows (3% of its speed, the water's surface current), so a whitecap leaves a trail.
- **Whitecaps** (0 to 1): how readily the open sea's crests make it; 0 none. Calm water makes none
  whatever the setting; a fresh breeze over open water, scattered whitecaps; a gale, the sea
  streaked white. (The surf's foam comes whatever this says: breaking waves are always white.)
- **Foam Lifetime** (seconds, 0.5 unless set): how long it lasts (fading to about a third in that time).
- **How it looks**: where there's plenty, the surface is covered; as it thins, only the highest parts
  of a pattern stay, so it breaks into bubbles and lace rather than fading evenly. The pattern is
  the engine's (bubbles and lace, **Foam Size** metres across) unless **Foam Texture** is set: then
  that texture's red, Foam Size metres across, laid on the water from above (bright where foam
  lingers). It drifts with the water. Foam is a rough white surface to the light (**Foam Color**),
  as before: it shades, and shows in mirrors. One pattern for all of it, whitecaps and surf alike
  (a shader of your own can treat the surf's differently: `OceanSurfShare`, below).
- **Whitewater** (R8d): where there's more foam than covers the surface (a wave just broken, the
  swash's rushing front), it's a thickness of churning, aerated water standing on the surface: the
  white roll that runs ahead of a broken wave. The surface rises by it (up to six tenths of the
  swell's amplitude where the foam is thickest), its slopes in the shading, and it's covered white,
  a little whiter than the lace, by its thickness: a centimetre of it lets about half the light
  through, a hand's width none, so the roll's edges and the swash's thin sheet show the water
  under them while the roll itself is solid. It rolls with the foam, trailing the breaking front
  and fading with Foam Lifetime. No setting of its own: Swell Height sets its size.
- **Cost**: a small pass a frame (the Stats' **Foam**: one 1024 x 1024 texture), and reading it
  (three times more per vertex of water, for the whitewater's slope).
- Far off: it's kept over a square 256 m across round the camera, fading out from about 90 m along
  its sides (further towards its corners). Breaking waves near the shore and the swash's rushing
  front make their own (below), whatever Whitecaps says.

### Waves feeling the bottom (Shore Waves)
*(Water realism R4a, 2026-10-21.)* Near a shore the Water shader's swell behaves as real waves do
(on while **Shore Waves** is on): coming into shallow water they slow down and bunch closer
together, grow taller, peak, and turn to roll in square to the beach, bending round headlands and
rocks; where they get too tall for the depth (about four fifths of it) they break, with white water
along their crests (whatever Whitecaps says). The open sea's long waves hand over to these as the
water shallows; its shorter waves carry on to the water's edge and wash a little way up the beach
(fading out over the first half metre above the water's level) beyond where **Surf** (below) runs.
- What counts as the bottom: anything solid under the water (terrain, rocks, a sunken hull): the
  engine traces rays straight down through the scene over a map 256 m across round the camera (50 cm
  a texel), again when the camera moves 16 m and every 2 seconds; the shore's waves fade out over
  its last 16 m, back to the open sea's. The waves read the map blended smoothly across its texels
  (since 2026-11-26: blended in straight lines, their crests ran in straight pieces with a kink at
  every texel; four texture reads for one, Tests > Shore Map Blended Plainly to compare). Something standing in the water and
  reaching above it is shore to it. Something in the open air above the water (a boulder floating
  over it, a cliff or arch hanging over it) is passed, so the water runs in under it, if its mesh is
  closed (has an underside); one open underneath (a pier's deck that is a single face, a rock with no
  bottom) counts as land down to the water: the water under it gets no waves from beyond it.
- How the crests come in: from each point, how long a crest takes to reach the nearest shore at the
  speed waves go in that depth (spreading out from the shore over a few frames, about a second for the
  whole map); crests line up where that time is the same, so they wrap round a rock the way real
  ones do. Shores facing away from the swell get a quarter of it (what bends round to them).
- Where crests heading for two different shores meet (out from a bay's corner, between a beach and
  a headland, behind a rock), the shore's waves fade out over a few metres either side and the open
  sea's come back, rather than the water on either side rolling apart.
- The swell is the Swell Height and Swell Length's, as three trains a little apart in their timing,
  so the waves **come in sets**: every few waves a group of bigger ones, no two groups quite alike.
  The big waves of a set break further out (and curl, with Surf); the small ones between break
  further in, or not at all. Sets are **short-crested**, as real ones are (the swell is spread a
  little in direction, so the waves of a set come from slightly different ways): a set's peak
  isn't at the same point of every crest, it slides along the beach as the set comes in, and the
  break runs along the crest (peeling) instead of all along it at once, on any beach, and more
  than 50 m from one peak to the next along the crest for a 16 m swell. The wind's chop isn't shoaled. Lakes with no swell are unchanged.
- **Cost**: the Stats' **Shore**: a few small passes a frame over a 512 x 512 map, plus rays down
  over it when it's traced again; reading it where water is drawn.
- Not yet: waves beyond the map (128 m out) carry on as the open sea's. (Curling over as they break
  comes with **Surf**, below.)

### Breaking waves and the water running up the beach (Surf)
*(Water realism R4b and R4c, 2026-10-22.)* With **Surf** on (and **Shore Waves**, whose waves drive it),
the waves curl over as they break, and
the engine simulates the shallow water over the beach and the shallows round the camera: each wave
arriving runs up the sand as a sheet a few centimetres thick, carried by its own momentum; it slows,
thins from the top, some soaks in, and it slides back down over a few seconds, sometimes meeting
the next wave on its way. The water really flows, so it runs round rocks and into hollows, pools where
the sand dips, and carries the foam on it into lace; its rushing front is white from its first
moment (the foam rides the front itself, as a real uprush's does) and churns whiter the longer it
rushes.
- Breaking: as a wave comes in, its crest narrows and peaks and its trough goes broad and flat (as
  real waves do over a shelving bottom); where it first gets as tall as the depth allows (about four
  fifths of it), its crest runs ahead of the water below: the face pitches forward and steepens to a
  wall, and the top throws a lip ahead (about a wave's height) that curls over and down and lands in
  front of the wall, a tube between, before it collapses, a few metres further in, into white water
  (a plunging breaker; the shape is the engine's own, the same for every wave, scaled to its height,
  R8b). The engine works out where the swell first breaks from Swell Height and Swell Length (a 1 m
  swell 40 m long: in about 2 m of water). The lip is drawn by the vertices, so it shows close up
  (within about 16 m for a 1 m swell at the nearest tiles' 10 cm, part of it to 32 m; further off,
  the wave only pitches forward and steepens). The crest's peaking is held to what the vertices
  there can draw too (a crest at least twice their footprint wide; the tiles' vertices get further
  apart with the distance), so a 10 m wave's crest is at its sharpest within about 15 m and a plain
  cosine beyond 50 m; without that the vertices catch the narrow crest at odd phases and tear the
  surface into sharp facets.
- The swash: a square 128 m across round the camera (25 cm a cell; 64 m until 2026-11-12), moving
  with it in 8 m steps. It
  takes over from the shore's waves past where their lips have fallen: the shore's waves decide the
  water down to about half the depth where the swell breaks (at least 1 m), the simulation from
  about a quarter (at least 50 cm), a blend between (it follows the waves there, so the two meet
  smoothly). Outside the square (fading over its last 4 m) the water's edge is as without Surf.
- The sheet's edge (**Edge Softness**, **Edge Breakup**; 2026-11-24): as the sheet thins to nothing
  it loses water's look (its reflection and the bending of what's under it), so the water ends on
  the sand without a hard line. Under 2.5 cm deep it's as clear as air; from there it gains its look
  over **Edge Softness** metres more of depth (0.3 by default; 0: a hard edge; the band is widest on
  gently sloping sand, since it goes by depth). **Edge Breakup** (0 to 1, 0 by default: one even edge) makes the
  fade start deeper in some places than others (by up to the whole softness, following a pattern
  fixed to the ground at two sizes, 60 and 15 cm), so the edge reaches further up the beach here
  and fades out early there; 0: one even line. The camera's view only; only where Surf's thin water
  runs (128 m round the camera).
- The short waves (the wind's chop) ride on the sheet as deep as it is: none on dry sand, all once
  it's 30 cm deep.
- What counts as the beach: anything solid under the water, as for Shore Waves (rays straight down
  through the scene, again when the square moves, the scene changes, or every 2 seconds), passing
  closed things in the open air above the water as Shore Waves does; under something open underneath
  (a single-face pier deck) the sea lies calm at its level.
- The water seen is last frame's simulation (a frame behind the waves further out: unnoticeable at
  usual frame rates).
- Foam: carried by the water's flow while it's on the sheet; made where thin water rushes faster than
  about 30 cm a second. **Foam Lifetime** decides how long it lasts.
- Time: at most 6 steps a frame of 1/120 second each, so below 20 frames a second the water slows
  rather than shaking; it stands still while time does (the reference path tracer accumulating).
- **Wet Sand** (on by default, with Surf): the sand the water has run over stays wet after it drains
  away: darker (by up to about half, soaked), and for the first couple of seconds glossy with a
  film of water, drying over about twenty seconds, so each wave leaves a dark band behind its
  backwash. How wet depends on how much water lay there (soaked from 1.5 cm; less under less), so
  the band's edge follows the water's own and is soft where the water only just reached. The engine
  does it to any solid surface there, rocks and posts as well as the terrain,
  after their shaders (decision 0015), on ground bare or under a little water (the strip the backwash
  bares below the still waterline is the wettest; fading out by 30 cm deep, so the sea floor is left
  as it is), and only near the water's level (a branch over wet sand stays dry). Within the swash's
  square the wetness follows each wave; beyond it, on every beach the shore map knows (256 m round
  the camera), a damp strip along the waterline instead (darkest at the water, dry by about the
  height the waves run up to, from Swell Height; never the fresh gloss), the two blending over the
  square's last 4 m. Turn it off
  on the Water to see the sand dry (and to time it).
- **Cost**: the Stats' **Swash**: a few small passes a frame over a 256 x 256 grid (one each of
  its up to six steps), plus rays down over it when it's traced again; reading it where water is
  drawn. The curl: a little more of the shore's waves' work where water is drawn. Wet Sand: a
  small texture read for each solid surface the rays meet inside the square (Primary rays and the
  bounces).
- Limits: the sheet's motion isn't in the motion vectors yet (the denoisers and upscalers see it as
  still, so a fast sheet may smear a little); the lip is one
  smooth surface (no spray or tearing apart: spray is R5); it curls the same way everywhere (one
  shape, varying with the depth and the sets; a spilling breaker, which tumbles rather than
  plunges, isn't told apart yet); swells under about a metre break
  partly where the swash already decides the water, so their curl shows less (under half a metre,
  hardly at all).

### Spray and mist (Spray Amount)
*(Water realism R5, 2026-10-22.)* With **Spray Amount** above 0 (and **Shore Waves**, whose breaking
waves make it), the surf throws up a fine spray that hangs over it as a mist, carried by the wind and settling
over a few seconds. It's drawn as the fog is, so the sun and every light shine through it with
shadows: a bright haze over the breakers, glowing looking towards the sun.
- **Spray Amount** (0 to 4, 1 unless set): how much the breaking waves throw up; 0 none (and none of
  its cost).
- Where: made where the waves' lips curl over and fall, and over crests past breaking; kept over a
  square 64 m across round the camera, from just under the water up to 15 m above it (fading out
  over its last 4 m at the sides and top).
- How it moves: the wind carries it at about half its speed (the scene's Wind, or the Water's own,
  as for the chop), it falls slowly, spreads out, and fades to about a third in 3 seconds.
- How it looks: water drops scatter nearly all the light that meets them, mostly forwards; its
  colour is the light's.
- With the scene's **Fog**, it is drawn by the fog's grid, so only within the fog's **Max
  Distance**, at its **Quality**. With no Fog in the scene, the engine runs the fog's grid for the
  spray alone (no fog shows), out to the far side of the spray's square.
- **Cost**: the Stats' **Spray** (one small pass a frame over its grid), and, with no Fog in the
  scene, the fog's passes (the Stats' Fog rows).
- Limits: it doesn't dim the sun or shadow rays (it's thin); no single drops (that needs particles);
  not in the reference path tracer yet; only from breaking shore waves (not the open sea's whitecaps).
  It doesn't need Surf: with Surf off the waves don't curl over, but where they would, they still
  throw up spray.

### Wakes
*(2026-11-25.)* With **Wakes** on (it is by default), things moving through the water push it
about while the game is played: a Character wading or a Rigidbody floating by leaves a wake behind
it and rings that spread and die away over a few seconds. Something standing still makes none;
faster pushes more.
- **Where**: within about 25 m of the camera (a square 51 m across, 10 cm a cell, that follows it).
  Near the camera the water's shape itself moves (its vertices are close enough together there, so
  reflections and shadows follow); further out, and for the finest of it, only its shading.
- **What counts**: every Rigidbody and Character crossing the water's surface, the nearest 32. The
  box round each is what pushes, so a long thing turned 45 degrees pushes as its box does.
- **Its own layer**: it adds to the waves, the shore's waves and the surf; it changes none of them
  and none of them change it. It fades out where the water is under 30 cm deep and is gone under
  5 cm, so a beach's thin sheet is the surf's alone.
- **Foam**: where a wake churns the water (at the front of what's moving, and where the water closes
  in behind it) it makes the Water's own living foam, as much as **Wake Foam** says (0.5 by default; 0:
  none, the wake's shape alone; 1: thick white water at a walk), which then drifts, thins to lace and fades by
  **Foam Lifetime** like the rest, in your Foam Texture's pattern. The rings spreading away make none.
- **Not yet**: no spray from it; nothing in the editor outside Play (no physics runs
  there); only the simulated Water (not Water Simple).
- **Cost**: the Stats' **Wakes** row: nothing at all until something is in the water, then one to
  four small passes a frame until 8 seconds after the last thing left (estimated 0.05 to 0.2 ms on
  an RTX 5050 laptop; to measure), and a few reads of its map in the Water's shading. 1 MB of video
  memory. **Wakes** off: none of it.

### Light through the waves (Caustics)
*(Water realism R6, 2026-10-22.)* With **Caustics** on (and **Shore Waves**, whose map knows the
bottom's depths), the sun's light reaching anything under the simulated sea comes through its waves
as through a sheet of lenses: their crests gather the sun's rays together and their troughs spread
them, so the bottom of shallow water wears the bright, wavering net of light real shallows have,
moving with the waves.
- How: each frame the engine follows the sun's light down through the moving surface round the
  camera (a million rays over a square 32 m across, each bent where it enters the water) onto the
  bottom, and keeps a map of how much lands where (6 cm a texel), softened over a few frames. The
  light all of them bring is what flat water would let down, however the waves focus it.
- Where: on the bottom at its full strength; a rock's side or anything else under the water takes
  part of it, less the nearer the surface. Down to 10 m deep at full strength, fading out by 20 m.
  Outside the square (fading over its last 4 m), the light comes down evenly. A sloping bottom's
  own light (brighter facing the sun) is the shading's as without caustics: the net adds only the
  waves' part.
- Only the sun's light (only its rays come in parallel, to be focused: rays within its disc and half
  a degree round it); at most 8 times as bright as flat water's. In both renderers (the reference reads the same map).
- **Cost**: the Stats' **Caustics** (two passes a frame: the rays, and the map; up to about 0.5 ms on
  an RTX 5050 laptop by a long shallow shore), and a couple of reads of the map where the sun's light
  leaves the water on its way to something under it. Made from half the rays (each carrying twice
  the light; since 2026-11-10, about half the cost, no visible difference). Not made while none of its 32 m square round
  the camera (down to 20 m under the water) is in view, looking up or away, or high above it (kept
  as it was until it's seen again: nothing to pay for then).
- Limits: the bottom's depth is the shore map's (50 cm a texel: small bumps on the bottom don't
  change where the light lands); its light in the water itself (the shafts real shallows show) only
  in the reference path tracer, which samples the water at every depth (the real-time view's light
  in the water is taken at the surface); none under a curling lip's fold (light through it isn't
  followed); the net trails the waves by a couple of frames (it's softened over a few); only under
  the simulated sea.

## Water: the Water component
A **Water** component (Add Component >
Water, or Hierarchy > Create > Water) makes water
without any mesh of your own:
- **Mode Plane**: water Width by Length metres (times the entity's X and Z scale) centred on the
  entity, turned with it around the up axis; as many as you like (ponds, pools, lakes). Scaling or
  turning it makes the tiles again when you let go: the waves never stretch.
- **Mode Ocean** (the default since 2026-10-17): water to the horizon around the camera, level at the entity's height; one per
  scene. Real moving waves out to 128 m (rings of tiles, 8 m nearest, twice as big each ring;
  the Water shader's vertices take less of the smaller waves the further out they are, and where two
  rings meet the finer one's edge follows the coarser one's, so they meet without a seam),
  then coarser rings out to 16 km (one mesh of square tiles) whose waves are mostly in the shading. The rings step with the camera, a
  tile (8 m) at a time; the waves are the world's, so it doesn't show.
- **Shader**: **Water** (simulated: below; what a new Water starts with), **Water Simple** (a few
  waves you set by hand; a Water saved without a shader is this one), or a copy of either of your
  own; the Water **holds its settings itself** (decision 0006), shown
  under it, each a field of the component (overridable per instance), as the Sky's. Every tile is
  Per Instance.
- **Underwater Bounces**: how many times bounce light bounces on its way from what you see through
  the water (the seabed, rocks under the surface). **Global** (the default) follows Edit > Graphics Settings >
  Bounces; a number is never more than that: the list shows the numbers up to the global one, marked
  "(global)", and greys out the higher ones. Fewer is faster: the bounce light's new paths from
  under the water are shorter (Stats' "Bounce light"). Under water the light is dimmed by the water anyway, so the lost bounces show little;
  very shallow, clear water shows them most. With several Waters, the lowest set counts. It also
  counts for what's seen through solid glass. The real-time renderer only (not Reference); Stats'
  second line shows it when it's fewer than the global Bounces ("4 bounces (2 under water)").

### The simulated ocean (`simulated`)
A water shader
with `simulated` on its [Shader] line (model Transparent, with `deform`) gets waves the engine
simulates: thousands of waves summed from a measured wind spectrum (an FFT ocean: JONSWAP spectra,
each wave moving at its own speed, so the pattern never repeats), in three grids (cascades) of 512,
64 and 8 metres that share the wave lengths out, so no grid's repeat shows. Two seas add up:
- the **swell**, long regular waves from storms far away (the waves that roll in to a beach):
  **SwellHeight** (metres, crest to trough of the bigger waves; 0 none), **SwellLength** (metres
  between crests, 40 unless set; up to about 150, past which the biggest grid holds too few of them and its
  512 m repeat shows), **SwellDirection** (degrees the way they travel, as the Wind's: 0 towards +Z, 90
  towards +X);
- the **chop**, the local wind's short waves: from the scene's **Wind** (its direction, and its
  Strength as 1.5 m/s a unit) while the toggle **SceneWind** is on, else the shader's own
  **WindSpeed** (m/s) and **WindDirection**; **Fetch** (kilometres of open water the wind has blown
  over: more, bigger waves; 0.25 unless set, a bay's chop).

**Choppiness** (0 to 1.5) moves the water sideways towards the crests, sharpening them (and
flattening the troughs). The sea repeats every 1,000 seconds (each wave's speed rounded to fit, so
the time can wrap round without a jump). The engine
reads these by these property names (as it reads Haze for `atmosphere`), so a copy keeps them to keep
the sea; leaving one out uses its default. One sea per scene: several Waters on simulated shaders
share the first one's waves (the Console says so). It costs a few small FFTs a frame (the Stats'
**Ocean waves**), plus the moving surface's ray-tracing refit (the Deform rows), as Water Simple's waves do.
The starting waves are made on the GPU whenever a setting or the wind changes, so the wind can
change every frame (from a project's code while playing); while it does, the Stats' Ocean waves row
includes making them. Each wave keeps its random start, so the sea keeps its pattern as its waves
grow or turn; a small change of the wind keeps the motion vectors' history, a jump in another
setting starts the sea afresh.

The shader reads the sea with `surface/Ocean.hlsli` (every surface shader has it). The engine owns
the simulations (the waves, the shore map, the living foam, the swash, the spray); these functions
read their results where a shader wants them, so a copy of the Water shader, or a water shader of
your own, can use them however it likes: restyle the water, scale or add to the waves, colour or
roughen it by its foam, or treat the surf differently. (Change the waves' shape only for the look:
the foam, swash and spray follow the engine's own waves.) Every one, with its full description, is
in the reference's **Shader functions** part (Help > Documentation).
- Moving the water, in `Deform`:
  - `float3 OceanOffset(float2 position, float time, float footprint)`: how the point of still water
    at `position` (x, z) moves (x, up, z): the open sea's waves, the shore's (with their breaking
    curl, while Surf is on) and the swash's water. Pass the Deform's `input.time` (this frame's or
    last frame's waves, so motion vectors follow them); `footprint` about twice the vertices'
    spacing (waves shorter than that would make the vertices jump about, so they're left to the
    shading).
  - `float3 OceanRingOffset(float2 position, float time)`: the same for an Ocean's rings of tiles,
    at each ring's own detail, the rings meeting without a crack (what the Water shader uses);
    `float2 OceanRingCentre()` (x 1e30 or more: no rings, a Plane) and `float
    OceanRingFootprint(float distance)` say where the rings are and their detail.
  - `MoveInWorld` (`surface/Surface.hlsli`) then moves the vertex and gives it the normal.
- Shading it, in `Surface`:
  - The functions below want the still water's point the pixel's water came from. The Water shader
    keeps it per vertex: its `Deform` sets `v.uv = input.worldPosition.xz`, and its `Surface` reads
    `input.uv`: exact and cheap. Without that, `float2 OceanRestPosition(float2 position, float
    footprint)` searches for it from where the pixel is (the waves slide points sideways: two steps
    of `OceanOffset`), and `float2 OceanRestPositionSettling(float2 position, float footprint, out
    float unsettled)` also says how surely it found it (large where a breaking lip folds over and
    more than one point lands there).
  - `void OceanSurface(float2 position, float footprint, out float3 normal, out float fold)`: the
    surface's normal and its **fold** (1 flat, towards 0 and below where the waves bunch the surface
    together: crests about to break). `void OceanSurfaceCurl(..., out float curl)` adds how much the
    point is part of a curling lip (0 to 1), where the normal is the folded surface's own.
  - The sun's glitter: far off, the waves too small for a pixel to show are averaged away (no
    shimmer), but their slopes still spread the sun's reflection into the long glitter path on the
    sea. The engine does this itself for every `simulated` shader: where the camera sees the water,
    the sun's reflection is the average of all the small facets a pixel covers (Cox and Munk's sun
    glitter), and the sky's reflection too (nine fixed facets, each with its own Fresnel: far water
    darker than the horizon's sky, as at sea), smooth and never noisy, from the slopes it keeps, the
    capillary ripples shorter than the simulation's waves included (from the wind: none in calm air).
    `float OceanFootprint(SurfaceInput input)` is the footprint to read the waves at: between the
    pixel's width across the view and its length along it at a grazing angle (`SurfaceFootprint`
    takes the longer, which smooths far water flat), times `float OceanDetailScale()`. The camera's
    view reads them by both at once since 2026-11-13 (`float4 OceanFootprintAxes(SurfaceInput
    input)`, set in `s_OceanFootprintAxes` around `OceanSurfaceCurl`: the texture unit's anisotropic
    filtering, smoothed along the view by the rendered pixel's whole length, whatever the Wave
    Detail, and across it by the pixel's width times `OceanDetailScale`, so the ripples don't swim
    while the camera rises or falls and the crests across the view stay); the rest of the
    footprint's uses keep the even one. `OceanDetailScale` comes from the
    Water's **WaveDetail** (0 to 1, 0.5 by default): at 1 every wave at every distance (each pixel a
    real facet: the frames add up the sun's flashes into its glitter path, as the Reference renderer
    shows it, at the price of some shimmer far off in motion, and a little more for the rays), at 0
    only what a pixel can hold (no shimmer; the rest goes into the averaged glitter). With the
    Water's **Glints** on (the default), the glitter near the camera is separate sparks rather than
    the average: the facets catching the sun (ripples about a centimetre across, so near the camera a
    spark covers several pixels, a soft round dot where it covers three or more each way, and far off many share one) are counted in small patches fixed to the water, a
    new count about eight times a second, each fading into the next, so a spark stays on the water
    rather than flickering with the frames; far off, where a pixel covers hundreds, the count is
    the average and the path is smooth. On average they add up to the same light. `bool
    OceanGlints()` says whether it's on. Cost: a little more where the sun's path is seen (the
    Stats' Primary rays, G-buffer; turn Glints off to compare). `float3 OceanUnseenSlopes(float2 position, float
    footprint)` gives those slopes'
    covariance (x x, z z, x z) there (near the camera almost none; far off about 0.03 to 0.06, more
    with more wind), for a shader that wants them (to roughen something by how choppy the sea is
    far off).
  - `float OceanFoam(float2 position)`: how much living foam the water holds there (0 none, 1
    covered, up to 4), and `float2 OceanFoamDrift()`, how far the water has drifted (to lay a foam
    pattern on it so it drifts with the foam). `float FoamCover(float foam, float detail)`
    (`water/Foam.h`) turns an amount and a pattern (0 to 1: `FoamDetail`, or your texture) into how
    much of the surface is covered, thinning foam turning to lace. `float OceanWhitewater(float2
    position)`: the whitewater's thickness there (metres; R8d: thick foam standing on the water as a
    roll, from the swell's amplitude; 0 where it's lace), and `float2 OceanWhitewaterSlope(float2
    position, float footprint)` its slope, for a Deform that raises the surface by it, as the Water
    shader's does.
  - `float OceanWake(float2 position)`: how far the water stands above or below its place there
    (metres; x and z in the world) because of what moved through it (Wakes), 0 where there's none;
    `float2 OceanWakeSlope(float2 position, float footprint)` its slope. A Deform adds the first to
    its height and a Surface the second to its normal, as the Water shader's do.
  - `float OceanSurfShare(float2 position)`: how much of the water there is surf (0 to 1: where the
    waves break and run up the beach), for treating the surf's foam differently.
  - `float OceanBreakingDepth()`: how deep the water is where the swell first breaks (0: Surf off).
  - `float OceanCaustics(float3 position, float3 towardsLight)`: the caustics' gain of the sun's
    light at a world position under the sea (1: flat water's; for any other light, 1). The engine
    already applies it to the sun's light reaching under the sea, so a shader needn't.
  - `float SurfaceFootprint(SurfaceInput input)`: metres a pixel covers at the surface, so waves too
    small for it are averaged away (no shimmer far off). `bool OceanOn()`: whether there is a sea now.

- The tiles are the engine's (never saved in the scene, not in the Hierarchy); clicking the water
  selects its Water. A big Plane's squares grow past 10 cm (at most 160,000 a Plane, for memory).

## Terrain shaders (`terrain`)
A Terrain component's ground
comes from its **Layers**, each a set of textures and numbers; a shader with `terrain` on its
[Shader] line gets them all, filled in by the engine, so the shader decides only how they come
together. The library's Terrain is the whole of it:

```hlsl
// [Shader] name "Terrain" id "..." model Standard terrain
// [Property] float SlopeSharpness = 4 range(1, 16) "Slope Sharpness"
// [Property] toggle UseParallax = true "Parallax"

void Surface(SurfaceInput input, inout SurfaceOutput o)
{
    TerrainSurface(input, TerrainLayers, SlopeSharpness, UseParallax, o);
}
```

- `TerrainLayers` is the layers (named by the engine for a `terrain` shader); `TerrainSurface`
  (`surface/Terrain.hlsli`, available to every shader) stacks them and fills in the output. A
  copy can change what it does: read a layer with `ReadTerrainLayer(TerrainLayers, i)` (its
  `color`, `normal`, `orm`, `height` and `weight` textures, `tiling`, `heightBlend`,
  `parallaxDepth`), and use `TerrainProjections`, `TerrainSample`, `TerrainNormal`,
  `TerrainWeight` and `TerrainCover` as `TerrainSurface` does.
- How the layers come together (the Terrain shader): layer 0 covers the whole terrain; each layer
  after it covers the ones before where its **Weight Map** is white, as Photoshop's or Gaea's
  layers. Where it meets them, its **Height Map** decides with **Height Blend**: its high parts
  (stones, ridges) show first, so rock pokes through dirt instead of fading into it (without a
  height map it crossfades). Textures are laid on in metres (**Tiling**) in the terrain's own
  space (they stay put when the terrain moves), from above, and from the sides on steep slopes
  (triplanar, so cliffs don't stretch). **Parallax Depth** carves the blended height of the (at
  most four) layers that show most, from above, for what the camera sees directly.
- Seen from above, the terrain's images (heightmap, weight maps) lie with +X to the right and -Z
  up: the engine is right-handed, so +Z runs down the screen.
- The engine adds the layers' properties after the shader's own: `LayerCount`, `TerrainWidth`,
  `TerrainLength`, then for each of 8 layers `Layer<n>ColorMap`, `NormalMap`, `RoughnessMap`,
  `HeightMap`, `WeightMap`, `Tiling`, `HeightBlend`, `ParallaxDepth`, `MetallicMap` (Roughness,
  Height and Metallic single-value maps: read them with `TextureChannel`, and `SameTexture` to read
  roughness and metallic once when they share a texture, as packed ones do). They aren't in the
  Inspector (the Terrain's Layers list sets them), and a `terrain` shader's own properties can't
  start with `Layer`. A terrain draws 8 layers at most.
- Cost: for what the camera sees, each layer that shows at a point reads its weight and height
  maps and its colour, roughness (and metallic, one read when packed) and normal maps, once per projection (one on gentle ground, two or
  three on slopes). Bounces (`cameraRay` false) read three textures per showing layer, through one
  projection. The loops stay loops, so the shader adds little code to the passes every surface
  shader shares (a big unrolled first version made every pass slower to compile and run: the author's
  T1 check, 2026-10-17).

## Hot reload and errors
- **Saving** a project shader compiles again (a save during a compile waits for it, then compiles
  once more). The viewport switches to the new version between frames.
- **A mistake** goes to the Console as `Shaders: Shaders/Rock.surface.hlsl, line 14: use of
  undeclared identifier 'Roughnes'`, and to the shader's Inspector (select it in the Explorer).
  A header mistake ("line 3: a range is range(min, max)") is caught before compiling; that shader
  is left out and the rest compile.
- **Meanwhile** the last version that compiled keeps running: nothing goes black. A material
  whose shader isn't compiled (yet, or any more) draws as Standard with its values, and says so in
  its Shader list.
- The shader's Inspector shows whether it compiled, its name and shading model, and its
  properties, with **Open in Text Editor**.

## Coming from other engines *(to come)*
What maps across (graphs, master stack, material types, keywords) and what doesn't (vertex
stage, screen-space nodes, custom lighting).

## Performance *(to come)*
What costs at every bounce, and how to keep a shader cheap.
