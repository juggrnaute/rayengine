# 0004: Surface shaders, and how they reach the renderer

Status: **accepted** by the author, 2026-10-14 (proposed by Claude the same day; foliage and `Deform`
added from his questions). Background: spec 03,
"Shaders are HLSL files in the project" (the author's direction and the five points he agreed to,
2026-10-13); plan: `docs/plans/master-shaders.md`.

Two choices here are hard to reverse once projects have shaders in them: **what a shader file
looks like** (the contract every shader in every project is written against), and **how shaders
are compiled into the renderer**. The first is the one that matters most: if it stays the same,
the second can change later without anyone rewriting a shader.

## 1. The surface contract (what a shader is)

A shader is one HLSL file, `<Name>.surface.hlsl`, that works out a surface's inputs at a point.
It never lights anything: the engine's lighting (the BRDF, ReSTIR DI and PT, the denoisers'
inputs, the reference path tracer, the fog's shadow rays) is the same for every shader.

```hlsl
// Rock.surface.hlsl
// [Shader] name "Rock" model Standard
// [Property] texture BaseColorMap "Base Color" srgb
// [Property] texture OrmMap "Occlusion Roughness Metallic"
// [Property] texture NormalMap "Normal" normal
// [Property] float RoughnessScale = 1.0 range(0, 2) "Roughness Scale"
// [Property] color Tint = (1, 1, 1) "Tint"

void Surface(SurfaceInput input, inout SurfaceOutput o)
{
    const float4 orm = SampleTexture(OrmMap, input);
    o.baseColor = SampleTexture(BaseColorMap, input).rgb * Tint;
    o.roughness = saturate(orm.g * RoughnessScale);
    o.metallic = orm.b;
    o.normal = SampleNormal(NormalMap, input);
}
```

- **The header** (`[Shader]`, `[Property]` lines in comments) names the shader, its shading model,
  and its properties: textures, numbers (with range), colours, switches, with defaults and labels.
  The material Inspector is generated from it, as component reflection does for components; a
  material file stores the shader's GUID and its property values. In comments so the file stays
  plain HLSL that any editor highlights, and so the engine reads it without compiling it.
- **`SurfaceInput`**: the hit's position, normals (geometric, shading), tangent frame, UVs, vertex
  colour, the ray's direction, whether it's the primary hit or a bounce, and the ray's footprint
  (for texture filtering). **`SurfaceOutput`**: base colour, roughness, metallic, specular,
  normal, emission, opacity, and the shading model's own extras (Transparent: transmission colour,
  IOR, absorption distance; Translucent: how much light goes through). Defaults are filled in
  first, so a shader sets only what it needs.
- **Textures only through the engine's helpers** (`SampleTexture`, `SampleNormal`): a ray has no
  screen derivatives, so the helpers pick the mip level from the ray's footprint (ray cones).
  Calling `.Sample` directly doesn't compile.
- **Optional `Opacity(SurfaceInput) -> float`** for cutout: a small function shadow and bounce
  rays call at every candidate hit, so it should be cheap (usually one texture read).
- **Shading models** (Standard; Transparent, light through glass and liquids; Translucent, light
  through thin surfaces such as leaves; later Cloth, Hair, Eye and Subsurface) belong to the engine,
  because every part of the lighting must handle them. Cutout isn't a shading model, only the
  `Opacity` function on any of them. A new shader is a project's business; a new shading model is
  engine work. (2026-10-14: foliage is a shader written on top of a shading model, as in
  Unity; so the library has a shader on the Translucent model, with cutout and tint variation,
  named Translucent since it serves leaves, paper and cloth alike (renamed from Foliage the same
  day); a Foliage shader with wind builds on it later, and anyone can write their own on the
  same model.)
- **An optional `Deform` function, reserved now, built with the grass item.** In a rasterizer a
  vertex shader moves vertices on the way to the screen for almost nothing; in a path tracer every
  ray (camera, shadows, bounces, reflections) must agree on where a surface is, so moving vertices
  means rebuilding that mesh's ray tracing structure each frame. `Deform` would run in a pass
  before the rays, and only meshes whose shader has one pay for it, so a foliage shader can hold
  its own wind (2026-10-14, asked whether a vertex stage was possible). **Built and
  accepted (Deform plan D0 to D6, 2026-10-16):** `deform` and `Deform(inout DeformVertex v,
  DeformInput input)` in the mesh's space, with `lean` and `Lean(LeanInput)` for tilting whole
  instances; shared copies or Per Instance by the material; the inputs (`uv`, `worldPosition`,
  `time`, `wind`, `phase`, `objectToWorld`, `worldToObject`) can grow but not change
  (`docs/shaders.md`, "Moving in the wind" and "Moving vertices"; costs in
  `docs/research/deform.md`).

The built-in library (Standard, Transparent, Translucent, and so on; Clear Coat and emission are
features of a shader, not shaders, 2026-10-14; the full list of
shading models and shaders is in spec 03, approved 2026-10-14) ships with the
engine, read-only, in the same form; Duplicate copies one into the project to change (spec 03,
point 3). In Unity Shader Graph's terms: `SurfaceOutput` is the master stack's inputs, a shading
model is the target and material type, a `.surface.hlsl` file is a shader graph, and the library
is the set of graphs one starts from or duplicates.

## 2. How shaders reach the renderer

The renderer's passes trace rays with inline ray queries in compute shaders (`RayQuery`:
`PathTrace.hlsl`, `GBufferInitial.hlsl`, ReSTIR PT's passes, the fog's shadow rays). Surfaces are
evaluated in one place, `GetSurfaceHit` (`shaders/SceneAccess.hlsli`).

**Option A (recommended): a generated switch.** When a project opens, and when a shader file is
saved, the engine writes one HLSL file that includes every shader the project uses (renamed so
they don't collide) and a `switch (shaderIndex)` that calls the right one, and compiles the passes
that evaluate surfaces against it, at runtime, with DXC (shipped beside the editor; its licence
allows it). Materials carry their shader's index. Errors go to the Console with the shader's file
and line; the old passes keep running until the new ones compile.
- Fits the renderer as it is: one function changes (`GetSurfaceHit`), no pass is restructured.
- Hot reload costs a recompile of the surface-evaluating passes: a few seconds, measured first.
- Cost at run time: rays that hit different shaders in the same group wait on each other
  (divergence). Fine for dozens of shaders; to be measured with a scene of many.

**Option B: DirectX ray tracing pipelines**, one hit group per shader, a shader table per scene,
and Shader Execution Reordering on newer GPUs (which regroups rays by shader). The way large
engines scale to thousands of materials, and the faster hot reload (one shader compiles alone).
But every pass changes from inline queries to ray generation and hit shaders, ReSTIR's passes
included, in both D3D12 and Vulkan; much more work before the first shader runs.

**Recommendation: A now, written so B stays open.** The contract above is identical under both:
`Surface` and `Opacity` become a hit group's closest-hit and any-hit shaders in B. If divergence
shows in a scene of many shaders (measured), B is a renderer change, not a change to anyone's
shaders.

**Update, 2026-10-30: option B adopted for real-time bounce light** ("no desktop access for a
month, would rather not wait"). Measured on the author's laptop (RTX 5050): ReSTIR PT's three path passes
through a ray tracing pipeline, each surface by its own shader's hit group, took 7.47 ms against the
compute versions' 10.4 (28% less), the frame 23.0 ms against 26.3, nothing different to see; the
reference, 18% faster in his terrain scene. Not from divergence, as this record expected, but from
registers: a compute shader holding every surface shader is given registers for the heaviest
everywhere, so fewer rays run at once (docs/plans/master-shaders.md, B0). The pipeline is made at start
(about half a second) and is the default; the compute versions stay as the fallback where a GPU or
driver can't make it, and as View > Debug > Measurements > Bounce Light Through Compute Shaders. Not
yet measured on the desktop's RTX 4070 SUPER (expected to gain, maybe less). The camera's pass
followed the same day (5.28 to 4.0 ms on the laptop; a pipeline of its own, `lighting/GBufferDxr.hlsl`). The other passes holding
every surface shader (the camera's pass, the reflection layer, PTShade, the fog in reflections) may
follow, measured each; Shader Execution Reordering then went on top (`MaybeReorderThread` in the ray
generation shaders): the frame 22.0 to 20.5 ms on the laptop, the default since 2026-10-30.

## Not decided here
- The exact property syntax beyond the example (enums, texture defaults like "white", hidden
  properties) settles in the first steps of the plan.
- Where the read-only library lives on disk (beside the editor, mounted in the Explorer as
  "Engine Shaders", like Unity's Packages).
