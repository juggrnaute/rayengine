# Decision 0023: the Mac by NVRHI on top of NRI (was: a Metal backend for NVRHI, ported from NRI's)

Status: **changed by the author, 2026-12-21: the fallback below (point 2) is now the plan**, asked "Do you want me to change
decision 0023 to NVRHI on top of NRI": "go ahead" (and earlier that day: "I lean towards the fallback honestly"). See
"The change" just below; the rest of this record is the first decision, as written.

## The change (2026-12-21)

1. **macOS support is an NVRHI backend of ours on top of NRI**, used by Mac builds only, in `src/`. NRI is unmodified and
   pinned in `external/nri`; the pin moves only when we choose.
2. **Porting NRI's Metal backend into NVRHI is now the fallback**, if NRI's faults or its cost per frame prove too much.
   Switching later loses little: the engine talks to NVRHI either way.
3. Points 3 and 4 below stand (NVRHI isn't replaced; MetalFX is the only denoiser there).

Why: a trial drew a triangle, then a ray-traced one with an any-hit hole, through NVRHI on NRI on an M3 Max, byte for
byte what NRI draws alone, with about 1,970 lines of ours. The full layer is guessed at 4,000 to 6,000 lines, against
about 10,000 for the port, and mending Metal's faults stays NVIDIA's work. The price: we wait for NVIDIA or work round a
fault in NRI, NRI's renames reach us when the pin moves, and each call passes through one more layer (unmeasured).
Not proven when this was decided: volatile constant buffers and bindless textures (both passed later that day), speed,
a real scene. NRI's own window
code crashes macOS's WindowServer on that Mac, so ours presents instead (`docs/plans/mac.md`).

## The first decision

Status then: **accepted** by the author, 2026-12-20 ("put it on the record that the metal backend ported from NRI, inside NVRHI
(your idea 2, with 3 as a fallback) is the plan for mac"). A plan: nothing is built, and no Mac has run any of it.

## Context

The engine draws through NVRHI, which has DirectX and Vulkan backends and none for Metal. Vulkan on a Mac goes through
MoltenVK or KosmicKrisp, and neither has ray tracing (2026-12-20), which a path-tracing-first engine can't do without.
NRI, NVIDIA's lower-level interface (MIT), gained a native Metal 4 backend in October 2026 with ray tracing pipelines,
any-hit shaders, ray queries and acceleration structures, through Apple's Metal Shader Converter (read from its source,
not run). `docs/plans/mac.md` has the account and the numbers.

## Decision

1. **macOS support is a Metal backend for NVRHI, ported from NRI's Metal backend** (rewritten into NVRHI's shape, NRI's
   copyright notice kept on what is taken). Windows and Linux are untouched by it.
2. **The fallback is an NVRHI backend on top of NRI, for the Mac only**, if the port proves slower than hoped.
3. **Replacing NVRHI with NRI is rejected**: about 3,100 call sites and Donut, at the risk of two working platforms.
4. **On the Mac the denoiser is MetalFX alone**, ~~as a denoiser plugin~~ built into Mac builds (2026-12-21: "built in."; a
   plugin keeps out files that can't ship with the engine, and MetalFX, part of macOS, has none). RayDenoiser isn't ported there for now.
5. **No backend work starts before** Apple's shader converter has been run on Windows over the engine's DirectX
   shaders, and there is a Mac an agent can build and run on.

## Consequences

- A backend of about 10,000 lines that is ours to maintain, on a platform nobody on the project owns a machine for.
- Macs before the M3 are out (ray tracing in NRI's backend needs Apple's "Apple9" GPU family), and macOS 26 is the floor.
- No opacity micromaps or shader execution reordering there; the Vulkan path already runs without them.
- If KosmicKrisp gains ray tracing first, this decision is worth revisiting: the Linux path would carry most of it.
