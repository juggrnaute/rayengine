# Decision 0025: volume shaders

Status: **agreed**, 2026-12-22 ("OK, go ahead"); step 1, the Fog's Shader, first. He asked for them the same day ("full volume shader does sound useful,
yes. added to list"; "Work on volume shaders"). First named in the backlog, 2026-11: "Volume Shader contract (custom
fog, smoke and clouds as a density function) - possible?"

**Patchy Mist is now called Mist** (2026-12-22: "as an example of a volume shader its fine. Maybe just call it mist?").

## Context

The engine draws three kinds of volume today:

- **Fog**: even, with a base and a maximum height and a colour. Lit in a grid shaped to the view (cells about 8 pixels
  across), every light reaching it.
- **Smoke** (Particles Soft): soft balls added into one box of 96 cells a side, shared by all the smoke in view. Each
  pixel's ray is stepped through the box. It shadows itself and the scene, and the Reference renderer draws it.
- **Clouds**: a project can write their shape, but only in the sky's layer.

What none of them does is a shape of one's own: mist lying in a hollow with holes and wisps, a sandstorm's front, a
glowing portal, or smoke worked out by a project's compute shader. Unlike a light's pattern (light shaders, dropped
2026-12-22: real geometry does it here), there is no surface to model instead.

The idea is old: a density function in a volume is how film renderers do it, and Unreal has it as volume materials.

## Decision

2026-12-22: "I think volume shaders should be more general, rather than patchy fog"; then "OK, go ahead". The first
draft gave the Fog component patchiness settings. Instead there is one new kind of shader, used in two places.

### 1. A Volume shader says what is at a point; the engine does the rest

```hlsl
// [Shader] name "Patchy Mist" model Volume animated
// [Property] float PatchSize = 12 range(1, 200) "Patch Size (m)"

void Volume(VolumeInput input, inout VolumeOutput o)
{
    const float patches = FractalNoise3D(input.position / PatchSize, 3, input.footprint / PatchSize);
    o.density = input.density * smoothstep(0.3, 0.7, patches) * 2.0;
}
```

- **Given**: `position` (world, metres), `density` and `color` (what the component has there: a Fog's own thickness and
  colour), `time`, and `footprint` (how much space the answer stands for: detail finer than that only shimmers). It
  isn't given the camera: a volume that depended on it would be wrong in mirrors and shadows.
- **Gives**: `density` (how much light each metre takes out), `color` (the share it scatters), `emission` (a glow).
  Each starts as what the component has, so an empty function changes nothing.
- The engine lights it, shadows it and draws it. **Reads** compute shaders with `ComputeTexture` and `ComputeBuffer`.

### 2. On the Fog component: Shader, None until one is picked

The whole scene's fog, worked out once for each cell of the fog's grid (soft, large shapes). With **None** the pass
doesn't run, and the picture is the same, number for number. The library has one to start from, **Patchy Mist**.

- One new pass (`fog/FogVolume.hlsl`) runs the shader and keeps its answers in two grids; the fog's own passes read
  them. The project's code is in that pass and the Reference renderer's, nowhere else.
- The Reference runs the shader itself along each path, rather than reading the grid, so it stays a check on it.
- Real time uses it inside the fog's Max Distance, in what the camera sees directly. Past Max Distance, in mirrors, and
  for light on its way to surfaces, the fog is the component's own.

### 3. On a Volume component: a box of its own (built 2026-12-23)

A box (the object's position, rotation and scale), its Shader and settings, **Detail** (cells along the longest side:
48, 96 or 128), **Edge Fade**, and a **Max Distance** past which it is neither filled nor drawn. Its shader is also given
`local` (0 to 1 across the box). Each has a grid of its own, filled by a compute pass that runs its shader, and drawn,
lit and shadowed as smoke is. The parts that do that read one box today and would read a short list, smoke's among
them: **at most 8 in view**, the nearest first. Memory: about 7 MB a volume at 96 cells a side, 17 MB at 128.

## What it costs

Estimates, from smoke's own; nothing is measured yet:

- **Filling**: 0.1 to 0.3 ms each animated volume at 96 cells, more for heavy noise.
- **Drawing**: 0.3 to 0.5 ms for one covering a third of a 1080p picture (smoke's estimate; the author measured 0.12 ms for
  one view of a campfire). **A volume that fills the screen, or several behind one another, could pass 1 ms.** That is
  the main risk.
- **Shadows** on surfaces: up to 0.3 ms where light rays cross it.
- **On the Fog**: the shader once for each cell the camera can see, 0.1 to 0.4 ms at High for a few octaves of noise.
  The Stats row is "Fog: its shader". None: nothing.

The Fog's has **No Fog Shader** in Measurements; the boxes will have **No Volumes**. For a game's settings: Detail and the most steps.

## What it can't do

- **Fine detail in a big box.** A 100 m box at 96 cells has cells of a metre. Wide mist belongs on the Fog; Volume boxes
  are for things up to about 20 m. Adding fine detail as each pixel is drawn (as film and cloud renderers do) is
  possible later, but puts the project's code in the renderer's largest pass.
- **Glow on the Fog's Shader** is seen but lights nothing: on a Volume it does (step 3).
- **Bounce light** into a volume: as smoke, it is lit by the lights and the sky directly.

## Steps

1. **V1**: `model Volume`, the Fog's Shader, Patchy Mist, in both renderers.
2. **V2** (built 2026-12-23): the Volume component, several boxes drawn, the guide with two recipes (swamp mist, a portal). As built:
   - `render/SceneVolumes` picks the boxes (at most 8: those in view first, then the nearest) and places them one after another along
     the depth of one RGBA16F 3D texture; a second one holds glow, only while a shader sets `emission`. `render/VolumePass` runs
     `fog/VolumeFill.hlsl` for each box that changed or whose shader moves. A scene without Volumes pays a count check.
   - Smoke keeps its own box. The passes that look through smoke look through the Volumes as well (`fog/VolumeBoxes.hlsli`), and
     merge the two along the ray, nearest first.
   - Light on them comes from the fog's grid, lit at the cells they touch; a scene with no Fog gets the grid without the fog, as
     smoke does. So shadows inside a volume are as fine as the fog's cells, coarser than its shape.
   - Light scatters on and on inside pale mist, and smoke's code counts the first time only: that left it 40% dimmer than the Reference. The
     grid's cells in a Volume get the rest from the usual closed form, 1 / (1 - color x (1 - P)), P the chance that light escapes, looked for
     in four directions (`VolumesScatteredAgain`; the form is the sky's, after Hillaire 2020). Measured on the software renderer
     against the Reference, sun and sky: pale mist 2 to 9% bright, thin wisps by the ground 15% dim, the ground in its shadow 20% dim (the
     light a volume throws on what's round it isn't counted). Smoke is as it was.
   - The Reference reads the same cells (it doesn't run the shader itself, as it does for the Fog): it checks the light, not the shape.
   - "How do you see the extents of the box": outlined in the Scene view, with an inner box where Edge Fade ends; no
     dragging of its faces yet (the scale gizmo does it).
3. **Glow that lights the room** (built 2026-12-23; "Glow sounds epic I kind of want to see it"). In real time only: the
   Reference meets the glow along its paths. As built:
   - `fog/VolumeLights.hlsl` splits each glowing box into about cubes, 4 along its longest side (at most 64), and adds each one's glow up
     into a sphere light: its place the glow's middle, its radius the glow's spread. They go last in the light list, as glowing
     particles' do (`PathTraceSettings::glowLights`), so they are picked, shadowed and dimmed by smoke as any light. (Many small
     lights for a spread-out one: Keller's Instant Radiosity, 1997, for bounce light; the particles' lights here.)
   - Every frame, with the power table after it, only while a box glows and has **Lights the Scene** on.
   - Measured on the software renderer, no denoiser, a portal the only light: the floor and walls within about 5 to 10% of
     the Reference. Mist round it 20 to 35% dim: light that spreads sideways through mist isn't counted.
   - Particles stay the choice for torches and campfires (cheaper); a flame Volume is for close or big ones, and for what isn't fire.
4. **V3**: 3D textures in compute shaders (`[Texture] Smoke rgba16f 64 64 64`; today they are flat), so a project's
   smoke simulation becomes a Volume. The recipe: smoke that curls round the player.

## Considered

- **Patchiness settings on the Fog component** (the first draft): one look only, and nobody could write another.
- **Into the smoke's one shared box**: least work, but everything in view would share 96 cells a side, so a second volume
  far away would blur the first.
- **Only in the fog's grid**: smoke tried it and it was blocky (`docs/plans/particles.md`, P3).
- **The shader run at each step of each pixel's ray**: the sharpest, but every light ray would run it too, and a slow
  noise would cost the whole frame.

## For the author

Is at most 8 boxes in view, each up to about 20 m, enough for what you have in mind? (Step 2.)
