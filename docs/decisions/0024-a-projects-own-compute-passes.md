# Decision 0024: a project's own compute passes

Status: **accepted** by the author, 2026-12-21 ("ok, go ahead"); Phase 1 built the same day (branch `compute-passes`); Phase 2 the same day (branch `compute-passes-2`), without After lighting (below), run by the author ("scanner looks epic"); Phase 3 the same day (branch `compute-passes-3`). 2026-12-21: "Go ahead with
compute shaders ... Would be good to have a compute shader recipe in the docs reference." The direction: spec 05,
"Extensibility: add-ons and the user's own GPU work", item 1.

## Context

A project can already write shaders the engine runs for it: surfaces, the sky, clouds, particles, decals, a Post
effect over the finished picture (`docs/shaders.md`). Each is a function the engine calls inside one of its own
passes. What a project can't do is run GPU work of its own: a simulation that keeps state from frame to frame (a
heightfield of water, cloth, a reaction-diffusion pattern, a crowd), a texture it makes each frame (a map, a mask, a
trail), or ray casts against the scene in bulk. The engine's own water (`shaders/water/Ocean.hlsl`) is the kind of
thing meant: several compute kernels a frame, in order, with groupshared memory, on textures that persist, read
afterwards by the water's surface shader. If a project could write that, it could write most things.

This is a contract others will build on: once projects are written against it, a change breaks them. So it is
decided here, on paper, before building.

## Decision (proposed)

### A Compute shader is a shader file like the others

A file ending `.surface.hlsl` in the project's `Assets` with `model Compute`, compiled by the editor with the
project's other shaders (the same ShaderMake and DXC, into `Cache/Shaders/`, the same stamps and the same background
compile and switch-over). So everything that already holds for a project's shaders holds for these: no editor
rebuild, a save recompiles only what changed, a game build carries them compiled for DirectX 12 and Vulkan, and the
Mac backend (decision 0023) gets them with its own compile flag like every other shader, with nothing added for it.

Unlike the other models, a Compute shader isn't a function called from inside an engine pass: each of its kernels is
compiled into a compute program of its own (one per kernel, beside the project's per-shader ray tracing pieces), so
it can have its own thread group size and groupshared memory.

### Its header declares its kernels and its resources; the engine owns the resources

```hlsl
// [Shader] name "Ripples" model Compute
// [Texture] Height rg16f 512 512                // two heights: now and a frame ago
// [Kernel] Splash over Height once              // when the pass starts (and when its settings change)
// [Kernel] Step over Height threads 8 8         // every frame, one thread a texel
// [Property] float Damping = 0.98 "Damping"
```

- **Resources** (`[Texture]`, `[Buffer]`) are made by the engine, kept from frame to frame, sized by the header
  (a fixed size, or `screen` for the picture's size, remade when it changes), counted in the Memory list, and cleared
  to zero when made. A kernel reads and writes them by name. Project code never creates GPU objects.
- **Kernels** run in the order listed, with a barrier between each, over a texture's texels, a buffer's elements,
  the screen's pixels or a count (`over 1024`). `once` runs a kernel only when the pass starts or its settings
  change (the ocean's start). Thread group size by `threads`, else 64 (8 by 8 for 2D): the thread's place, the
  grid's size and the group's are in `ComputeInput`.
- **Properties** work as on every other model: settings on the component, overridable per scene, read by name.
- **Time**: `ComputeInput.time` and `deltaTime`, the game's (paused when the game is).

### A Compute Pass component runs it, at a named point of the frame

A **Compute Pass** component picks the shader, holds its settings and says **when** it runs. The points (first set;
more only where a real case needs one):

| When | Runs | Can read |
|---|---|---|
| **Before rendering** | before anything is drawn: simulations | its resources, other passes' resources, the scene (rays) |
| ~~**After lighting**~~ | dropped in Phase 2 (below) | |
| **Before post** | after denoising and upscaling, before exposure and tone mapping | as above, plus the denoised picture (light, not 0 to 1), and may write it |
| **After post** | after the engine's post effects, before the project's Post shader and the game's UI | as above, plus the finished picture (0 to 1, as shown), and may write it |

**After lighting dropped** (Phase 2, 2026-12-21): there is no one picture between lighting and denoising to hand a
pass. The plugin denoiser (DLSS) takes the lighting's separate images (diffuse, specular, their guides) before they
are put together; RayDenoiser takes the put-together picture and enlarges it as it cleans; both inside
`LightingPass::Render`. A pass there would see a different thing per denoiser, at the render size, noisy. Before
post gives the same denoised picture whichever denoiser ran, plus the frame's G-buffer (position, normal) at the
render size. Brought back only for a real case that needs the noisy light.

After post is for what a Post shader can't do in one call a pixel: blurs and filters in several passes, groupshared
memory, the picture's averages or histogram (a game that reacts to how bright the screen is); a Post shader reads
its results by name. 2026-12-21: "does after post make any sense". Several passes at one point run in the order of their components in the scene. A disabled component runs nothing.
Its GameObject's transform is available to its kernels (a simulation that follows an object).

### What kernels reach

- **The scene by rays**: `TraceScene(origin, direction, maxDistance)`, a ray query against the same acceleration
  structure the renderer uses, returning distance, the instance and the surface's normal. Shadows, line of sight,
  probes, a heightfield that knows where the ground is.
- **Other passes' resources by name**, and **surface, sky, clouds, particles and Post shaders read them too**:
  `ComputeTexture(Height)` in a surface shader samples the Ripples pass's texture (all the project's shaders are
  compiled together, so the names are known). This is how a simulation is seen: the water's surface shader reads
  its height and slopes, as the engine's water does today.
- **The frame's images** at the points that have them (depth, normals, motion, the lit or denoised picture).
- Not in the first version: writing the scene's geometry (meshes a pass makes, drawn and ray traced: Phase 4),
  dispatching from game code (Phase 3).

### Game code talks to it through the component

Project code sets a pass's settings like any component's (`ray::ComputePass`), turns it on and off, and can **read
a resource back** (`ReadBack("Height")`): the data arrives a frame or two later, never stalling the frame.
That is enough for gameplay that depends on a simulation (a boat that floats on the simulated water, a score from a
paint mask), and keeps the GPU's timing out of game code.

### Costs and safety

- Each pass is a Stats row of its own (its name), and View > Debug > Measurements > **No Compute Passes** turns all
  of them off to compare. Frame time is the project's to spend: the engine reports it, it doesn't cap it.
- Staying inside a resource is the kernel's job (a thread past the grid's edge returns early; the recipe shows it).
  A pass whose shader fails to compile doesn't run, and the Console says why, as for any shader.
- A Compute shader with an infinite loop can hang the GPU, as one can in any engine that runs user compute: the
  docs say so; the driver resets the device and the editor reports it.

Only this header form for now (2026-12-21: "I agree header based form is fine"); a raw form with its
own C++ dispatch stays under Considered.

### Versioning

The contract is the header's words, `ComputeInput`, the library functions (`TraceScene`, `ComputeTexture`, ...)
and `ray::ComputePass`. Each is added to, never changed: a new need gets a new word or function. If one must
change, the old form keeps working for a release with a Console warning naming the new one.

## Phases

1. **Simulations**: `model Compute`, kernels with `over`, `threads`, `once`; textures and buffers; Before rendering;
   `ComputeTexture` in the other shaders; Stats rows and the switch; the recipe in `docs/shaders.md` ("Compute
   shaders", with a complete example) and so in the reference page. **The test**: a heightfield water ripple
   simulation, written only as a project's shader, read by a surface shader, in the docs as the recipe.
2. **The frame and the scene**: Before post and After post with the frame's images; `TraceScene`. **Built**
   2026-12-21: the component's `when`; `FrameSurfaceAt`, `PictureSize`, `ReadPicture`, `WritePicture`, `TraceScene`
   (an inline ray query against the scene's TLAS: last frame's Before rendering; the triangle's normal, cut-outs as
   whole triangles); `ComputeInput.camera`. The two later points run in the final picture only, Before post not in
   the reference renderer (its picture is a running average). The recipe: a scanner pulse (Before post, rays for
   what it lights). Not in it: the frame's motion vectors.
3. **Game code**: `ray::ComputePass`, `ReadBack`. **Built** 2026-12-21 (`include/rayengine/ComputePass.h`, API version
   49): `SetValue`, `Value`, `SetColor` (by the setting's name, as other shaders'), `Restart`, `ReadBack(name)`. **No
   callback**, as the design first had it: a call that returns the newest copy arrived, asked for again each frame. A
   callback could outlive the code it points into (code is rebuilt while playing) or its object; this can't. Up to three
   copies on their way, at most 16 MB each. `once` kernels don't run again for a setting changed while playing (they
   would wipe a simulation each time the game steered it); Play, Stop and `Restart` clear every resource. A pass switched
   off keeps its resources (as the docs said; Phase 1 dropped them). The recipe: a walker's ripples, and a boat on them.
   **Custom ray passes** (2026-12-21; branch `ray-passes`, API version 50), what was missing for the game's code to
   trace rays: `ComputePass::Write` (a list into a [Buffer]); `SceneHit.object`, `HitIs` and `SceneFilter` (an object to
   ignore, see-through surfaces passed); `ComputeBuffer(Name, index)` in every shader. An object is its entity's low
   32 bits, by instance in a buffer of its own (t11: each object and where the one it hangs under is, walked up in the shader, so a
   character's model counts as the character however deep it is), made only for shaders that trace and again only when the instance list changes. Ignoring goes on from past
   each surface met (32 at most) rather than asking a shader about every triangle. **Holes in leaves aren't traced**: working
   them out needs every material's shader in every kernel, so rays take cut-outs as whole or not at all. Unity's inline ray
   tracing in compute shaders with a delayed readback is the same shape. The recipe: guards' line of sight.
   **Next, its own project**: ray traced sound (`docs/plans/sound.md`, S5). Not planned: users' own ray tracing pipelines.
4. **Geometry**: a pass's buffers drawn as a mesh and in the acceleration structure (the author's public roadmap:
   "runtime generated geometry").

The engine's own ocean is left as it is; porting it onto this is a check worth doing after Phase 2, not a goal.

## Considered

- **Compute as one more function in a shared engine pass** (the way Post works): no groupshared memory, one thread
  group size for all, no kernels in sequence. The ocean couldn't be written that way.
- **Raw compute shaders with their own bindings and a C++ dispatch API**: the most freedom, but every project
  re-does resource creation, barriers, sizes, resizing and the compile, for both graphics APIs (and the Mac), and
  it ties projects to NVRHI. The header form covers the cases above and can grow; a raw form can be added later for
  what it can't.
- **A node graph**: a front end that could generate these files later; not the contract.

## Consequences

- One more shader model in the editor's compile and the shader list; per-kernel programs in `Cache/Shaders/`.
- The renderer gains four insertion points with a defined order, kept stable.
- A Compute Pass is a component like any other: in scenes and prefabs, in files, in the Inspector, undoable.
