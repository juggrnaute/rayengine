# Welcome to RayEngine

**RayEngine is a free path-traced game engine for small teams and artists, with film-like light that runs on
ray-tracing GPUs.**
Its features are designed for path tracing from the start: sky and clouds, volumetric fog, water with shores and
wakes, glass, terrain, particles and weather are all lit, reflected and seen through by the same traced light.
It works out of the box, without a graphics programming team of your own.

This page says what the engine is, why it's built the way it is, and how it fits together.
[Getting Started](getting-started.md) is a first hour with it; the guides after that cover each part in
full.

## What it is

- **One renderer: a path tracer.** Light is traced the way it travels: from the sun, the sky, lamps and
  glowing surfaces, bouncing between surfaces, through glass and water, into fog. Shadows, reflections,
  bounce light and coloured light spill come out of that one process, correct by construction.
- **No bake steps, no light limits.** No lightmaps, light probes or reflection captures to make and
  remake: move a wall and the light changes at once. Lights cost little, so a scene can have as many as
  it needs, and a glowing material lights the room around it. What you see in the editor is the final
  image.
- **Content built for path tracing.** The sky and clouds, fog, water, terrain, grass, particles and the
  surface shaders were all made for traced light and checked against the engine's reference path tracer
  (View > Reference Path Tracer, the slow and exact version of the same picture). They work together: fog
  seen through glass, particles over water, smoke in a mirror.
- **Good defaults.** A new project looks right before a single setting is changed: a sky, automatic
  exposure, a tone mapper, sensible materials. There are few settings, and each says what it costs.
- **An editor for artists.** Prefabs you build once and place everywhere, nested as deep as you like;
  drag and drop placement; a scatter brush; terrain sculpting; materials from a small library of shaders.
- **Built to be driven by AI agents too.** Scenes, prefabs and materials are readable text, every editor
  action is an undoable command, and the editor answers agents over MCP (Help > Connect an Agent). Agents can write
  a game's code, build scenes, render and check their own work.

## Why path tracing

A game's lighting has long been faked: shadows drawn from maps, reflections from what's on screen, bounce
light baked in ahead of time. Each fake has its limits and its own settings, and each breaks in its own
way (reflections that vanish at the edge of the screen, light that can't change because it was baked).
Path tracing replaces the fakes with one honest answer to "how much light arrives here?", so a scene lit
correctly once stays correct as it changes.

It costs more per frame, and current graphics cards with ray tracing hardware (best on NVIDIA RTX) carry
it, helped by denoising and upscaling. The engine is built for where hardware
is heading, while running well on today's: Stats (the Scene toolbar) shows where every millisecond goes,
and [How a path tracer spends its time](path-tracing.md) explains what costs what.

Every feature has to be seen by every ray: the camera's, the shadows', the reflections', the bounces'. A
fog laid over the finished image, or a water surface faked from the screen, looks wrong in a mirror or
through glass. That's why this engine's features are built into the path tracer, and why the reference
path tracer is there: every combination has a right answer to check against.

Why path tracing only? Engines have traditionally been built around rasterizing, and where they offer
path tracing, it's added on top: two renderers, features that work in one and not the other, and a
scene lit for one that looks different in the other. RayEngine has one renderer, so what you light is
what every player sees, on every quality setting ([softer, not different](path-tracing.md#lowering-quality-makes-the-image-softer-not-different)).

## How it's built

- **Components and systems (ECS).** An object in a scene is an *entity*: an ID with *components* on it,
  each plain data (a Transform, a Static Mesh, a Point Light, your game's Health). *Systems* hold the
  behaviour: functions that run every frame over every object with the components they ask for. An
  object's "type" is just which components it has. It's the same model in the editor and in the game,
  with no conversion between them. [Writing a project's code](code.md) explains it, with recipes.
- **Prefabs without overhead.** A prefab is a composition of components and other prefabs. A placed
  instance stores only where it is, which prefab it is, and what it changes (its overrides), so a
  hand-placed rock costs about what a blade of grass does. Edit the prefab and every instance follows.
- **Plain text files.** Scenes, prefabs and materials are readable JSON, kept beside each asset's
  `.meta` file with its permanent ID: easy to diff, merge and hand to an agent
  ([Assets](assets.md)).
- **Three layers.** The *engine* does what needs its insides (the renderer, the editor, file formats);
  the *library* ships with it but is built only from what a project could make itself (the surface
  shaders, the code recipes), so it can be used, copied or replaced; the *project* is one game's rules,
  look and content.

## The ideas behind it

- **It just works.** Drag in a model and it's lit correctly, with shadows, bounce light and reflections,
  no rendering knowledge needed.
- **Do one thing much better.** One renderer, few settings, one way of doing each thing, and features
  that all work together. The seams between features (fog in a reflection, particles over water) are
  where the work goes.
- **Artist first.** Agents and the editor handle the mechanical work (import, setup, batch edits);
  creative decisions stay with the artist.
- **Pay only for what you use.** A static rock costs nothing per frame; heavier objects pay for what they
  add.
- **Readable by people and agents alike**, from the files to these docs.
