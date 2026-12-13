# Decision 0019: decals are projected boxes, found at a hit from a grid

Status: **accepted** by the author, 2026-11-14 ("I'm OK with the grid as a recommendation, water and glass
not taking decals is OK to start. fast placement in the editor would be nice early"; on bounce light,
"that seems like a good compromise, as long as we can include bounce light later if decals need it").
The plan: `docs/plans/decals.md`.

## Context

Decals are the last renderer feature that has to be built into the path tracer. the author's first use:
"dirt, grime, stuff to break up repetitive or clean textures and add variety/wear. in conventional
rendering, these are very cheap, often batched into 1 draw call."

A rasterizer paints a decal over the finished picture's buffers. Here every surface is found by a
ray (the camera's, a reflection's, bounce light's), with no shared picture to paint over: a surface
has to find its decals when a ray hits it. How it finds them is what every surface's lookup is built
on, so it is hard to change later.

Considered:
- **Decals as geometry** (a quad floating over the surface): rays pay for it (a screen of alpha
  cards 2.09 ms against rock's 0.70 on the RTX 5050; each crossing of glass about 1.1 ms a screen:
  the performance pass, 2026-11-13 and 14), and it can't change the roughness or normal under it.
- **A second ray structure of decal boxes**, asked "which boxes hold this point?" at each hit: no
  limits on overlap or size, but a query on every hit even where there are no decals.
- **A grid of cells over the world**, each with a short list of the decals touching it.

## Decision

1. **A decal is a box in the world with a material**, projected along the box's +Z (decision 0017)
   onto what's inside it, blended into the surface's colour, roughness, normal and emission before
   the surface is lit. No rays or geometry of its own.
2. **A hit finds its decals from a grid** made on the CPU when decals change: one small read where
   there are none near. Its limits, accepted: at most 8 overlapping at a point are drawn (by
   Priority), and decals much larger than a cell go in a short list every hit reads (a handful is
   fine, hundreds are not). Memory, estimated: about 150 KB for 1,000 decals, under 2 MB for
   10,000 ("oh ok. easy").
3. **The camera's rays see decals in full** (with what the camera sees in mirrors and through glass).
   **Bounce light and blurry reflections see nothing of a decal** (changed 2026-11-14, the day it was
   decided: first they were to see a glowing decal's emission, from a second grid. the author, on the ways
   to make a glowing decal light things: "the best course of action would be to avoid any of these
   and just leave it as is... emissive decals are absolutely an edge case anyway"). A decal's
   Emission shows to the camera and lights nothing; lights are emissive meshes
   (`docs/plans/decals.md`, "Glowing decals light nothing").
4. **Water and glass don't take decals** to start.

## Kept open

- Bounce light seeing a decal's colour, or everything: the same lookup, read on bounce hits from the
  full grid. A setting later, measured first. the author asked that this stay possible.
- The second ray structure, if the grid's limits bite: the decals' records and shader stay as they
  are; only how a hit lists them changes.
- Glowing decals lighting things: not planned. If it's ever wanted, light triangles cut from the
  meshes under the decal is the way that is right on any surface (the plan has what was weighed).

## Consequences

- Each kind of ray's hit code gains a decal step; the camera's is in the Primary rays row. Every
  step ships with a measurement switch (View > Debug > Measurements > No Decals).
- A scene's decals are data the GPU scene carries (decision 0001): the renderers read the grid and
  records, not the scene.
