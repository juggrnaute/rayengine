# Decision 0013: Jolt for physics

Status: **accepted** by the author, 2026-10-20 ("plan looks good"; the fixed 60 Hz step confirmed).
Proposed by Claude the same day with `docs/plans/physics.md`.

## Context

Gameplay needs solid objects, moving bodies and a character that walks (the physics plan). The
spec chose Jolt long ago (spec 04: "Physics (later) | Jolt | MIT | Fast, widely used"; spec 02: the
terrain collides as a Jolt heightfield). Adding a physics engine is hard to undo once projects'
scenes hold its settings and their code relies on how it behaves, so the choice and its settings
are written down here.

## Decision (proposed)

- **Jolt Physics** (github.com/jrouwe/JoltPhysics, MIT), pinned as a submodule at **v5.6.0** in
  `external/jolt`, used unmodified (the rule for `external/`), built as a static library by its
  own CMake file with the engine's compiler settings. Updated on purpose, with a note in STATUS.
- **Single precision** (Jolt's default): positions exact to about a millimetre within roughly
  10 km of the world's origin, which covers the scenes planned. Double precision is a build switch
  in Jolt if a project ever needs more (slower, and every body is bigger).
- **A fixed 60 Hz step**, run in the frame's Physics phase while playing only; drawn positions are
  smoothed between steps. Jolt's job system runs on the engine's worker threads (`PH1` measures
  how many to give it).
- **Not deterministic across machines** (Jolt can be, with care: it costs speed, and nothing
  planned needs it, such as lockstep networking). Revisited if networking comes.
- **Hidden behind the engine**: no Jolt type appears in `include/rayengine/` or in scene files.
  Components (Collider, Rigidbody, Character, Camera) and the `ray::Physics` calls are the
  contract; Jolt can be updated or replaced without changing a project.
- **Mesh shapes are cached** in a project's `Cache/Physics/` (Jolt's own saved form, keyed like
  the mesh cache), so opening a scene doesn't cook them again.

## Alternatives

- **PhysX 5** (NVIDIA, BSD-3): as capable, with GPU simulation for huge counts; heavier to build,
  and its GPU parts are NVIDIA-only, which the engine keeps to rendering (AMD support later, spec
  04). Its CPU side is no better than Jolt for what's planned.
- **Bullet**: older, slower, less kept up; its character controller is weak.
- **Our own**: not worth it; collision and stable stacking are years of work.

## Consequences

- One more submodule and about a minute more for a clean build.
- Physics settings in scenes are ours (plain fields), so files stay readable and independent of
  Jolt's versions.
- The engine's frame gains a phase; the project's code docs (`docs/code.md`) and the frame order
  (spec 01) are updated with it.

## As built (PH1, 2026-10-20)

Jolt's CMake options set by the engine's (`CMakeLists.txt`): the DLL runtime library (as the
engine), no warnings-as-errors, no link-time optimisation, no install, no debug symbols, no
floating-point exceptions, no debug renderer, profiler or object stream, and none of Jolt's GPU
compute (DX12, Vulkan, Metal, CPU). Its SIMD defaults stay (up to AVX2: every machine with an RTX
GPU has it). Up to 4 worker threads; up to 65,536 bodies.
Moving bodies use Jolt's linear-cast motion quality (swept between steps: PH2, after a small ball
passed through the sample's floor in a test).
Mesh shapes are made at Play (once per mesh) rather than cached in `Cache/Physics/` so far (PH3a):
the cache waits for a measurement that shows it's needed. A Terrain's ground is a Jolt height
field (block size 4, bits per sample chosen for 5 mm).
A Terrain's trees (PH3b) are fixed bodies of static compound shapes, one per 64 m patch of the
terrain: thousands of single bodies would each cost the broad phase, and one compound for every tree
could run out of the bits Jolt numbers a shape's parts with (a dense mesh collider inside uses many).
